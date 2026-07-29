#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// Use EC200 modem definition for Quectel EC200U series
#define TINY_GSM_MODEM_BG96
#include <TinyGsmClient.h>

#include "FotaUserConfig.h"
#include "FotaClient.h"

// =============================================================================
// NETWORK CREDENTIALS & HARDWARE PINS
// =============================================================================

// Wi-Fi Credentials
constexpr char wifi_ssid[] = WIFI_SSID;
constexpr char wifi_pass[] = WIFI_PASS;

// Cellular Credentials (Hologram Global SIM)
constexpr char apn[] = "hologram";
constexpr char gprs_user[] = "";
constexpr char gprs_pass[] = "";

// SD Card SPI Pins (Hardware Verified)
constexpr uint8_t sd_cs_pin = 39;
constexpr uint8_t spi_sck_pin = 38;
constexpr uint8_t spi_miso_pin = 41;
constexpr uint8_t spi_mosi_pin = 40;

// GSM UART & Power Control Pins (Hardware Verified)
constexpr uint8_t gsm_rx_pin = 17; // MCU RX -> Quectel TXD
constexpr uint8_t gsm_tx_pin = 18; // MCU TX -> Quectel RXD
constexpr uint8_t gsm_pwr_key = 16; // Quectel PWRKEY
constexpr uint8_t gsm_rst_pin = 42; // Quectel RESET pin

// Network Transports
static WiFiClientSecure wifi_client;
static HardwareSerial gsm_serial(2);
static TinyGsm modem(gsm_serial);
static TinyGsmClientSecure gsm_client(modem, 0);

// FOTA Client Instance
static fota::fota_client fota_client;

SET_LOOP_TASK_STACK_SIZE(32 * 1024);

// =============================================================================
// CALLBACKS & HELPER FUNCTIONS
// =============================================================================

static void on_fota_event(const char *stage, const char *version, const char *error) {
    Serial.printf("[FOTA EVENT] Stage: %-12s | Target Ver: %-8s", stage, version ? version : "N/A");
    if (error && error[0] != '\0') {
        Serial.printf(" | Error: %s", error);
    }
    Serial.println();
}

static void on_fota_progress(const fota::types::fota_progress_info &info) {
    Serial.printf("[FOTA PROGRESS] Bytes: %lu / %lu (%u%%)\n",
                  info.bytes_written, info.total_bytes, info.percentage);
}

/**
 * @brief Ensures the Quectel cellular module is powered on using hardware timings.
 */
static bool ensure_ec200_u_powered() {
    pinMode(gsm_rst_pin, OUTPUT);
    digitalWrite(gsm_rst_pin, LOW);

    gsm_serial.begin(115200, SERIAL_8N1, gsm_rx_pin, gsm_tx_pin);
    delay(500);

    Serial.println("[EC200U] Probing AT responsiveness...");
    if (modem.testAT(1000)) {
        Serial.println("[EC200U] Module is awake and responding!");
        return true;
    }

    Serial.println("[EC200U] Unresponsive. Sending 2-second PWRKEY pulse...");
    pinMode(gsm_pwr_key, OUTPUT);
    digitalWrite(gsm_pwr_key, HIGH);
    delay(500);
    digitalWrite(gsm_pwr_key, LOW);
    delay(2000);
    digitalWrite(gsm_pwr_key, HIGH);
    delay(1000);

    Serial.println("[EC200U] Waiting for module to boot up...");
    for (int i = 0; i < 10; ++i) {
        delay(1000);
        if (modem.testAT(500)) {
            Serial.println("[EC200U] Module powered on successfully!");
            return true;
        }
        Serial.print(".");
    }

    Serial.println("\n[EC200U ERROR] Module failed to respond to AT commands after PWRKEY pulse!");
    return false;
}

