#include "FotaHealthWatchdog.h"
#include "config/FotaConfig.h"
#include "utils/FotaLogger.h"

#include <Arduino.h>
#include <esp_ota_ops.h>

namespace fota::watchdog {
    static auto tag = "FotaHealthWatchdog";

    void health_watchdog::init() {
#if FOTA_ROLLBACK_ENABLED
        const esp_partition_t *running = esp_ota_get_running_partition();
        esp_ota_img_states_t ota_state = ESP_OTA_IMG_UNDEFINED;

        if (running == nullptr) {
            FOTA_LOGE(tag, "Failed to retrieve running partition reference!");
            return;
        }

        if (esp_ota_get_state_partition(running, &ota_state) == ESP_OK) {
            if (ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
#if FOTA_HEALTH_TIMEOUT_MS > 0
                deadline_ms_ = millis() + FOTA_HEALTH_TIMEOUT_MS;
                pending_ = true;
                FOTA_LOGW(tag, "OTA partition pending verification! Health watchdog armed (%u ms)",
                          static_cast<unsigned>(FOTA_HEALTH_TIMEOUT_MS));
#else
                FOTA_LOGI(tag, "OTA partition pending verify — marking valid immediately (timeout disabled)");
                esp_ota_mark_app_valid_cancel_rollback();
#endif
            } else {
                FOTA_LOGD(tag, "Running partition state normal (state code: %d)", static_cast<int>(ota_state));
            }
        } else {
            FOTA_LOGE(tag, "Failed to query OTA state for running partition!");
        }
#else
        FOTA_LOGD(tag, "Rollback support is disabled in FotaConfig.h");
#endif
    }

    void health_watchdog::mark_healthy() {
        if (pending_) {
            if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) return;
            pending_ = false;
            deadline_ms_ = 0;
            FOTA_LOGI(tag, "Firmware marked healthy — rollback window cancelled successfully");
        } else {
            FOTA_LOGV(tag, "mark_healthy() called, but watchdog was not pending verification");
        }
    }

    void health_watchdog::tick() const {
#if FOTA_HEALTH_TIMEOUT_MS > 0
        if (pending_) {
            if (const uint32_t now = millis(); static_cast<int32_t>(now - deadline_ms_) >= 0) {
                FOTA_LOGE(tag, "Health watchdog EXPIRED! Triggering automatic firmware rollback and reboot...");
                delay(100); // Allow logger to flush serial stream
                esp_ota_mark_app_invalid_rollback_and_reboot();
            } else {
                const uint32_t remaining = deadline_ms_ - now;
                FOTA_LOGV(tag, "Health watchdog pending... Time remaining: %u ms", static_cast<unsigned>(remaining));
            }
        }
#endif
    }
} // namespace fota::watchdog
