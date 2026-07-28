#include "FotaClient.h"
#include "crypto/FotaCrypto.h"
#include "utils/FotaLogger.h"
#include "storage/FotaOtaWriter.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <mbedtls/platform_util.h>
#include <cstdarg>
#include <cstdio>

#if FOTA_USE_SD_TEMP
#include <FS.h>
#include <SD.h>
#endif

namespace fota {
    static auto tag = "FotaClient";

    fota_client::fota_client()
        : auth_(pki_),
          verifier_(pki_) {
        reset_stats();
    }

    void fota_client::begin(const char *server_url, const char *hardware_model,
                            const char *current_version, const char *auth_token, const char *device_id) {
        if (server_url) {
            strncpy(server_url_, server_url, sizeof(server_url_) - 1);
            server_url_[sizeof(server_url_) - 1] = '\0';
        }
        if (hardware_model) {
            strncpy(hardware_model_, hardware_model, sizeof(hardware_model_) - 1);
            hardware_model_[sizeof(hardware_model_) - 1] = '\0';
        }
        if (current_version) {
            strncpy(current_version_, current_version, sizeof(current_version_) - 1);
            current_version_[sizeof(current_version_) - 1] = '\0';
        }

        pki_.load_from_nvs();

        if (auth_token && auth_token[0] != '\0') set_auth_token(auth_token);
        if (device_id && device_id[0] != '\0') set_device_id(device_id);

        if constexpr (FOTA_SIGNING_PUBLIC_KEY[0] != '\0') {
            set_public_key(FOTA_SIGNING_PUBLIC_KEY);
        }

        fota::log::FotaLogger::instance().set_level(static_cast<fota::log::level>(FOTA_LOG_LEVEL));

        FOTA_LOGI(tag, "FotaClient Engine Initialized | Server: %s", server_url_);
        FOTA_LOGI(tag, "System Info -> Hardware: %s | Active Version: %s | Device ID: %s",
                  hardware_model_, current_version_, auth_.get_device_id());

        watchdog_.init();
    }

    void fota_client::set_auth_token(const char *token) {
        if (token) {
            strncpy(auth_token_, token, sizeof(auth_token_) - 1);
            auth_token_[sizeof(auth_token_) - 1] = '\0';
        } else {
            auth_token_[0] = '\0';
        }
        auth_.set_static_token(token);
        primary_http_.set_auth_token(token);
        fallback_http_.set_auth_token(token);
    }

    void fota_client::set_device_id(const char *device_id) {
        auth_.set_device_id(device_id);
    }

    void fota_client::set_ca_cert(const char *pem) {
        pki_.set_ca_cert(pem);
        primary_http_.set_ca_cert(pem);
        fallback_http_.set_ca_cert(pem);
    }

    void fota_client::set_client_cert(const char *pem) {
        pki_.set_device_cert(pem);
        primary_http_.set_client_cert(pem);
        fallback_http_.set_client_cert(pem);
    }

    void fota_client::set_client_key(const char *pem) {
        pki_.set_device_private_key(pem);
        primary_http_.set_client_key(pem);
        fallback_http_.set_client_key(pem);
    }

    void fota_client::set_public_key(const char *pem) {
        pki_.set_server_public_key(pem);
    }

    bool fota_client::select_active_network() {
        if (!fallback_http_.is_configured()) {
            active_http_ = &primary_http_;
            return primary_http_.is_configured();
        }

        char health_url[512];
        const int len = snprintf(health_url, sizeof(health_url), "%s%s", server_url_, FOTA_ENDPOINT_HEALTH);
        if (len < 0 || static_cast<size_t>(len) >= sizeof(health_url)) {
            set_error("Health endpoint URL formatting failed");
            return false;
        }

        FOTA_LOGI(tag, "Running network diagnostics and health probe prior to update...");
        auto selection = net::diag::network_diagnostics::select_best_client(
            primary_http_, fallback_http_, health_url
        );

        if (selection.chosen_target == net::diag::client_target::primary) {
            active_http_ = &primary_http_;
            FOTA_LOGI(tag, "Active interface set to Primary Network Client");
            return true;
        } else if (selection.chosen_target == net::diag::client_target::fallback) {
            active_http_ = &fallback_http_;
            FOTA_LOGI(tag, "Active interface set to Fallback Network Client");
            return true;
        } else {
            set_error("No healthy network interface available to reach FOTA backend!");
            active_http_ = nullptr;
            return false;
        }
    }

