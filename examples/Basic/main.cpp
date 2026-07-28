#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h> // Standard ESP32 Wi-Fi library
#include  <WiFiClientSecure.h>

// Use BG96 driver macro for Quectel AT command set compatibility
#define TINY_GSM_MODEM_BG96
#include <TinyGsmClient.h>

#include "FotaUserConfig.h"
#include "FotaClient.h"

// =============================================================================
// NETWORK CONFIGURATION & SWITCHING
// Set USE_WIFI_MODE to 'true' for Wi-Fi, or 'false' for 4G LTE/GSM
// =============================================================================
constexpr bool use_wifi_mode = false;

// Wi-Fi Credentials
constexpr char wifi_ssid[] = WIFI_SSID;
constexpr char wifi_pass[] = WIFI_PASS;

// Cellular APN Credentials
constexpr char apn[] = "safaricom";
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

// Network Clients
static WiFiClientSecure wifi_client;
static HardwareSerial gsm_serial(2);
static TinyGsm modem(gsm_serial);
static TinyGsmClientSecure gsm_client(modem, 0);

static fota::fota_client fota_client;

namespace {
    enum class network_mode {
        gsm,
        wifi
    };
}

static network_mode active_net_mode = use_wifi_mode ? network_mode::wifi : network_mode::gsm;

SET_LOOP_TASK_STACK_SIZE(32 * 1024);

static void on_fota_event(const char *stage, const char *version, const char *error) {
    Serial.printf("[FOTA EVENT] Stage: %-12s | Target Ver: %-8s", stage, version ? version : "N/A");
    if (error && error[0] != '\0') {
        Serial.printf(" | Error: %s", error);
    }
    Serial.println();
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
    Serial.println("[EC200U] Initializing Cellular Modem...");
    Serial.println("--------------------------------------------------");

    if (!ensure_ec200_u_powered()) {
        return false;
    }

    Serial.println("[EC200U] Synchronizing AT commands & Initializing...");
    if (!modem.init()) {
        Serial.println("[EC200U ERROR] AT sync / init failed!");
        return false;
    }

    // =========================================================================
    // QUECTEL SSL / TLS CONFIGURATION FOR HTTPS & RENDER.COM
    // =========================================================================
    Serial.println("[EC200U] Configuring SSL parameters (SNI, TLS 1.2)...");

    // Set SSL Context 1 to TLS 1.2
    modem.sendAT("+QSSLCFG=\"sslversion\",1,4");
    modem.waitResponse(1000);

    // Disable CA certificate validation (or set to 1 if you uploaded CA certs to modem)
    modem.sendAT("+QSSLCFG=\"seclevel\",1,0");
    modem.waitResponse(1000);

    // Enable SNI (Server Name Indication) on SSL Context 1 - CRITICAL FOR RENDER
    modem.sendAT("+QSSLCFG=\"sni\",1,1");
    modem.waitResponse(1000);

    // Set Ignore Local Time validation during cert check
    modem.sendAT("+QSSLCFG=\"ignorelocaltime\",1,1");
    modem.waitResponse(1000);
    // =========================================================================

    Serial.println("\n[EC200U] Communication Established!");
    Serial.println("--------------------------------------------------");
    Serial.printf("[EC200U] Modem Info   : %s\n", modem.getModemInfo().c_str());
    Serial.printf("[EC200U] SIM CCID     : %s\n", modem.getSimCCID().c_str());
    Serial.printf("[EC200U] IMEI         : %s\n", modem.getIMEI().c_str());

    Serial.println("[EC200U] Waiting for LTE Network Registration...");
    if (!modem.waitForNetwork(60000L)) {
        Serial.println("[EC200U ERROR] Network registration timed out!");
        return false;
    }

    if (modem.isNetworkConnected()) {
        Serial.println("[EC200U] LTE Network Registered!");
        Serial.printf("[EC200U] Operator     : %s\n", modem.getOperator().c_str());
        Serial.printf("[EC200U] Signal (RSSI): %d\n", modem.getSignalQuality());
    }

    Serial.printf("[EC200U] Activating Data PDP Context (APN: %s) ...\n", apn);
    if (!modem.gprsConnect(apn, gprs_user, gprs_pass)) {
        Serial.println("[EC200U ERROR] Data connection failed!");
        return false;
    }

    if (modem.isGprsConnected()) {
        Serial.println("[EC200U] Data Connection Established!");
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

    // wifi_client.setInsecure();
    WiFiClass::mode(WIFI_STA);
    WiFi.begin(wifi_ssid, wifi_pass);

    uint8_t timeout = 20;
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

    Serial.println("\n[Wi-Fi ERROR] Connection Failed!");
    return false;
}

/**
 * @brief Dynamically switches the active network client in FotaClient.
 * Can be called at runtime to switch modes on the fly.
 */
static bool set_network_mode(const network_mode mode) {
    active_net_mode = mode;
    if (active_net_mode == network_mode::wifi) {
        Serial.println("[NET] Switching active client to Wi-Fi...");
        if (WiFi.status() != WL_CONNECTED) {
            if (!connect_to_wifi()) return false;
        }
        fota_client.set_network_client(wifi_client);
        return true;
    } else {
        Serial.println("[NET] Switching active client to GSM/4G...");
        if (!modem.isGprsConnected()) {
            if (!connect_to_gsm()) return false;
        }
        fota_client.set_network_client(gsm_client);
        return true;
    }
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

void setup() {
    Serial.begin(115200);
    while (!Serial && millis() < 3000) {
    }

    Serial.println("\n==================================================");
    Serial.println("  ESP32 FOTA Engine (Dual Network: Wi-Fi / 4G)    ");
    Serial.println("==================================================");

    init_sd_card();

    // Connect to and assign the configured network mode (Wi-Fi or GSM)
    set_network_mode(active_net_mode);

    fota_client.on_event(on_fota_event);
    fota_client.begin(
        FOTA_SERVER_URL,
        FOTA_HARDWARE_MODEL,
        FOTA_CURRENT_VERSION,
        FOTA_AUTH_TOKEN,
        FOTA_DEVICE_ID
    );

    fota_client.set_check_interval(30);
    fota_client.mark_healthy();
}

void loop() {
    static uint32_t last_reconnect_attempt = 0;
    const uint32_t now = millis();

    // Health monitoring according to active network mode
    if (active_net_mode == network_mode::wifi) {
        if (WiFi.status() != WL_CONNECTED) {
            if (now - last_reconnect_attempt >= 15000 || last_reconnect_attempt == 0) {
                last_reconnect_attempt = now;
                connect_to_wifi();
            }
        } else {
            fota_client.tick();
        }
    } else {
        if (!modem.isGprsConnected()) {
            if (now - last_reconnect_attempt >= 15000 || last_reconnect_attempt == 0) {
                last_reconnect_attempt = now;
                connect_to_gsm();
            }
        } else {
            fota_client.tick();
        }
    }

    delay(10);
}
