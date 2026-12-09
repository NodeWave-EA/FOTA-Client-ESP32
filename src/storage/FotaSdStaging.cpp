#include "config/FotaConfig.h"
#if FOTA_USE_SD_TEMP
#include "storage/FotaSdStaging.h"
#include "crypto/FotaCrypto.h"
#include "utils/FotaLogger.h"
#include <mbedtls/platform_util.h>
#include <algorithm>

namespace fota::storage {
    static auto tag = "SdStaging";

    sd_staging::sd_staging(fs::FS &filesystem, const char *filepath)
        : fs_(filesystem), filepath_(filepath) {
    }

    size_t sd_staging::get_staged_size() const {
        if (!fs_.exists(filepath_)) {
            return 0;
        }
        File file = fs_.open(filepath_, FILE_READ);
        if (!file) {
            FOTA_LOGE(tag, "Failed to open staged file to query size: %s", filepath_);
            return 0;
        }
        const size_t sz = file.size();
        file.close();
        return sz;
    }

    bool sd_staging::clear_staged_file() const {
        if (fs_.exists(filepath_)) {
            FOTA_LOGI(tag, "Removing staged binary file from SD: %s", filepath_);
            return fs_.remove(filepath_);
        }
        return true;
    }

    bool sd_staging::download_to_sd(net::fota_http_client &client, const char *url, const size_t expected_total_size,
                                    const progress_fn &on_progress) const {
        size_t resume_offset = get_staged_size();

#if !FOTA_RESUME_SD_DOWNLOAD
        if (!clear_staged_file()) return false;
        resume_offset = 0;
#endif
        // Corrupted or oversized partial download recovery
        if (expected_total_size > 0 && resume_offset > expected_total_size) {
            FOTA_LOGW(tag, "Staged file size (%u) exceeds expected total (%u). Resetting staging file.",
                      static_cast<unsigned>(resume_offset), static_cast<unsigned>(expected_total_size));
            (void) clear_staged_file();
            resume_offset = 0;
        }

        // Entire file already present from prior run
        if (expected_total_size > 0 && resume_offset == expected_total_size) {
            FOTA_LOGI(tag, "Staged file already fully downloaded on SD (%u bytes). Skipping download phase.",
                      static_cast<unsigned>(resume_offset));
            if (on_progress) on_progress(resume_offset, expected_total_size);
            return true;
        }

        if (resume_offset > 0) {
            FOTA_LOGI(tag, "Resuming partial download from power failure: %u bytes (%u KB) already staged",
                      static_cast<unsigned>(resume_offset), static_cast<unsigned>(resume_offset / 1024));
        }

        File sd_file = fs_.open(filepath_, resume_offset > 0 ? FILE_APPEND : FILE_WRITE);
        if (!sd_file) {
            FOTA_LOGE(tag, "Failed to open SD file for staging write: %s", filepath_);
            return false;
        }

        int http_code = -1;
        int content_size = -1;
        Stream *net_stream = nullptr;

        const bool ok = client.open_download_stream(url, http_code, content_size, net_stream, resume_offset, expected_total_size);

        if (!ok) {
            client.close_download_stream();
            FOTA_LOGE(tag, "Download stream failed to open with status: %d", http_code);
            sd_file.close();
            return false;
        }

        // Server responded with 200 OK instead of 206 Partial Content (no Range support on remote server)
        if (resume_offset > 0 && http_code == 200) {
            FOTA_LOGW(
                tag,
                "Server responded with 200 OK instead of 206 Partial Content (Range unsupported). Restarting download from byte 0...");
            sd_file.close();
            (void) clear_staged_file();
            sd_file = fs_.open(filepath_, FILE_WRITE);
            if (!sd_file) {
                FOTA_LOGE(tag, "Failed to reopen SD file after reset");
                client.close_download_stream();
                return false;
            }
            resume_offset = 0;
        }

        uint8_t buffer[FOTA_HTTP_RX_BUFFER_SIZE];
        size_t total_staged = resume_offset;
        uint32_t last_log_time = millis();
        uint32_t last_flush_time = millis();
        uint32_t last_data = millis();

        FOTA_LOGI(tag, "Streaming download payload directly to SD card staging area...");

        while (client.is_download_connected() || net_stream->available()) {
            if (net_stream->available()) {
                const size_t bytes_to_read = (expected_total_size > 0 && expected_total_size > total_staged)
                                                 ? std::min(sizeof(buffer), expected_total_size - total_staged)
                                                 : sizeof(buffer);
                if (const size_t read_bytes = net_stream->readBytes(reinterpret_cast<char *>(buffer), bytes_to_read);
                    read_bytes > 0) {
                    if (sd_file.write(buffer, read_bytes) != read_bytes) {
                        FOTA_LOGE(tag, "SD write error at byte offset %u", static_cast<unsigned>(total_staged));
                        sd_file.close();
                        mbedtls_platform_zeroize(buffer, sizeof(buffer));
                        client.close_download_stream();
                        return false;
                    }
                    total_staged += read_bytes;
                    last_data = millis();

                    if (on_progress) {
                        on_progress(total_staged, expected_total_size);
                    }

                    if (millis() - last_log_time >= 2000) {
                        last_log_time = millis();
                        FOTA_LOGI(tag, "[SD STAGE DOWNLOAD] Staged to SD: %u / %u bytes (%u%%)",
                                  static_cast<unsigned>(total_staged),
                                  static_cast<unsigned>(expected_total_size),
                                  expected_total_size > 0 ? (total_staged * 100) / expected_total_size : 0);
                    }

                    // Exit stream loop immediately when all bytes have been received
                    if (expected_total_size > 0 && total_staged >= expected_total_size) {
                        FOTA_LOGI(tag, "All payload bytes received (%u bytes). Exiting download loop.",
                                  static_cast<unsigned>(total_staged));
                        break;
                    }

                    // Flush buffer to physical SD flash sectors every 5 seconds for power failure protection
                    if (millis() - last_flush_time >= 5000) {
                        sd_file.flush();
                        last_flush_time = millis();
                    }
                }
            } else {
                if (millis() - last_data >= FOTA_DOWNLOAD_TIMEOUT_MS) break;
                delay(1);
            }
#if FOTA_WATCHDOG_FEED
            yield();
#endif
        }

        sd_file.flush();
        sd_file.close();
        mbedtls_platform_zeroize(buffer, sizeof(buffer));
        client.close_download_stream();

        FOTA_LOGI(tag, "Download stream finished. Stored binary on SD: %u bytes (%u KB)",
                  static_cast<unsigned>(total_staged), static_cast<unsigned>(total_staged / 1024));

        if (expected_total_size > 0 && total_staged != expected_total_size) {
            FOTA_LOGE(tag, "Downloaded size (%u) does not match expected size (%u)!",
                      static_cast<unsigned>(total_staged), static_cast<unsigned>(expected_total_size));
            return false;
        }

        return true;
    }

