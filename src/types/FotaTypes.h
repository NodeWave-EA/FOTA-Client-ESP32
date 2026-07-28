#pragma once

#include <Arduino.h>

namespace fota::types {
    // ─────────────────────────────
    // Result & Error Codes
    // ─────────────────────────────
    enum class fota_result : int8_t {
        ok = 0,
        no_update = 1,
        err_wifi = -1,
        err_http = -2,
        err_json = -3,
        err_sha256 = -4,
        err_signature = -5,
        err_flash = -6,
        err_size = -7,
        err_token = -8,
        err_pubkey = -9,
        err_algo = -10,
        err_download = -11,
        err_alloc = -12,
        err_progress = -13,
        err_expired = -14,
        err_unauthorized = -15,
        err_sd_card = -16,
        err_rollback = -17,
        err_busy = -18,
        err_timeout = -19,
        err_network = -20
    };

    // ─────────────────────────────
    // FOTA Execution States
    // ─────────────────────────────
    enum class fota_state : uint8_t {
        idle = 0,
        checking = 1,
        downloading = 2,
        verifying = 3,
        installing = 4,
        done = 5,
        failed = 6
    };

    // ─────────────────────────────
    // Granular Lifecycle Stages
    // ─────────────────────────────
    enum class fota_stage : uint8_t {
        idle,
        checking_update,
        manifest_received,
        fetching_pubkey,
        download_starting,
        download_progress,
        verifying_integrity,
        verifying_signature,
        flashing_starting,
        flashing_progress,
        flashing_complete,
        pending_reboot,
        failed
    };

    // ─────────────────────────────
    // Manifest Structure
    // ─────────────────────────────
    struct fota_manifest {
        bool update_available{false};
        char firmware_id[37]{0};
        char version[32]{0};
        char hardware_model[64]{0};
        char hash[65]{0};
        char hash_algorithm[16]{0};
        uint32_t file_size{0};
        char signature[512]{0};
        char signature_algorithm[16]{0};
        char public_key_id[17]{0};
        char download_url[1024]{0};
        uint32_t expires_in{0};
        char changelog[512]{0};
        char campaign_id[37]{0};
        uint32_t check_interval_secs{0};
    };

    // ─────────────────────────────
    // Progress Information Context
    // ─────────────────────────────
    struct fota_progress_info {
        fota_stage stage{fota_stage::idle};
        uint32_t bytes_written{0};
        uint32_t total_bytes{0};
        uint8_t percentage{0};
        fota_result status{fota_result::ok};
    };

    // ─────────────────────────────
    // Statistics Context
    // ─────────────────────────────
    struct fota_stats {
        uint32_t check_count{0};
        uint32_t update_count{0};
        uint32_t fail_count{0};
        uint32_t last_check_ms{0};
        uint32_t last_update_ms{0};
        fota_result last_result{fota_result::no_update};
    };

    // Callback signatures
    using fota_event_callback = void (*)(const char *stage, const char *version, const char *error);
    using fota_progress_callback = void (*)(const fota_progress_info &progress);

    // ─────────────────────────────
    // Helper Conversion Functions
    // ─────────────────────────────
    inline const char *fota_result_str(const fota_result r) {
        switch (r) {
            case fota_result::ok: return "OK";
            case fota_result::no_update: return "No update available";
            case fota_result::err_wifi: return "WiFi not connected";
            case fota_result::err_http: return "HTTP request failed";
            case fota_result::err_json: return "JSON parse error";
            case fota_result::err_sha256: return "SHA-256 mismatch";
            case fota_result::err_signature: return "Signature invalid";
            case fota_result::err_flash: return "Flash write failed";
            case fota_result::err_size: return "Firmware too large";
            case fota_result::err_token: return "Auth token not set";
            case fota_result::err_pubkey: return "Public key missing";
            case fota_result::err_algo: return "Unknown signature algorithm";
            case fota_result::err_download: return "Download failed";
            case fota_result::err_alloc: return "Memory allocation failed";
            case fota_result::err_progress: return "Progress report failed";
            case fota_result::err_expired: return "Download URL expired";
            case fota_result::err_unauthorized: return "HTTP 401/403 Unauthorized";
            case fota_result::err_sd_card: return "SD Card operation failed";
            case fota_result::err_rollback: return "Rollback verification failed";
            case fota_result::err_busy: return "FOTA process already running";
            case fota_result::err_timeout: return "Operation timed out";
            case fota_result::err_network: return "Network socket error";
            default: return "Unknown error";
        }
    }

    inline const char *fota_state_str(const fota_state s) {
        switch (s) {
            case fota_state::idle: return "IDLE";
            case fota_state::checking: return "CHECKING";
            case fota_state::downloading: return "DOWNLOADING";
            case fota_state::verifying: return "VERIFYING";
            case fota_state::installing: return "INSTALLING";
            case fota_state::done: return "DONE";
            case fota_state::failed: return "FAILED";
            default: return "UNKNOWN";
        }
    }

    inline const char *fota_stage_str(const fota_stage st) {
        switch (st) {
            case fota_stage::idle: return "idle";
            case fota_stage::checking_update: return "checking_update";
            case fota_stage::manifest_received: return "manifest_received";
            case fota_stage::fetching_pubkey: return "fetching_pubkey";
            case fota_stage::download_starting: return "download_starting";
            case fota_stage::download_progress: return "download_progress";
            case fota_stage::verifying_integrity: return "verifying_integrity";
            case fota_stage::verifying_signature: return "verifying_signature";
            case fota_stage::flashing_starting: return "flashing_starting";
            case fota_stage::flashing_progress: return "flashing_progress";
            case fota_stage::flashing_complete: return "flashing_complete";
            case fota_stage::pending_reboot: return "pending_reboot";
            case fota_stage::failed: return "failed";
            default: return "unknown";
        }
    }

    inline bool fota_is_error(const fota_result r) {
        return static_cast<int8_t>(r) < 0;
    }
} // namespace fota
