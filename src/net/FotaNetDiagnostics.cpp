#include "FotaNetDiagnostics.h"
#include "utils/FotaLogger.h"

namespace fota::net::diag {
    static auto tag = "FotaNetDiag";

    client_metrics network_diagnostics::probe_health(fota_http_client &http_client,
                                                     const char *health_endpoint,
                                                     const uint32_t timeout_ms) {
        client_metrics metrics;
        if (!http_client.is_configured()) {
            FOTA_LOGD(tag, "Client interface not configured, skipping probe");
            return metrics;
        }

        if (!health_endpoint || health_endpoint[0] == '\0') {
            FOTA_LOGE(tag, "Health endpoint URL is empty or null!");
            return metrics;
        }

        char resp_buf[128]{0};
        const uint32_t start_time = millis();

        const int code = http_client.get(health_endpoint, resp_buf, sizeof(resp_buf), timeout_ms);
        const uint32_t duration = millis() - start_time;

        metrics.http_status_code = code;
        metrics.latency_ms = duration;

        if (code == 200) {
            metrics.connected = true;
            metrics.health_ok = true;
        } else if (code > 0) {
            metrics.connected = true;
            metrics.health_ok = false;
        } else {
            metrics.connected = false;
            metrics.health_ok = false;
        }

        FOTA_LOGD(tag, "Probe -> Status: %d | Latency: %u ms | Connected: %s | Healthy: %s",
                  code, duration, metrics.connected ? "YES" : "NO", metrics.health_ok ? "YES" : "NO");

        return metrics;
    }

    selection_result network_diagnostics::select_best_client(fota_http_client &primary_http,
                                                             fota_http_client &fallback_http,
                                                             const char *health_endpoint,
                                                             const uint32_t timeout_ms) {
        selection_result result;

        if (!primary_http.is_configured() && !fallback_http.is_configured()) {
            FOTA_LOGE(tag, "No network clients configured!");
            result.chosen_target = client_target::none;
            return result;
        }

        if (primary_http.is_configured() && !fallback_http.is_configured()) {
            FOTA_LOGI(tag, "Only Primary interface configured. Evaluating health...");
            result.primary_metrics = probe_health(primary_http, health_endpoint, timeout_ms);
            if (result.primary_metrics.health_ok) {
                result.chosen_target = client_target::primary;
            } else {
                FOTA_LOGW(tag, "Primary interface failed health check!");
                result.chosen_target = client_target::none;
            }
            return result;
        }

        if (!primary_http.is_configured() && fallback_http.is_configured()) {
            FOTA_LOGI(tag, "Only Fallback interface configured. Evaluating health...");
            result.fallback_metrics = probe_health(fallback_http, health_endpoint, timeout_ms);
            if (result.fallback_metrics.health_ok) {
                result.chosen_target = client_target::fallback;
            } else {
                FOTA_LOGW(tag, "Fallback interface failed health check!");
                result.chosen_target = client_target::none;
            }
            return result;
        }

        FOTA_LOGI(tag, "Evaluating Primary Interface...");
        result.primary_metrics = probe_health(primary_http, health_endpoint, timeout_ms);

        FOTA_LOGI(tag, "Evaluating Fallback Interface...");
        result.fallback_metrics = probe_health(fallback_http, health_endpoint, timeout_ms);

        if (result.primary_metrics.health_ok && result.fallback_metrics.health_ok) {
            if (result.primary_metrics.latency_ms <= result.fallback_metrics.latency_ms) {
                FOTA_LOGI(tag, "Both healthy. Primary selected (Lower Latency: %u ms vs %u ms)",
                          result.primary_metrics.latency_ms, result.fallback_metrics.latency_ms);
                result.chosen_target = client_target::primary;
            } else {
                FOTA_LOGI(tag, "Both healthy. Fallback selected (Lower Latency: %u ms vs %u ms)",
                          result.fallback_metrics.latency_ms, result.primary_metrics.latency_ms);
                result.chosen_target = client_target::fallback;
            }
        } else if (result.primary_metrics.health_ok) {
            FOTA_LOGI(tag, "Primary selected (Fallback interface unreachable or unhealthy)");
            result.chosen_target = client_target::primary;
        } else if (result.fallback_metrics.health_ok) {
            FOTA_LOGI(tag, "Fallback selected (Primary interface unreachable or unhealthy)");
            result.chosen_target = client_target::fallback;
        } else {
            FOTA_LOGE(tag, "CRITICAL: No healthy network interface available to reach FOTA server!");
            result.chosen_target = client_target::none;
        }

        return result;
    }
} // namespace fota::net::diag
