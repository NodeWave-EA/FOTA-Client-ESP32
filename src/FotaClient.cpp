#include "FotaClient.h"
#include "crypto/FotaCrypto.h"
#include "utils/FotaLogger.h"
#include "storage/FotaOtaWriter.h"
#include <ArduinoJson.h>
#include <esp_system.h>
#include <new>
#include <mbedtls/platform_util.h>
#include <cstdarg>
#include <cstdio>
#include <algorithm>
#include <memory>

namespace fota {
    static auto tag = "FotaClient";
    constexpr int http_ok = 200;
    static String query_value(const char *text) {
        String encoded;
        constexpr char hex[] = "0123456789ABCDEF";
        for (const unsigned char *p = reinterpret_cast<const unsigned char *>(text); *p; ++p) {
            if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.' || *p == '~') encoded += static_cast<char>(*p);
            else { encoded += '%'; encoded += hex[*p >> 4]; encoded += hex[*p & 15]; }
        }
        return encoded;
    }

    fota_client::fota_client()
        : auth_(pki_),
          verifier_(pki_) {
        set_check_interval(FOTA_CHECK_INTERVAL_SEC);
        reset_stats();
    }

    void fota_client::begin(const char *server_url, const char *hardware_model,
                            const char *current_version, const char *auth_token,
                            const char *device_id, const char *nvs_partition) {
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

        primary_http_.set_auth_origin(server_url_);
        fallback_http_.set_auth_origin(server_url_);

        pki_.load_from_nvs(FOTA_NVS_SEC_NAMESPACE, nvs_partition);

        if (auth_token && auth_token[0] != '\0') set_auth_token(auth_token);
        if (device_id && device_id[0] != '\0') set_device_id(device_id);

        if constexpr (FOTA_SIGNING_PUBLIC_KEY[0] != '\0') {
            set_public_key(FOTA_SIGNING_PUBLIC_KEY);
        }

        fota::log::fota_logger::instance().set_level(static_cast<fota::log::level>(FOTA_LOG_LEVEL));

        FOTA_LOGI(tag, "FotaClient Engine Initialized | Server: %s", server_url_);
        FOTA_LOGI(tag, "System Info -> Hardware: %s | Active Version: %s | Device ID: %s",
                  hardware_model_, current_version_, auth_.get_device_id());

        watchdog_.init();
    }

    void fota_client::set_auth_token(const char *token) {
        auth_.set_static_token(token);
        primary_http_.set_auth_token(auth_.get_static_token());
        fallback_http_.set_auth_token(auth_.get_static_token());
    }

    void fota_client::set_device_id(const char *device_id) {
        auth_.set_device_id(device_id);
    }

    void fota_client::set_public_key(const char *pem) {
        pki_.set_server_public_key(pem);
    }