static bool connect_to_gsm() {
    Serial.println("\n--------------------------------------------------");
    Serial.println("[EC200U] Initializing Cellular Modem (Hologram)...");
    Serial.println("--------------------------------------------------");

    if (!ensure_ec200_u_powered()) {
        return false;
    }

    Serial.println("[EC200U] Synchronizing AT commands & Initializing...");
    if (!modem.init()) {
        Serial.println("[EC200U ERROR] AT sync / init failed!");
        return false;
    }

    // Configure Default EPS Bearer Context for Hologram
    char apn_cmd[64];
    snprintf(apn_cmd, sizeof(apn_cmd), R"(+CGDCONT=1,"IP","%s")", apn);
    modem.sendAT(apn_cmd);
    modem.waitResponse(1000);

    // Set Automatic Radio Technology (LTE + GSM) & Enable Roaming
    modem.sendAT("+QCFG=\"nwscanmode\",0,1");
    modem.waitResponse(1000);
    modem.sendAT("+QCFG=\"roamservice\",2,1");
    modem.waitResponse(1000);

    // SSL / TLS Configuration
    Serial.println("[EC200U] Configuring SSL parameters...");
    modem.sendAT("+QSSLCFG=\"sslversion\",1,4");
    modem.waitResponse(1000);
    modem.sendAT("+QSSLCFG=\"seclevel\",1,0");
    modem.waitResponse(1000);
    modem.sendAT("+QSSLCFG=\"sni\",1,1");
    modem.waitResponse(1000);
    modem.sendAT("+QSSLCFG=\"ignorelocaltime\",1,1");
    modem.waitResponse(1000);

    Serial.println("\n[EC200U] Communication Established!");
    Serial.println("--------------------------------------------------");
    Serial.printf("[EC200U] Modem Info   : %s\n", modem.getModemInfo().c_str());
    Serial.printf("[EC200U] SIM CCID     : %s\n", modem.getSimCCID().c_str());
    Serial.printf("[EC200U] IMEI         : %s\n", modem.getIMEI().c_str());

    const int csq = modem.getSignalQuality();
    Serial.printf("[EC200U] Signal Quality (RSSI/CSQ): %d / 31\n", csq);

    Serial.println("[EC200U] Polling All Network Bands (4G LTE & 2G GSM)...");

    const unsigned long start_time = millis();
    bool registered = false;

    while (millis() - start_time < 90000L) {
        if (modem.isNetworkConnected()) {
            registered = true;
            break;
        }

        String cereg, cgreg, creg;
        modem.sendAT("+CEREG?");
        modem.waitResponse(400, cereg);
        modem.sendAT("+CGREG?");
        modem.waitResponse(400, cgreg);
        modem.sendAT("+CREG?");
        modem.waitResponse(400, creg);

        cereg.replace("\r\n", " ");
        cereg.replace("OK", "");
        cgreg.replace("\r\n", " ");
        cgreg.replace("OK", "");
        creg.replace("\r\n", " ");
        creg.replace("OK", "");

        Serial.printf("[REG POLL] 4G LTE: %s | 2G Data: %s | 2G Voice: %s\n",
                      cereg.c_str(), cgreg.c_str(), creg.c_str());

        delay(3000);
    }

    if (!registered) {
        Serial.println("\n[EC200U ERROR] Hologram Roaming Registration Timed Out!");

        String nwinfo, cops;
        modem.sendAT("+QNWINFO");
        modem.waitResponse(1000, nwinfo);
        modem.sendAT("+COPS?");
        modem.waitResponse(1000, cops);

        Serial.printf("[EC200U DIAG] Active Network Info (+QNWINFO): %s\n", nwinfo.c_str());
        Serial.printf("[EC200U DIAG] Current Operator (+COPS)      : %s\n", cops.c_str());
        return false;
    }

    Serial.println("\n[EC200U] Network Successfully Registered!");
    Serial.printf("[EC200U] Connected Operator: %s\n", modem.getOperator().c_str());

    String nwinfo;
    modem.sendAT("+QNWINFO");
    modem.waitResponse(1000, nwinfo);
    Serial.printf("[EC200U] Access Technology: %s\n", nwinfo.c_str());

    Serial.printf("[EC200U] Activating Data Context (APN: %s) ...\n", apn);
    if (!modem.gprsConnect(apn, gprs_user, gprs_pass)) {
        Serial.println("[EC200U ERROR] Hologram Data connection failed!");
        return false;
    }

    if (modem.isGprsConnected()) {
        Serial.println("[EC200U] Hologram Data Connection Established!");
        Serial.printf("[EC200U] Assigned IP  : %s\n", modem.localIP().toString().c_str());
        Serial.println("--------------------------------------------------\n");
        return true;
    }

    return false;
}

static bool connect_to_wifi() {
    Serial.println("\n--------------------------------------------------");
    Serial.println("[Wi-Fi] Initializing Wi-Fi Connection...");
    Serial.println("--------------------------------------------------");
    Serial.printf("[Wi-Fi] Connecting to SSID: %s\n", wifi_ssid);

    // 1. Fully reset Wi-Fi stack to prevent ESP_ERR_WIFI_STATE (0x3006)
    WiFi.disconnect(true, true);
    WiFiClass::mode(WIFI_OFF);
    delay(100);

    // 2. Start fresh STA mode without automatic background reconnect loops
    wifi_client.setInsecure();
    WiFiClass::mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.begin(wifi_ssid, wifi_pass);

    uint8_t timeout = 20; // 10s timeout total
    while (WiFi.status() != WL_CONNECTED && timeout > 0) {
        delay(500);
        Serial.print(".");
        timeout--;
    }

    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\n[Wi-Fi] Connected successfully!");
        Serial.printf("[Wi-Fi] IP Address: %s\n", WiFi.localIP().toString().c_str());
        Serial.printf("[Wi-Fi] Signal (RSSI): %d dBm\n", WiFi.RSSI());
        Serial.println("--------------------------------------------------\n");
        return true;
    }

    // 3. Power off Wi-Fi radio on failure so background scans do not disrupt Cellular modem
    Serial.println("\n[Wi-Fi ERROR] Connection Failed! Turning off Wi-Fi radio...");
    WiFi.disconnect(true, true);
    WiFiClass::mode(WIFI_OFF);
    return false;
}

