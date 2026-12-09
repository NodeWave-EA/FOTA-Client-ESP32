#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <FotaClient.h>
#include <ctime>

#ifndef WIFI_SSID
#define WIFI_SSID "your-ssid"
#endif
#ifndef WIFI_PASS
#define WIFI_PASS "your-password"
#endif

// TLS settings belong to the transport. Both objects live for the application's lifetime.
static WiFiClientSecure tls;
static fota::fota_client updater(tls);
static bool ready = false;

void setup() {
    Serial.begin(115200);
    const char *ca = FOTA_SERVER_CA_CERT;
    if (!ca || !*ca) {
        Serial.println("Set FOTA_SERVER_CA_CERT to your server's root CA PEM before connecting.");
        return;
    }
    tls.setCACert(ca);
    tls.setHandshakeTimeout(15);
    // Client has no portable connect-timeout API; configure it on the concrete transport.
    tls.setTimeout(FOTA_HTTP_TIMEOUT_MS);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    const uint32_t started = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - started < 30000) delay(100);
    if (WiFi.status() != WL_CONNECTED) return;
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    const uint32_t sync_started = millis();
    while (time(nullptr) < 1700000000 && millis() - sync_started < 30000) delay(100);
    if (time(nullptr) < 1700000000) return; // Certificate validation needs a valid clock.
    updater.begin();
    // Replace with application self-tests before confirming a newly installed image.
    updater.mark_healthy();
    ready = true;
}

void loop() {
#if FOTA_USE_SD_TEMP
    // Mount SD in setup() using your board's pins before enabling the staged example.
#else
    if (ready && WiFi.status() == WL_CONNECTED) updater.tick();
#endif
    delay(10);
}
