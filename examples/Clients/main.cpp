#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <FotaClient.h>

static WiFiClientSecure primary_tls;
static fota::fota_client updater;

// Call after your application configures and connects its transports. A secure Ethernet
// or modem Client can be passed here without adding its implementation to the library.
void configure_updates(Client &primary, Client *fallback = nullptr) {
    updater.set_network_clients(&primary, fallback);
    updater.begin();
}

void setup() {
    Serial.begin(115200);
    updater.set_check_interval(0); // Enable after network setup and application self-tests.
    const char *ca = FOTA_SERVER_CA_CERT;
    if (ca && *ca) primary_tls.setCACert(ca);
    configure_updates(primary_tls);
}

void loop() {
    updater.tick(); // Also services the rollback health deadline.
    delay(10);
}