static bool init_sd_card() {
    Serial.println("[SD] Initializing SD card...");

    SPI.begin(spi_sck_pin, spi_miso_pin, spi_mosi_pin, sd_cs_pin);

    bool mounted = false;
    int retries = 5;

    while (retries > 0) {
        if (SD.begin(sd_cs_pin)) {
            mounted = true;
            break;
        }
        Serial.print(".");
        delay(500);
        retries--;
    }

    if (!mounted) {
        Serial.println("\n[SD ERROR] SD Card Mount Failed!");
        return false;
    }

    Serial.println("\n[SD] SD card mounted successfully!");

    const uint8_t card_type = SD.cardType();
    if (card_type == CARD_NONE) {
        Serial.println("[SD ERROR] No SD card attached!");
        return false;
    }

    Serial.print("[SD] Card Type: ");
    if (card_type == CARD_MMC)
        Serial.println("MMC");
    else if (card_type == CARD_SD)
        Serial.println("SDSC");
    else if (card_type == CARD_SDHC)
        Serial.println("SDHC");
    else
        Serial.println("UNKNOWN");

    const uint64_t card_size = SD.cardSize() / (1024 * 1024);
    Serial.printf("[SD] Card Size: %llu MB\n", card_size);

    return true;
}

// =============================================================================
// ARDUINO SETUP & LOOP
// =============================================================================

void setup() {
    Serial.begin(115200);
    while (!Serial && millis() < 3000) {
    }
    delay(1000);

    Serial.println("\n==================================================");
    Serial.println("  ESP32 FOTA Engine (Dual Network: Wi-Fi / 4G)    ");
    Serial.println("==================================================");

    Serial.printf("Current Version: %s\n", FOTA_CURRENT_VERSION);

    init_sd_card();

    // Establish links
    connect_to_wifi();
    connect_to_gsm();

    // Register dual clients into FOTA Client Engine
    fota_client.set_primary_client(&wifi_client);
    fota_client.set_fallback_client(&gsm_client);

    fota_client.on_event(on_fota_event);
    fota_client.on_progress(on_fota_progress);

    fota_client.begin(
        FOTA_SERVER_URL,
        FOTA_HARDWARE_MODEL,
        FOTA_CURRENT_VERSION,
        FOTA_AUTH_TOKEN,
        FOTA_DEVICE_ID
    );

    fota_client.set_check_interval(15);
    fota_client.mark_healthy();
}

void loop() {
    static uint32_t last_wifi_reconnect_attempt = millis();
    static uint32_t last_gsm_reconnect_attempt = millis();
    const uint32_t now = millis();

    // Wi-Fi Reconnect Logic:
    // Only attempt Wi-Fi reconnect if Wi-Fi is down AND an active update is NOT in progress.
    // If GSM is working, back off Wi-Fi attempts to every 5 minutes (300,000ms) to avoid blocking main thread.
    const uint32_t wifi_retry_interval = modem.isGprsConnected() ? 300000 : 30000;

    if (WiFi.status() != WL_CONNECTED && !fota_client.is_updating()) {
        if (now - last_wifi_reconnect_attempt >= wifi_retry_interval) {
            last_wifi_reconnect_attempt = now;
            connect_to_wifi();
        }
    }

    // Smart GSM Reconnect
    const uint32_t gsm_retry_interval = (WiFi.status() == WL_CONNECTED) ? 180000 : 30000;

    if (!modem.isGprsConnected() && !fota_client.is_updating()) {
        if (now - last_gsm_reconnect_attempt >= gsm_retry_interval) {
            last_gsm_reconnect_attempt = now;
            connect_to_gsm();
        }
    }

    static uint32_t last_heartbeat = 0;
    if (millis() - last_heartbeat >= 5000) {
        last_heartbeat = millis();
        Serial.printf("[HEARTBEAT] loop() active | millis: %lu | WiFi: %d | GSM: %d\n",
                      millis(), WiFi.status() == WL_CONNECTED, modem.isGprsConnected());
    }

    // FOTA engine tick
    fota_client.tick();

    delay(10);
}
