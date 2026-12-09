#include <Arduino.h>
#include <Client.h>
#include <FotaClient.h>

// Deliberately derives directly from Arduino Client, with no WiFi/NetworkClient base.
class ExternalSecureClient final : public Client {
public:
    int connect(IPAddress, uint16_t) override { return 0; }
    int connect(const char *, uint16_t) override { return 0; }
    size_t write(uint8_t) override { return 0; }
    size_t write(const uint8_t *, size_t) override { return 0; }
    int available() override { return 0; }
    int read() override { return -1; }
    int read(uint8_t *, size_t) override { return -1; }
    int peek() override { return -1; }
    void flush() override {}
    void stop() override {}
    uint8_t connected() override { return 0; }
    operator bool() override { return true; }
};
static ExternalSecureClient transport;
static fota::fota_client updater(transport);
void setup() {
    Serial.begin(115200);
    updater.begin("https://updates.example.com", "esp32-test", "1.0.0");
    updater.set_retry_count(0);
    updater.set_check_interval(0);
    // Links the whole download, verification and partition-writing path, with no network.
    (void)updater.perform_update();
    Serial.printf("sizeof(fota_client)=%u\n", static_cast<unsigned>(sizeof(updater)));
}
void loop() { updater.tick(); delay(10); }
