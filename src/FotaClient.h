#pragma once

#include <Client.h>
#include <NetworkClient.h>
#include "config/FotaConfig.h"
#include "types/FotaTypes.h"
#include "pki/DevicePKI.h"
#include "auth/DeviceAuth.h"
#include "verify/FotaVerify.h"
#include "net/FotaHttpClient.h"
#include "net/FotaNetDiagnostics.h"
#include "storage/FotaOtaWriter.h"
#include "watchdog/FotaHealthWatchdog.h"

#if FOTA_USE_SD_TEMP
#include "storage/FotaSdStaging.h"
#endif

namespace fota {
    class fota_client {
    public:
        fota_client();

        ~fota_client() = default;

        void begin(const char *server_url = FOTA_SERVER_URL,
                   const char *hardware_model = FOTA_HARDWARE_MODEL,
                   const char *current_version = FOTA_CURRENT_VERSION,
                   const char *auth_token = FOTA_AUTH_TOKEN,
                   const char *device_id = FOTA_DEVICE_ID,
                   const char *nvs_partition = nullptr);

        // Primary Network Client Setters
        void set_primary_client(NetworkClient *client) { primary_http_.set_network_client(client); }
        void set_primary_client(NetworkClient &client) { primary_http_.set_network_client(&client); }
        void set_primary_client(Client *client) { primary_http_.set_network_client(client); }
        void set_primary_client(Client &client) { primary_http_.set_network_client(&client); }

        // Fallback Network Client Setters
        void set_fallback_client(NetworkClient *client) { fallback_http_.set_network_client(client); }
        void set_fallback_client(NetworkClient &client) { fallback_http_.set_network_client(&client); }
        void set_fallback_client(Client *client) { fallback_http_.set_network_client(client); }
        void set_fallback_client(Client &client) { fallback_http_.set_network_client(&client); }

        // Standard Single Client Setters
        void set_network_client(NetworkClient *client) { set_primary_client(client); }
        void set_network_client(NetworkClient &client) { set_primary_client(&client); }
        void set_network_client(Client *client) { set_primary_client(client); }
        void set_network_client(Client &client) { set_primary_client(&client); }

        // Dual Network Client Setters
        void set_network_clients(NetworkClient *primary, NetworkClient *fallback = nullptr) {
            set_primary_client(primary);
            if (fallback) set_fallback_client(fallback);
        }

        void set_network_clients(Client *primary, Client *fallback = nullptr) {
            set_primary_client(primary);
            if (fallback) set_fallback_client(fallback);
        }

        // Configuration & Credentials Forwarders
        void set_auth_token(const char *token);

        void set_device_id(const char *device_id);

        void set_ca_cert(const char *pem);

        void set_client_cert(const char *pem);

        void set_client_key(const char *pem);

        void set_public_key(const char *pem);

        void set_verify_signature(const bool enable) { verify_signature_ = enable; }
        void set_auto_fetch_public_key(const bool enable) { auto_fetch_public_key_ = enable; }
        void on_event(const types::fota_event_callback cb) { event_cb_ = cb; }
        void on_progress(const types::fota_progress_callback cb) { progress_cb_ = cb; }
        void set_retry_count(const uint8_t count) { retry_count_ = count; }
        void set_retry_delay(const uint32_t ms) { retry_delay_ms_ = ms; }

        // Submodule Accessors
        [[nodiscard]] pki::device_pki &get_pki() { return pki_; }
        [[nodiscard]] auth::device_auth &get_auth() { return auth_; }
        [[nodiscard]] verify::fota_verify &get_verifier() { return verifier_; }

        // Operations
        [[nodiscard]] types::fota_result fetch_public_key(const char *expected_key_id = nullptr);

        [[nodiscard]] types::fota_result check_for_update(types::fota_manifest &manifest);

        [[nodiscard]] types::fota_result perform_update();

        // Check Interval Controls
        void set_check_interval(const uint32_t seconds) { check_interval_secs_ = std::max<uint32_t>(seconds, 30); }
        [[nodiscard]] uint32_t get_check_interval() const { return check_interval_secs_; }

        // Watchdog & Periodic Worker
        void mark_healthy() { watchdog_.mark_healthy(); }

        void tick();

        [[nodiscard]] bool is_health_pending() const { return watchdog_.is_pending(); }

        // State & Statistics
        [[nodiscard]] types::fota_state get_state() const { return state_; }

        [[nodiscard]] bool is_updating() const {
            return state_ > types::fota_state::idle && state_ < types::fota_state::done;
        }

        [[nodiscard]] const types::fota_stats &get_stats() const { return stats_; }

        void reset_stats();

        [[nodiscard]] types::fota_result report_progress(const char *target_version, const char *status,
                                                         const char *error_msg = nullptr);

        [[nodiscard]] const char *last_error() const { return last_error_; }

    private:
        bool select_active_network();

        net::fota_http_client &get_http();

        types::fota_result do_update();

#if FOTA_USE_SD_TEMP
        types::fota_result process_sd_staged_update(const types::fota_manifest &manifest);
#else
        types::fota_result process_direct_stream_update(const types::fota_manifest &manifest);
#endif

        void emit(const char *stage, const char *version, const char *error = nullptr);

        void emit_progress(types::fota_stage stage, uint32_t written, uint32_t total, types::fota_result status) const;

        void set_error(const char *fmt, ...);

        char server_url_[256]{0};
        char hardware_model_[64]{0};
        char current_version_[32]{0};
        char auth_token_[128]{0};
        char last_error_[128]{0};

        uint32_t check_interval_secs_{FOTA_CHECK_INTERVAL_SEC};

        types::fota_event_callback event_cb_{nullptr};
        types::fota_progress_callback progress_cb_{nullptr};

        uint8_t retry_count_{FOTA_RETRY_COUNT};
        uint32_t retry_delay_ms_{FOTA_RETRY_DELAY_MS};

        bool verify_signature_{FOTA_VERIFY_SIGNATURE != 0};
        bool auto_fetch_public_key_{FOTA_AUTO_FETCH_PUBLIC_KEY != 0};

        types::fota_state state_{types::fota_state::idle};
        types::fota_stats stats_;

        // Security & Verification Submodules
        pki::device_pki pki_;
        auth::device_auth auth_;
        verify::fota_verify verifier_;

        net::fota_http_client primary_http_;
        net::fota_http_client fallback_http_;
        net::fota_http_client *active_http_{nullptr};

        watchdog::health_watchdog watchdog_;
    };
} // namespace fota
