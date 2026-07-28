#include "FotaUserConfig.h"
#include <FotaClient.h>
#include <HTTPClient.h>
#include <WiFi.h>

#include "utils/FotaLogger.h"

static fota::fota_client fota_client;
SET_LOOP_TASK_STACK_SIZE(32 * 1024);
static auto tag = "Firmware v1.0.0";


void setup() {
    Serial.begin(115200);

    log_i("╔══════════════════════════════════╗");
    log_i("║   Firmware  v%-6s  — RUNNING    ║", FOTA_CURRENT_VERSION);
    log_i("╚══════════════════════════════════╝");

    log_i("Connecting to WiFi: %s", WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    while (WiFi.status() != WL_CONNECTED)
        delay(500);
    FOTA_LOGI(tag, "Connected!  IP: %s  RSSI: %d dBm",
              WiFi.localIP().toString().c_str(), WiFi.RSSI());

    log_i("Testing server: %s/health", FOTA_SERVER_URL);
    {
        HTTPClient http;
        http.begin(String(FOTA_SERVER_URL) + "/health");
        const int code = http.GET();
        if (code == 200) {
            log_i("Health check OK");
        } else {
            log_w("Health check HTTP %d", code);
        }
        http.end();
    }

    fota_client.begin();
    fota_client.set_ca_cert(nullptr);

    log_i("Checking for firmware update...");
    const fota::fota_result result = fota_client.perform_update();

    switch (result) {
        case fota::fota_result::ok:
            log_i("Flashed successfully! Rebooting in 3 s...");
            delay(3000);
            ESP.restart();
            break;
        case fota::fota_result::no_update:
            log_i("Up to date (v%s). Polling every %u s.",
                  FOTA_CURRENT_VERSION,
                  fota_client.get_check_interval() ? fota_client.get_check_interval() : 7u * 24u * 3600u);
            break;
        default:
            log_e("OTA failed: %s | %s", fota::fota_result_str(result), fota_client.last_error());
            break;
    }
}

static unsigned long last_check_ms = 0;

void loop() {
    const uint32_t interval_secs = fota_client.get_check_interval() > 0
                                       ? fota_client.get_check_interval()
                                       : 7UL * 24UL * 3600UL;
    if (millis() - last_check_ms >= static_cast<unsigned long>(interval_secs) * 1000UL) {
        last_check_ms = millis();
        log_i("Periodic OTA check (interval=%u s)...", interval_secs);
        const fota::fota_result r = fota_client.perform_update();
        if (r == fota::fota_result::ok) {
            log_i("Rebooting...");
            delay(3000);
            ESP.restart();
        } else if (r != fota::fota_result::no_update)
            log_e("OTA failed: %s | %s", fota::fota_result_str(r), fota_client.last_error());
    }
    delay(1000);
}