    bool fota_client::select_active_network() {
        primary_http_.set_auth_token(auth_.get_static_token());
        fallback_http_.set_auth_token(auth_.get_static_token());
        if (!fallback_http_.is_configured()) {
            active_http_ = &primary_http_;
            return primary_http_.is_configured();
        }

        char health_url[512];
        if (const int len = snprintf(health_url, sizeof(health_url), "%s%s", server_url_, FOTA_ENDPOINT_HEALTH);
            len < 0 || static_cast<size_t>(len) >= sizeof(health_url)) {
            set_error("Health endpoint URL formatting failed");
            return false;
        }

        FOTA_LOGI(tag, "Running network diagnostics and health probe prior to update...");
        const auto selection = net::diag::network_diagnostics::select_best_client(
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
        primary_http_.set_auth_token(auth_.get_static_token());
        fallback_http_.set_auth_token(auth_.get_static_token());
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
        if (FOTA_REPORT_PROGRESS && strcmp(stage, "CHECKING") != 0 && strcmp(stage, "NO_UPDATE") != 0) {
            (void) report_progress(version, stage, (err[0] != '\0') ? err : nullptr);
        }
    }

    void fota_client::emit_progress(const types::fota_stage stage, const uint32_t written, const uint32_t total,
                                    const types::fota_result status) const {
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

        if (check_interval_secs_ > 0 && !is_updating() && state_ != types::fota_state::done) {
            const uint32_t now = millis();

            if (const uint32_t interval_ms = check_interval_secs_ * 1000;
                stats_.last_check_ms == 0 || (now - stats_.last_check_ms >= interval_ms)) {
                FOTA_LOGD(tag, "Periodic check interval (%u s) elapsed. Invoking scheduled check...",
                          check_interval_secs_);
                stats_.last_check_ms = now; // Update check timestamp before execution
                (void) perform_update();
            }
        }
    }

    types::fota_result fota_client::fetch_public_key(const char *expected_key_id) {
        if (!active_http_ && !select_active_network()) {
            return types::fota_result::err_http;
        }

        char url[512];
        if (const int url_len = snprintf(url, sizeof(url), "%s%s", server_url_, FOTA_ENDPOINT_PUBLIC_KEY);
            url_len < 0 || static_cast<size_t>(url_len) >= sizeof(url)) {
            set_error("Public key fetch URL formatting overflow");
            return types::fota_result::err_http;
        }

        emit_progress(types::fota_stage::fetching_pubkey, 0, 0, types::fota_result::ok);
        FOTA_LOGD(tag, "Fetching public key from endpoint: %s", url);

        const auto resp_buf = std::unique_ptr<char[]>(new (std::nothrow) char[FOTA_MAX_RESPONSE_SIZE]{});
        if (!resp_buf) return types::fota_result::err_alloc;
        if (const int code = get_http().get(url, resp_buf.get(), FOTA_MAX_RESPONSE_SIZE); code != http_ok) {
            set_error("Fetch public key HTTP error: %d | Payload: %s", code, resp_buf.get());
            active_http_ = nullptr; // Reset socket on network fault
            return types::fota_result::err_http;
        }

        JsonDocument doc;
        if (deserializeJson(doc, resp_buf.get())) {
            set_error("Failed to parse public key JSON response payload");
            return types::fota_result::err_json;
        }

        const char *pem = doc["public_key_pem"] | "";
        if (pem[0] == '\0') {
            set_error("Public key PEM field empty in response");
            return types::fota_result::err_pubkey;
        }

        if (expected_key_id && strcmp(expected_key_id, doc["key_id"] | (doc["public_key_id"] | "")) != 0) {
            set_error("Signing public key ID does not match manifest");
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
                                     server_url_, FOTA_ENDPOINT_CHECK, query_value(hardware_model_).c_str(), query_value(current_version_).c_str(),
                                     (dev_id[0] != '\0') ? "&device_id=" : "", query_value(dev_id).c_str());
        if (url_len < 0 || static_cast<size_t>(url_len) >= sizeof(url)) {
            set_error("OTA check URL buffer overflow");
            return types::fota_result::err_http;
        }

        emit_progress(types::fota_stage::checking_update, 0, 0, types::fota_result::ok);
        FOTA_LOGD(tag, "Checking update endpoint: %s", url);

        // Allocate buffer on HEAP instead of STACK to prevent stack overflow
        manifest = types::fota_manifest{};
        const auto resp_buf = std::unique_ptr<char[]>(new (std::nothrow) char[FOTA_MAX_RESPONSE_SIZE]{});
        if (!resp_buf) return types::fota_result::err_alloc;

        if (const int code = get_http().get(url, resp_buf.get(), FOTA_MAX_RESPONSE_SIZE); code != http_ok) {
            set_error("Check update HTTP failed with status code %d", code);
            active_http_ = nullptr; // Force socket re-evaluation on timeout or drop
            return types::fota_result::err_http;
        }

        JsonDocument doc;
        if (deserializeJson(doc, resp_buf.get())) {
            set_error("Check update JSON payload parsing failed");
            return types::fota_result::err_json;
        }

        if (!doc.is<JsonObject>() || !doc["update_available"].is<bool>()) return types::fota_result::err_json;
        manifest.update_available = doc["update_available"].as<bool>();
        if (manifest.update_available) {
            bool fields_valid = true;
            const auto copy_field = [&doc, &fields_valid](const char *key, char *dest, size_t capacity, const char *fallback = "") {
                const char *value = doc[key] | fallback;
                if (strlen(value) >= capacity) { fields_valid = false; return; }
                memcpy(dest, value, strlen(value) + 1);
            };
            copy_field("firmware_id", manifest.firmware_id, sizeof(manifest.firmware_id));
            copy_field("version", manifest.version, sizeof(manifest.version));
            copy_field("hardware_model", manifest.hardware_model, sizeof(manifest.hardware_model));
            copy_field(doc["hash"].is<const char *>() ? "hash" : "checksum", manifest.hash, sizeof(manifest.hash));
            copy_field("hash_algorithm", manifest.hash_algorithm, sizeof(manifest.hash_algorithm), "SHA256");
            copy_field("signature", manifest.signature, sizeof(manifest.signature));
            copy_field("signature_algorithm", manifest.signature_algorithm, sizeof(manifest.signature_algorithm), "ECDSA_P256");
            copy_field("public_key_id", manifest.public_key_id, sizeof(manifest.public_key_id));
            copy_field("download_url", manifest.download_url, sizeof(manifest.download_url));
            copy_field("changelog", manifest.changelog, sizeof(manifest.changelog));
            copy_field("campaign_id", manifest.campaign_id, sizeof(manifest.campaign_id));
            if (!fields_valid || !doc["file_size"].is<uint32_t>()) return types::fota_result::err_json;
            manifest.file_size = doc["file_size"].as<uint32_t>();
            manifest.expires_in = doc["expires_in"] | 0u;
            if (manifest.hardware_model[0] && strcmp(manifest.hardware_model, hardware_model_) != 0) {
                set_error("Manifest hardware model does not match device");
                return types::fota_result::err_json;
            }
        }

        if (doc["check_interval_seconds"].is<uint32_t>()) {
            manifest.check_interval_secs = doc["check_interval_seconds"].as<uint32_t>();
        } else {
            manifest.check_interval_secs = doc["check_interval_secs"] | 0u;
        }

        if (manifest.check_interval_secs > 0) {
            set_check_interval(manifest.check_interval_secs);
            FOTA_LOGI(tag, "Updated check interval from server: %u seconds", check_interval_secs_);
        }

        emit_progress(types::fota_stage::manifest_received, 0, manifest.file_size, types::fota_result::ok);

        FOTA_LOGI(tag, "Manifest evaluation complete -> Update Available: %s | Target: %s | Size: %u bytes",
                  manifest.update_available ? "YES" : "NO", manifest.version, manifest.file_size);

        if (const types::fota_result verify_res = verify::fota_verify::verify_manifest(manifest, current_version_);
            verify_res != types::fota_result::ok) {
            if (verify_res == types::fota_result::err_expired) {
                set_error("Anti-rollback validation failure: Version %s rejected", manifest.version);
            }
            return verify_res;
        }

        return types::fota_result::ok;
    }

#if FOTA_USE_SD_TEMP
    // -------------------------------------------------------------------------
    // SD CARD STAGING UPDATE PIPELINE
    // -------------------------------------------------------------------------
    types::fota_result fota_client::process_sd_staged_update(const types::fota_manifest &manifest) {
        FOTA_LOGD(tag, "Executing modular SD card staged update path...");

        const storage::sd_staging staging(SD, FOTA_SD_TEMP_PATH);

        // 1. Download payload to SD card
        emit_progress(types::fota_stage::download_starting, 0, manifest.file_size, types::fota_result::ok);

        const bool downloaded = staging.download_to_sd(get_http(), manifest.download_url, manifest.file_size,
                                                       [this](const size_t written, const size_t total) {
                                                           emit_progress(
                                                               types::fota_stage::download_progress, written, total,
                                                               types::fota_result::ok);
                                                       });

        if (!downloaded) {
            set_error("SD staging download failed or dropped prematurely");
            active_http_ = nullptr;
            return types::fota_result::err_download;
        }

        // 2. Cryptographic Integrity & Signature Verification over SD binary
        emit("VERIFYING", manifest.version);
        emit_progress(types::fota_stage::verifying_integrity, manifest.file_size, manifest.file_size,
                      types::fota_result::ok);

        uint8_t hash32[crypto::k_sha256_digest_len];
        if (!staging.compute_sha256(hash32)) {
            (void) staging.clear_staged_file();
            set_error("Failed to compute SHA256 digest from staged SD binary");
            return types::fota_result::err_sha256;
        }

        types::fota_result verify_res = verifier_.verify_firmware_image(hash32, manifest, verify_signature_);
        mbedtls_platform_zeroize(hash32, sizeof(hash32));

        if (verify_res != types::fota_result::ok) {
            (void) staging.clear_staged_file();
            set_error("Staged firmware verification failure (Code: %d)", static_cast<int>(verify_res));
            return verify_res;
        }

        // 3. Flash staged binary from SD into internal ESP32 OTA Partition
        emit("INSTALLING", manifest.version);
        emit_progress(types::fota_stage::flashing_starting, 0, manifest.file_size, types::fota_result::ok);

        storage::ota_writer writer;
        const bool flashed = staging.flash_staged_to_ota(writer, [this](const size_t written, const size_t total) {
            emit_progress(types::fota_stage::flashing_progress, written, total, types::fota_result::ok);
        });

        if (!flashed) {
            // Clear invalid staged binary from SD to break retry loops
            (void) staging.clear_staged_file();
            set_error("Failed to write staged firmware binary from SD into OTA partition");
            return types::fota_result::err_flash;
        }

        emit_progress(types::fota_stage::flashing_complete, manifest.file_size, manifest.file_size,
                      types::fota_result::ok);
        return types::fota_result::ok;
    }

#else
    // -------------------------------------------------------------------------
    // DIRECT FLASH STREAMING PIPELINE
    // -------------------------------------------------------------------------
    types::fota_result fota_client::process_direct_stream_update(const types::fota_manifest &manifest) {
        FOTA_LOGD(tag, "Executing direct flash streaming update path...");

        emit_progress(types::fota_stage::download_starting, 0, manifest.file_size, types::fota_result::ok);

        Stream *stream = nullptr;
        int size = -1;

        if (int code = -1; !get_http().open_download_stream(manifest.download_url, code, size, stream, 0, manifest.file_size)) {
            set_error("Download stream opening failed with status code: %d", code);
            get_http().close_download_stream();
            active_http_ = nullptr;
            return types::fota_result::err_download;
        }

        if (!stream) {
            set_error("Download stream returned null stream pointer!");
            get_http().close_download_stream();
            active_http_ = nullptr;
            return types::fota_result::err_download;
        }

        if (size <= 0 || static_cast<uint32_t>(size) != manifest.file_size || static_cast<size_t>(size) > FOTA_MAX_FIRMWARE_SIZE) {
            set_error("Invalid or excessive firmware image size: %d bytes", size);
            get_http().close_download_stream();
            return types::fota_result::err_size;
        }

        crypto::sha256 sha;
        const auto chunk = std::unique_ptr<uint8_t[]>(new (std::nothrow) uint8_t[FOTA_HTTP_RX_BUFFER_SIZE]);
        if (!chunk) {
            get_http().close_download_stream();
            return types::fota_result::err_alloc;
        }
        storage::ota_writer writer;

        if (!writer.begin(size)) {
            set_error("OTA Flash initialization failed");
            get_http().close_download_stream();
            return types::fota_result::err_flash;
        }

        size_t written = 0;
        uint32_t last_log_time = millis();
        uint32_t last_data = millis();

        while (written < static_cast<size_t>(size)) {
            if (const int avail = stream->available(); avail > 0) {
                const size_t to_read = std::min({static_cast<size_t>(avail), static_cast<size_t>(FOTA_HTTP_RX_BUFFER_SIZE), static_cast<size_t>(size) - written});
                if (const size_t got = stream->readBytes(reinterpret_cast<char *>(chunk.get()), to_read); got > 0) {
                    sha.update(chunk.get(), got);
                    if (!writer.write(chunk.get(), got)) {
                        set_error("Flash write failed at offset %u", written);
                        writer.abort();
                        mbedtls_platform_zeroize(chunk.get(), FOTA_HTTP_RX_BUFFER_SIZE);
                        get_http().close_download_stream();
                        return types::fota_result::err_flash;
                    }
                    written += got;
                    last_data = millis();

                    emit_progress(types::fota_stage::download_progress, written, size, types::fota_result::ok);

                    if (millis() - last_log_time >= 2000) {
                        last_log_time = millis();
                        FOTA_LOGI(tag, "Flash progress: %u / %d bytes (%u%%)", written, size, (written * 100) / size);
                    }
                }
            } else if (millis() - last_data >= FOTA_DOWNLOAD_TIMEOUT_MS || !get_http().is_download_connected()) {
                set_error("Stream connection dropped at %u / %d bytes", written, size);
                writer.abort();
                mbedtls_platform_zeroize(chunk.get(), FOTA_HTTP_RX_BUFFER_SIZE);
                get_http().close_download_stream();
                active_http_ = nullptr;
                return types::fota_result::err_download;
            }
            delay(1);
#if FOTA_WATCHDOG_FEED
            yield();
#endif
        }

        mbedtls_platform_zeroize(chunk.get(), FOTA_HTTP_RX_BUFFER_SIZE);
        get_http().close_download_stream();

        emit("VERIFYING", manifest.version);
        emit_progress(types::fota_stage::verifying_integrity, size, size, types::fota_result::ok);

        uint8_t hash32[crypto::k_sha256_digest_len];
        sha.finish(hash32);

        types::fota_result verify_result = verifier_.verify_firmware_image(hash32, manifest, verify_signature_);
        mbedtls_platform_zeroize(hash32, sizeof(hash32));

        if (verify_result != types::fota_result::ok) {
            writer.abort();
            set_error("Firmware verification failed (Code: %d)", static_cast<int>(verify_result));
            return verify_result;
        }

        emit("INSTALLING", manifest.version);
        emit_progress(types::fota_stage::flashing_starting, size, size, types::fota_result::ok);

        if (!writer.end()) {
            set_error("OTA Flash commit failed");
            return types::fota_result::err_flash;
        }

        emit_progress(types::fota_stage::flashing_complete, size, size, types::fota_result::ok);
        return types::fota_result::ok;
    }
#endif

    types::fota_result fota_client::do_update() {
        if (!select_active_network()) {
            state_ = types::fota_state::idle;
            return types::fota_result::err_http;
        }

        stats_.check_count++;
        stats_.last_check_ms = millis();
        emit("CHECKING", current_version_);

        types::fota_manifest manifest;
        types::fota_result res = check_for_update(manifest);
        if (res != types::fota_result::ok) {
            if (res == types::fota_result::no_update) {
                emit("NO_UPDATE", current_version_);
            } else {
                emit("FAILED", current_version_, last_error_);
            }
            state_ = types::fota_state::idle;
            return res;
        }

        if (!manifest.update_available) {
            FOTA_LOGI(tag, "No firmware update available on remote server.");
            emit("NO_UPDATE", current_version_);
            state_ = types::fota_state::idle;
            return types::fota_result::no_update;
        }

        if (verify_signature_ && manifest.signature[0] == '\0') {
            set_error("Manifest has no required firmware signature");
            return types::fota_result::err_signature;
        }
        if (verify_signature_ && strcmp(manifest.signature_algorithm, "ECDSA_P256") != 0 &&
            strcmp(manifest.signature_algorithm, "RSA_SHA256") != 0) {
            set_error("Unsupported firmware signature algorithm");
            return types::fota_result::err_algo;
        }
        if (verify_signature_ && auto_fetch_public_key_ && !pki_.has_server_public_key()) {
            res = fetch_public_key(manifest.public_key_id[0] != '\0' ? manifest.public_key_id : nullptr);
            if (res != types::fota_result::ok) return res;
        }
        if (verify_signature_ && !pki_.has_server_public_key()) {
            set_error("Firmware signing key is not configured");
            return types::fota_result::err_pubkey;
        }

        emit("DOWNLOADING", manifest.version);

#if FOTA_USE_SD_TEMP
        res = process_sd_staged_update(manifest);
#else
        res = process_direct_stream_update(manifest);
#endif

        if (res != types::fota_result::ok) {
            emit("FAILED", manifest.version, last_error_);
            emit_progress(types::fota_stage::failed, 0, 0, res);
            state_ = types::fota_state::idle;
            return res;
        }

        emit("COMPLETED", manifest.version);
        emit_progress(types::fota_stage::pending_reboot, manifest.file_size, manifest.file_size,
                      types::fota_result::ok);
        return types::fota_result::ok;
    }

    types::fota_result fota_client::perform_update() {
        if (updating_ || state_ == types::fota_state::done) return types::fota_result::err_busy;
        if (watchdog_.is_pending()) return types::fota_result::err_rollback;
        updating_ = true;
        last_error_[0] = '\0';
        auto res = types::fota_result::err_http;
        for (uint16_t i = 0; i <= retry_count_; ++i) {
            if (i > 0) {
                FOTA_LOGI(tag, "Retry attempt %u of %u waiting %u ms...", i, retry_count_, retry_delay_ms_);
                delay(retry_delay_ms_);
            }
            res = do_update();

            // Immediately abort retries on successful, empty, or unrecoverable verification/flash errors
            if (res == types::fota_result::ok || res == types::fota_result::no_update ||
                res == types::fota_result::err_sha256 || res == types::fota_result::err_signature ||
                res == types::fota_result::err_expired || res == types::fota_result::err_flash) {
                break;
            }
        }

        // Fail-safe: ensure engine state is always returned to IDLE if no update was applied
        if (res != types::fota_result::ok) {
            state_ = types::fota_state::idle;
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

        updating_ = false;
        return res;
    }

    types::fota_result fota_client::report_progress(const char *target_version, const char *status,
                                                    const char *error_msg) {
        const char *dev_id = auth_.get_device_id();
        if (dev_id[0] == '\0') return types::fota_result::ok;

        if (!FOTA_REPORT_PROGRESS) return types::fota_result::ok;
        char url[512], body[512];
        if (const int url_len = snprintf(url, sizeof(url), "%s%s", server_url_, FOTA_ENDPOINT_PROGRESS);
            url_len < 0 || static_cast<size_t>(url_len) >= sizeof(url)) {
            set_error("Progress report URL formatting failed");
            return types::fota_result::err_http;
        }

        JsonDocument doc;
        doc["device_id"] = dev_id;
        doc["target_version"] = target_version ? target_version : "";
        doc["status"] = status ? status : "";
        if (error_msg && *error_msg) doc["error_message"] = error_msg;
        if (measureJson(doc) >= sizeof(body)) return types::fota_result::err_json;
        serializeJson(doc, body, sizeof(body));
        const int code = get_http().post(url, body, nullptr, 0);
        return code >= 200 && code < 300 ? types::fota_result::ok : types::fota_result::err_progress;
    }
} // namespace fota
