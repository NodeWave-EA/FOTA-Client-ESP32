#pragma once

// ─────────────────────────────
// WiFi Configuration (DEV ONLY)
// ─────────────────────────────
#ifndef WIFI_SSID
#define WIFI_SSID "Nduta"
#endif

#ifndef WIFI_PASS
#define WIFI_PASS "ZMTEJUCL"
#endif

// ─────────────────────────────
// FOTA Backend
// ─────────────────────────────
#ifndef FOTA_SERVER_URL
#define FOTA_SERVER_URL "https://secure-iot-fota-platform.onrender.com"
#endif


// Device Configurations
#ifndef FOTA_CURRENT_VERSION
#define FOTA_CURRENT_VERSION "3.0.0"
#endif

#ifndef FOTA_DEVICE_ID
#define FOTA_DEVICE_ID "DEVICE_001"
#endif

#ifndef DEVICE_AUTH_DEVICE_ID
#define DEVICE_AUTH_DEVICE_ID "DEVICE_001"
#endif

#ifndef FOTA_HARDWARE_MODEL
#define FOTA_HARDWARE_MODEL "ESP32_DEVKIT_001"
#endif

#ifndef FOTA_AUTH_TOKEN
#define FOTA_AUTH_TOKEN       "fota_d_e114a00a0da636b7723518394c548bc5809cd25488e9442ef586e783a40fee86"
#endif

#ifndef FOTA_USER_ID
#define DEVICE_AUTH_DEVICE_SECRET  "6a0861875922e838417c4a0583dacc352705a26ed50126acc8988d7b5839904b"
#endif

// ─────────────────────────────
// Security Settings
// ─────────────────────────────
#ifndef FOTA_VERIFY_SIGNATURE
#define FOTA_VERIFY_SIGNATURE 1
#endif

#ifndef FOTA_AUTO_FETCH_PUBLIC_KEY
#define FOTA_AUTO_FETCH_PUBLIC_KEY 1
#endif

// ─────────────────────────────
// Periodic Check Interval
// ─────────────────────────────
#ifndef FOTA_CHECK_INTERVAL_SEC
#define FOTA_CHECK_INTERVAL_SEC 30  // Check for updates every 30 seconds
#endif

// Enable SD Card Temporary Offloading
#ifndef FOTA_USE_SD_TEMP
#define FOTA_USE_SD_TEMP          1
#endif

#ifndef FOTA_SD_TEMP_PATH
#define FOTA_SD_TEMP_PATH        "/fota_tmp.bin"
#endif

#ifndef FOTA_REBOOT_ON_SUCCESS
#define FOTA_REBOOT_ON_SUCCESS    1
#endif