    net::fota_http_client &fota_client::get_http() {
        if (active_http_) {
            return *active_http_;
        }
        return primary_http_;
    }

    void fota_client::reset_stats() {
        stats_ = types::fota_stats{};
        stats_.last_result = types::fota_result::no_update;
    }

    void fota_client::set_error(const char *fmt, ...) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(last_error_, sizeof(last_error_), fmt, args);
        va_end(args);
        last_error_[sizeof(last_error_) - 1] = '\0';
        FOTA_LOGE(tag, "[ENGINE ERROR] %s", last_error_);
    }

    void fota_client::emit(const char *stage, const char *version, const char *error) {
        const char *err = error ? error : "";

        if (strcmp(stage, "CHECKING") == 0) state_ = types::fota_state::checking;
        else if (strcmp(stage, "DOWNLOADING") == 0) state_ = types::fota_state::downloading;
        else if (strcmp(stage, "VERIFYING") == 0) state_ = types::fota_state::verifying;
        else if (strcmp(stage, "INSTALLING") == 0) state_ = types::fota_state::installing;
        else if (strcmp(stage, "COMPLETED") == 0) state_ = types::fota_state::done;
        else if (strcmp(stage, "FAILED") == 0) state_ = types::fota_state::failed;
        else if (strcmp(stage, "NO_UPDATE") == 0) state_ = types::fota_state::idle;

        FOTA_LOGI(tag, "[STAGE TRANSITION] Stage: %s | Target Version: %s", stage, version ? version : "N/A");

        if (event_cb_) event_cb_(stage, version, err);
        if (strcmp(stage, "CHECKING") != 0 && strcmp(stage, "NO_UPDATE") != 0) {
            (void) report_progress(version, stage, (err[0] != '\0') ? err : nullptr);
        }
    }

    void fota_client::emit_progress(types::fota_stage stage, uint32_t written, uint32_t total,
                                    types::fota_result status) {
        if (!progress_cb_) return;
        types::fota_progress_info info{};
        info.stage = stage;
        info.bytes_written = written;
        info.total_bytes = total;
        info.percentage = (total > 0) ? static_cast<uint8_t>((written * 100u) / total) : 0;
        info.status = status;
        progress_cb_(info);
    }

    void fota_client::tick() {
        watchdog_.tick();

        if (check_interval_secs_ > 0 && !is_updating()) {
            const uint32_t now = millis();
            const uint32_t interval_ms = check_interval_secs_ * 1000;

            if (stats_.last_check_ms == 0 || (now - stats_.last_check_ms >= interval_ms)) {
                FOTA_LOGD(tag, "Periodic check interval (%u s) elapsed. Invoking scheduled check...",
                          check_interval_secs_);
                (void) perform_update();
            }
        }
    }

    types::fota_result fota_client::fetch_public_key(const char *expected_key_id) {
        if (!active_http_ && !select_active_network()) {
            return types::fota_result::err_http;
        }

        char url[512];
        const int url_len = snprintf(url, sizeof(url), "%s%s", server_url_, FOTA_ENDPOINT_PUBLIC_KEY);
        if (url_len < 0 || static_cast<size_t>(url_len) >= sizeof(url)) {
            set_error("Public key fetch URL formatting overflow");
            return types::fota_result::err_http;
        }

        emit_progress(types::fota_stage::fetching_pubkey, 0, 0, types::fota_result::ok);
        FOTA_LOGD(tag, "Fetching public key from endpoint: %s", url);

        char resp_buf[2048];
        const int code = get_http().get(url, resp_buf, sizeof(resp_buf));
        if (code != HTTP_CODE_OK) {
            set_error("Fetch public key HTTP error: %d | Payload: %s", code, resp_buf);
            return types::fota_result::err_http;
        }

        JsonDocument doc;
        if (deserializeJson(doc, resp_buf)) {
            set_error("Failed to parse public key JSON response payload");
            return types::fota_result::err_json;
        }

        const char *pem = doc["public_key_pem"] | "";
        if (pem[0] == '\0') {
            set_error("Public key PEM field empty in response");
            return types::fota_result::err_pubkey;
        }

        FOTA_LOGI(tag, "Server public key successfully acquired");
        pki_.set_server_public_key(pem);
        return types::fota_result::ok;
    }

    types::fota_result fota_client::check_for_update(types::fota_manifest &manifest) {
        if (!active_http_ && !select_active_network()) {
            return types::fota_result::err_http;
        }

        char url[512];
        const char *dev_id = auth_.get_device_id();

        const int url_len = snprintf(url, sizeof(url), "%s%s?hardware=%s&version=%s%s%s",
                                     server_url_, FOTA_ENDPOINT_CHECK, hardware_model_, current_version_,
                                     (dev_id[0] != '\0') ? "&device_id=" : "", dev_id);
        if (url_len < 0 || static_cast<size_t>(url_len) >= sizeof(url)) {
            set_error("OTA check URL buffer overflow");
            return types::fota_result::err_http;
        }

        emit_progress(types::fota_stage::checking_update, 0, 0, types::fota_result::ok);
        FOTA_LOGD(tag, "Checking update endpoint: %s", url);

        char resp_buf[2048];
        const int code = get_http().get(url, resp_buf, sizeof(resp_buf));
        if (code != HTTP_CODE_OK) {
            set_error("Check update HTTP failed with status code %d", code);
            return types::fota_result::err_http;
        }

        FOTA_LOGV(tag, "Received Manifest JSON: %s", resp_buf);

        JsonDocument doc;
        if (deserializeJson(doc, resp_buf)) {
            set_error("Check update JSON payload parsing failed");
            return types::fota_result::err_json;
        }

        manifest.update_available = doc["update_available"] | false;

        strncpy(manifest.firmware_id, doc["firmware_id"] | "", sizeof(manifest.firmware_id) - 1);
        manifest.firmware_id[sizeof(manifest.firmware_id) - 1] = '\0';

        strncpy(manifest.version, doc["version"] | "", sizeof(manifest.version) - 1);
        manifest.version[sizeof(manifest.version) - 1] = '\0';

        strncpy(manifest.hardware_model, doc["hardware_model"] | "", sizeof(manifest.hardware_model) - 1);
        manifest.hardware_model[sizeof(manifest.hardware_model) - 1] = '\0';

        strncpy(manifest.hash, doc["hash"] | "", sizeof(manifest.hash) - 1);
        manifest.hash[sizeof(manifest.hash) - 1] = '\0';

        strncpy(manifest.hash_algorithm, doc["hash_algorithm"] | "SHA256", sizeof(manifest.hash_algorithm) - 1);
        manifest.hash_algorithm[sizeof(manifest.hash_algorithm) - 1] = '\0';

        strncpy(manifest.signature, doc["signature"] | "", sizeof(manifest.signature) - 1);
        manifest.signature[sizeof(manifest.signature) - 1] = '\0';

        strncpy(manifest.signature_algorithm, doc["signature_algorithm"] | "ECDSA_P256",
                sizeof(manifest.signature_algorithm) - 1);
        manifest.signature_algorithm[sizeof(manifest.signature_algorithm) - 1] = '\0';

        strncpy(manifest.public_key_id, doc["public_key_id"] | "", sizeof(manifest.public_key_id) - 1);
        manifest.public_key_id[sizeof(manifest.public_key_id) - 1] = '\0';

        strncpy(manifest.download_url, doc["download_url"] | "", sizeof(manifest.download_url) - 1);
        manifest.download_url[sizeof(manifest.download_url) - 1] = '\0';

        manifest.file_size = doc["file_size"] | 0u;
        manifest.expires_in = doc["expires_in"] | 0u;

        strncpy(manifest.changelog, doc["changelog"] | "", sizeof(manifest.changelog) - 1);
        manifest.changelog[sizeof(manifest.changelog) - 1] = '\0';

        strncpy(manifest.campaign_id, doc["campaign_id"] | "", sizeof(manifest.campaign_id) - 1);
        manifest.campaign_id[sizeof(manifest.campaign_id) - 1] = '\0';

        // Support check_interval_seconds (backend standard) as well as check_interval_secs (ArduinoJson v7 safe)
        if (doc["check_interval_seconds"].is<uint32_t>()) {
            manifest.check_interval_secs = doc["check_interval_seconds"].as<uint32_t>();
        } else {
            manifest.check_interval_secs = doc["check_interval_secs"] | 0u;
        }

        // Dynamically update the engine's check interval if configured by dashboard
        if (manifest.check_interval_secs > 0) {
            set_check_interval(manifest.check_interval_secs);
            FOTA_LOGI(tag, "Updated check interval from server: %u seconds (%u mins)",
                      check_interval_secs_, check_interval_secs_ / 60);
        }

        emit_progress(types::fota_stage::manifest_received, 0, manifest.file_size, types::fota_result::ok);

        FOTA_LOGI(tag, "Manifest evaluation complete -> Update Available: %s | Target: %s | Size: %u bytes",
                  manifest.update_available ? "YES" : "NO", manifest.version, manifest.file_size);

        const types::fota_result verify_res = verify::fota_verify::verify_manifest(manifest, current_version_);
        if (verify_res != types::fota_result::ok) {
            if (verify_res == types::fota_result::err_expired) {
                set_error("Anti-rollback validation failure: Version %s rejected", manifest.version);
            }
            return verify_res;
        }

        return types::fota_result::ok;
    }

    types::fota_result fota_client::stream_verify_flash(const types::fota_manifest &manifest) {
        FOTA_LOGD(tag, "Initiating stream transfer from URL: %s", manifest.download_url);

        emit_progress(types::fota_stage::download_starting, 0, manifest.file_size, types::fota_result::ok);

        HTTPClient http;
        std::unique_ptr<NetworkClient> fallback_client;
        Stream *stream = nullptr;
        int code = -1;
        int size = -1;

        if (!get_http().open_download_stream(manifest.download_url, code, size, stream, http, fallback_client)) {
            set_error("Download stream opening failed with status code: %d", code);
            get_http().close_download_stream(http);
            return types::fota_result::err_download;
        }

        FOTA_LOGI(tag, "Firmware binary stream opened. Declared length: %d bytes", size);

        if (size <= 0 || static_cast<size_t>(size) > FOTA_MAX_FIRMWARE_SIZE) {
            set_error("Invalid or excessive firmware image size: %d bytes", size);
            get_http().close_download_stream(http);
            return types::fota_result::err_size;
        }

        crypto::sha256 sha;
        uint8_t chunk[4096];

#if FOTA_USE_SD_TEMP
        // -------------------------------------------------------------------------
        // SD CARD TEMP STORAGE PATH
        // -------------------------------------------------------------------------
        FOTA_LOGD(tag, "Streaming download to SD Card temp file: %s", FOTA_SD_TEMP_PATH);

        if (SD.exists(FOTA_SD_TEMP_PATH)) {
            SD.remove(FOTA_SD_TEMP_PATH);
        }

        fs::File sd_file = SD.open(FOTA_SD_TEMP_PATH, FILE_WRITE);
        if (!sd_file) {
            set_error("Failed to open SD storage file for writing: %s", FOTA_SD_TEMP_PATH);
            get_http().close_download_stream(http);
            return types::fota_result::err_flash;
        }

        size_t written = 0;
        uint32_t last_log_time = millis();

        while (written < static_cast<size_t>(size)) {
            const int avail = stream->available();
            if (avail > 0) {
                const size_t to_read = std::min(static_cast<size_t>(avail), sizeof(chunk));
                const size_t got = stream->readBytes(reinterpret_cast<char *>(chunk), to_read);

                if (got > 0) {
                    sha.update(chunk, got);
                    if (sd_file.write(chunk, got) != got) {
                        set_error("SD write error at byte offset %u", written);
                        sd_file.close();
                        SD.remove(FOTA_SD_TEMP_PATH);
                        mbedtls_platform_zeroize(chunk, sizeof(chunk));
                        get_http().close_download_stream(http);
                        return types::fota_result::err_flash;
                    }
                    written += got;

                    emit_progress(types::fota_stage::download_progress, written, size, types::fota_result::ok);

                    if (millis() - last_log_time >= 2000) {
                        last_log_time = millis();
                        FOTA_LOGI(tag, "SD download progress: %u / %d bytes (%u%%)", written, size,
                                  (written * 100) / size);
                    }
                }
            } else if (!get_http().is_download_connected(http)) {
                set_error("Stream connection dropped unexpectedly at %u / %d bytes", written, size);
                sd_file.close();
                SD.remove(FOTA_SD_TEMP_PATH);
                mbedtls_platform_zeroize(chunk, sizeof(chunk));
                get_http().close_download_stream(http);
                return types::fota_result::err_download;
            }
            delay(10);
#if FOTA_WATCHDOG_FEED
            yield();
#endif
        }
        sd_file.flush();
        sd_file.close();
        mbedtls_platform_zeroize(chunk, sizeof(chunk));
        get_http().close_download_stream(http);

        FOTA_LOGI(tag, "Download transfer complete (%u bytes). Proceeding to cryptographic verification...", written);

        // Verify cryptographic integrity from SD Card download
        emit("VERIFYING", manifest.version);
        emit_progress(types::fota_stage::verifying_integrity, size, size, types::fota_result::ok);

        uint8_t hash32[crypto::k_sha256_digest_len];
        sha.finish(hash32);

        types::fota_result verify_result = verifier_.verify_firmware_image(hash32, manifest);
        mbedtls_platform_zeroize(hash32, sizeof(hash32));

        if (verify_result != types::fota_result::ok) {
            SD.remove(FOTA_SD_TEMP_PATH);
            set_error("SD-staged firmware verification failure (Code: %d)", static_cast<int>(verify_result));
            return verify_result;
        }

        // Install firmware from verified SD File to ESP32 OTA flash
        emit("INSTALLING", manifest.version);
        emit_progress(types::fota_stage::flashing_starting, 0, size, types::fota_result::ok);

        sd_file = SD.open(FOTA_SD_TEMP_PATH, FILE_READ);
        if (!sd_file) {
            set_error("Failed to re-open verified SD temp file for flashing");
            return types::fota_result::err_flash;
        }

        storage::ota_writer writer;
        if (!writer.begin(size)) {
            set_error("OTA Flash initialize failed");
            sd_file.close();
            SD.remove(FOTA_SD_TEMP_PATH);
            return types::fota_result::err_flash;
        }

        size_t flash_written = 0;
        while (sd_file.available()) {
            const size_t got = sd_file.read(chunk, sizeof(chunk));
            if (got > 0) {
                if (!writer.write(chunk, got)) {
                    set_error("Flash block write from SD failed at offset %u", flash_written);
                    writer.abort();
                    sd_file.close();
                    SD.remove(FOTA_SD_TEMP_PATH);
                    mbedtls_platform_zeroize(chunk, sizeof(chunk));
                    return types::fota_result::err_flash;
                }
                flash_written += got;
                emit_progress(types::fota_stage::flashing_progress, flash_written, size, types::fota_result::ok);
            }
#if FOTA_WATCHDOG_FEED
            yield();
#endif
        }
        sd_file.close();
        SD.remove(FOTA_SD_TEMP_PATH);
        mbedtls_platform_zeroize(chunk, sizeof(chunk));

        if (!writer.end()) {
            set_error("OTA Flash commit/finalize failed");
            return types::fota_result::err_flash;
        }

        emit_progress(types::fota_stage::flashing_complete, size, size, types::fota_result::ok);
        return types::fota_result::ok;

#else
        // -------------------------------------------------------------------------
        // DIRECT FLASH STREAMING PATH (No SD Card)
        // -------------------------------------------------------------------------
        storage::ota_writer writer;
        if (!writer.begin(size)) {
            set_error("OTA Flash initialization failed");
            mbedtls_platform_zeroize(chunk, sizeof(chunk));
            get_http().close_download_stream(http);
            return types::fota_result::err_flash;
        }

        size_t written = 0;
        uint32_t last_log_time = millis();

        while (written < static_cast<size_t>(size)) {
            const int avail = stream->available();
            if (avail > 0) {
                const size_t to_read = std::min(static_cast<size_t>(avail), sizeof(chunk));
                const size_t got = stream->readBytes(reinterpret_cast<char *>(chunk), to_read);
                if (got > 0) {
                    sha.update(chunk, got);
                    if (!writer.write(chunk, got)) {
                        set_error("Flash write failed at offset %u", written);
                        writer.abort();
                        mbedtls_platform_zeroize(chunk, sizeof(chunk));
                        get_http().close_download_stream(http);
                        return types::fota_result::err_flash;
                    }
                    written += got;

                    emit_progress(types::fota_stage::download_progress, written, size, types::fota_result::ok);

                    if (millis() - last_log_time >= 2000) {
                        last_log_time = millis();
                        FOTA_LOGI(tag, "Flash progress: %u / %d bytes (%u%%)", written, size, (written * 100) / size);
                    }
                }
            } else if (!get_http().is_download_connected(http)) {
                set_error("Stream connection dropped at %u / %d bytes", written, size);
                writer.abort();
                mbedtls_platform_zeroize(chunk, sizeof(chunk));
                get_http().close_download_stream(http);
                return types::fota_result::err_download;
            }
            delay(10);
#if FOTA_WATCHDOG_FEED
        yield();
#endif
        }
        mbedtls_platform_zeroize(chunk, sizeof(chunk));
        get_http().close_download_stream(http);

        emit("VERIFYING", manifest.version);
        emit_progress(types::fota_stage::verifying_integrity, size, size, types::fota_result::ok);

        uint8_t hash32[crypto::k_sha256_digest_len];
        sha.finish(hash32);

        types::fota_result verifyResult = verifier_.verify_firmware_image(hash32, manifest);
        mbedtls_platform_zeroize(hash32, sizeof(hash32));

        if (verifyResult != types::fota_result::ok) {
            writer.abort();
            set_error("Firmware verification failed (Code: %d)", static_cast<int>(verifyResult));
            return verifyResult;
        }

        emit("INSTALLING", manifest.version);
        emit_progress(types::fota_stage::flashing_starting, size, size, types::fota_result::ok);

        if (!writer.end()) {
            set_error("OTA Flash commit failed");
            return types::fota_result::err_flash;
        }

        emit_progress(types::fota_stage::flashing_complete, size, size, types::fota_result::ok);
        return types::fota_result::ok;
#endif
    }

    types::fota_result fota_client::do_update() {
        if (!select_active_network()) {
            return types::fota_result::err_http;
        }

        stats_.check_count++;
        stats_.last_check_ms = millis();
        emit("CHECKING", current_version_);

        types::fota_manifest manifest;
        types::fota_result res = check_for_update(manifest);
        if (res != types::fota_result::ok) return res;

        if (!manifest.update_available) {
            FOTA_LOGI(tag, "No firmware update available on remote server.");
            emit("NO_UPDATE", current_version_);
            return types::fota_result::no_update;
        }

        if (verify_signature_ && auto_fetch_public_key_ && !pki_.has_server_public_key()) {
            (void) fetch_public_key(manifest.public_key_id[0] != '\0' ? manifest.public_key_id : nullptr);
        }

        emit("DOWNLOADING", manifest.version);
        res = stream_verify_flash(manifest);
        if (res != types::fota_result::ok) {
            emit("FAILED", manifest.version, last_error_);
            emit_progress(types::fota_stage::failed, 0, 0, res);
            return res;
        }

        emit("COMPLETED", manifest.version);
        emit_progress(types::fota_stage::pending_reboot, manifest.file_size, manifest.file_size,
                      types::fota_result::ok);
        return types::fota_result::ok;
    }

    types::fota_result fota_client::perform_update() {
        auto res = types::fota_result::err_http;
        for (uint8_t i = 0; i <= retry_count_; ++i) {
            if (i > 0) {
                FOTA_LOGI(tag, "Retry attempt %u of %u waiting %u ms...", i, retry_count_, retry_delay_ms_);
                delay(retry_delay_ms_);
            }
            res = do_update();
            if (res == types::fota_result::ok || res == types::fota_result::no_update ||
                res == types::fota_result::err_sha256 || res == types::fota_result::err_signature ||
                res == types::fota_result::err_expired) {
                break;
            }
        }

        stats_.last_result = res;
        if (res == types::fota_result::ok) {
            stats_.update_count++;
            stats_.last_update_ms = millis();
#if FOTA_REBOOT_ON_SUCCESS
            FOTA_LOGI(tag, "Firmware update successfully written and verified! Restarting system...");
            esp_restart();
#endif
        } else if (res != types::fota_result::no_update) {
            stats_.fail_count++;
        }

        return res;
    }

    types::fota_result fota_client::report_progress(const char *target_version, const char *status,
                                                    const char *error_msg) {
        const char *dev_id = auth_.get_device_id();
        if (dev_id[0] == '\0') return types::fota_result::ok;

        char url[512], body[512];
        const int url_len = snprintf(url, sizeof(url), "%s%s", server_url_, FOTA_ENDPOINT_PROGRESS);
        if (url_len < 0 || static_cast<size_t>(url_len) >= sizeof(url)) {
            set_error("Progress report URL formatting failed");
            return types::fota_result::err_http;
        }

        const int body_len = snprintf(body, sizeof(body),
                                      R"({"device_id":"%s","target_version":"%s","status":"%s"})",
                                      dev_id, target_version ? target_version : "", status ? status : "");
        if (body_len < 0 || static_cast<size_t>(body_len) >= sizeof(body)) {
            set_error("Progress report JSON body overflow");
            return types::fota_result::err_json;
        }

        FOTA_LOGD(tag, "Sending progress report to %s | Payload: %s", url, body);
        get_http().post(url, body, nullptr, 0);
        return types::fota_result::ok;
    }
} // namespace fota
