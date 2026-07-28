#pragma once

#include "FotaHttpClient.h"

namespace fota::net::diag {
    /**
     * @brief Metrics recorded during an interface diagnostic probe.
     */
    struct client_metrics {
        bool connected{false};
        bool health_ok{false};
        uint32_t latency_ms{UINT32_MAX};
        int http_status_code{-1};
    };

    /**
     * @brief Identifies which client interface was selected.
     */
    enum class client_target {
        none,
        primary,
        fallback
    };

    /**
     * @brief Result container comparing primary vs fallback network interfaces.
     */
    struct selection_result {
        client_target chosen_target{client_target::none};
        client_metrics primary_metrics;
        client_metrics fallback_metrics;
    };

    /**
     * @brief Diagnostic and performance evaluation engine for FOTA network interfaces.
     */
    class network_diagnostics {
    public:
        network_diagnostics() = default;

        /**
         * @brief Evaluates health and latency of a single HTTP client interface.
         * @param http_client Reference to the initialized HTTP client transport.
         * @param health_endpoint Full URL or relative endpoint path to health endpoint.
         * @param timeout_ms Maximum time allowed for the health probe.
         */
        static client_metrics probe_health(
            fota_http_client &http_client,
            const char *health_endpoint,
            uint32_t timeout_ms = 3000
        );

        /**
         * @brief Probes both primary and fallback interfaces, compares health and latency, and selects optimal path.
         */
        static selection_result select_best_client(
            fota_http_client &primary_http,
            fota_http_client &fallback_http,
            const char *health_endpoint,
            uint32_t timeout_ms = 3000
        );
    };
} // namespace fota::net::diag