    bool sd_staging::compute_sha256(uint8_t out_hash[32], const progress_fn &on_progress) const {
        if (!fs_.exists(filepath_)) {
            FOTA_LOGE(tag, "Cannot compute SHA256: Staged file missing on SD!");
            return false;
        }

        File file = fs_.open(filepath_, FILE_READ);
        if (!file) {
            FOTA_LOGE(tag, "Failed to open staged file for SHA256 computation");
            return false;
        }

        const size_t file_size = file.size();
        crypto::sha256 sha;
        uint8_t buffer[FOTA_HTTP_RX_BUFFER_SIZE];
        size_t processed = 0;

        FOTA_LOGI(tag, "Computing SHA256 digest over staged SD file (%u bytes)...",
                  static_cast<unsigned>(file_size));

        while (file.available()) {
            if (const size_t got = file.read(buffer, sizeof(buffer)); got > 0) {
                sha.update(buffer, got);
                processed += got;
                if (on_progress) {
                    on_progress(processed, file_size);
                }
            }
#if FOTA_WATCHDOG_FEED
            yield();
#endif
        }

        file.close();
        sha.finish(out_hash);
        mbedtls_platform_zeroize(buffer, sizeof(buffer));
        FOTA_LOGI(tag, "SHA256 digest successfully calculated from SD file.");
        return true;
    }

    bool sd_staging::flash_staged_to_ota(ota_writer &writer, const progress_fn &on_progress) const {
        if (!fs_.exists(filepath_)) {
            FOTA_LOGE(tag, "Cannot flash to OTA: Staged firmware file does not exist on SD!");
            return false;
        }

        File sd_file = fs_.open(filepath_, FILE_READ);
        if (!sd_file) {
            FOTA_LOGE(tag, "Failed to open staged file on SD for flashing!");
            return false;
        }

        const size_t total_size = sd_file.size();
        if (total_size == 0) {
            FOTA_LOGE(tag, "Staged firmware binary size is 0 bytes!");
            sd_file.close();
            return false;
        }

        FOTA_LOGI(tag, "Flashing stored binary from SD card (%u bytes) into OTA partition...",
                  static_cast<unsigned>(total_size));

        if (!writer.begin(total_size)) {
            FOTA_LOGE(tag, "Failed to initialize OTA partition writer!");
            sd_file.close();
            return false;
        }

        uint8_t buffer[FOTA_HTTP_RX_BUFFER_SIZE];
        size_t read_total = 0;
        uint32_t last_log_time = millis();

        while (sd_file.available()) {
            if (const size_t bytes_read = sd_file.read(buffer, sizeof(buffer)); bytes_read > 0) {
                if (!writer.write(buffer, bytes_read)) {
                    FOTA_LOGE(tag, "Write failure while copying from SD to OTA partition!");
                    writer.abort();
                    sd_file.close();
                    mbedtls_platform_zeroize(buffer, sizeof(buffer));
                    return false;
                }
                read_total += bytes_read;
                if (on_progress) {
                    on_progress(read_total, total_size);
                }

                if (millis() - last_log_time >= 2000) {
                    last_log_time = millis();
                    FOTA_LOGI(tag, "[OTA FLASHING] Copying to Flash: %u / %u bytes (%u%%)",
                              static_cast<unsigned>(read_total), static_cast<unsigned>(total_size),
                              total_size > 0 ? (read_total * 100) / total_size : 0);
                }
            }
#if FOTA_WATCHDOG_FEED
            yield();
#endif
        }

        sd_file.close();
        mbedtls_platform_zeroize(buffer, sizeof(buffer));

        if (read_total != total_size || !writer.end()) {
            FOTA_LOGE(tag, "Failed to finalize OTA partition write!");
            return false;
        }

        FOTA_LOGI(tag, "Flash update successfully completed! Cleaning up SD staging file...");
        if (!clear_staged_file()) FOTA_LOGW(tag, "Image committed; staged file cleanup failed");
        return true;
    }
} // namespace fota::storage

#endif
