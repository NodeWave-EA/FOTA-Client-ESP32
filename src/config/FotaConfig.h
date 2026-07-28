#pragma once

/*
 * FotaConfig.h — Compile-time configuration for the FOTA ESP32 Client
 *
 * HOW TO OVERRIDE
 * ---------------
 * Create a file named 'FotaUserConfig.h' in your project header path or pass
 * compiler flags (e.g., -DFOTA_SERVER_URL=\"https://...\").
 */

// Auto-include user overrides if available in compiler search path
#if defined(__has_include)
#if __has_include("FotaUserConfig.h")
#include "FotaUserConfig.h"
#endif
#endif

// ════════════════════════════════════════════════════════════════════════════
// 1. SERVER & API ENDPOINT ROUTES
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_SERVER_URL
/** Base URL of the FOTA backend — no trailing slash. */
#define FOTA_SERVER_URL "https://secure-iot-fota-platform.onrender.com"
#endif

#ifndef FOTA_API_PREFIX
/** API path prefix — must match backend routes. */
#define FOTA_API_PREFIX "/api/v1"
#endif

// --- Firmware & OTA API Routes ---
#ifndef FOTA_ENDPOINT_HEALTH
#define FOTA_ENDPOINT_HEALTH "/health"
#endif

#ifndef FOTA_ENDPOINT_CHECK
/** OTA firmware update check endpoint (GET /api/v1/ota/check) */
#define FOTA_ENDPOINT_CHECK FOTA_API_PREFIX "/ota/check"
#endif

#ifndef FOTA_ENDPOINT_PUBLIC_KEY
/** Firmware signing public key endpoint (GET /api/v1/firmware/public-key) */
#define FOTA_ENDPOINT_PUBLIC_KEY FOTA_API_PREFIX "/firmware/public-key"
#endif

#ifndef FOTA_ENDPOINT_PROGRESS
/** Device OTA update progress reporting endpoint (POST /api/v1/ota/device/progress) */
#define FOTA_ENDPOINT_PROGRESS FOTA_API_PREFIX "/ota/device/progress"
#endif

#ifndef FOTA_ENDPOINT_AUTHENTICATE
/** Device authentication / token exchange endpoint (POST /api/v1/devices/authenticate) */
#define FOTA_ENDPOINT_AUTHENTICATE FOTA_API_PREFIX "/devices/authenticate"
#endif

#ifndef FOTA_ENDPOINT_CA_CERT
/** Platform PKI Root CA cert endpoint (GET /api/v1/pki/ca) */
#define FOTA_ENDPOINT_CA_CERT FOTA_API_PREFIX "/pki/ca"
#endif

// --- Filesystem OTA (FSOTA) Routes ---
#ifndef FSOTA_ENDPOINT_CHECK
/** Filesystem update check endpoint (GET /api/v1/filesystem/check) */
#define FSOTA_ENDPOINT_CHECK FOTA_API_PREFIX "/filesystem/check"
#endif

// ════════════════════════════════════════════════════════════════════════════
// 2. DEVICE IDENTITY & METADATA
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_HARDWARE_MODEL
#define FOTA_HARDWARE_MODEL ""
#endif

#ifndef FOTA_CURRENT_VERSION
#define FOTA_CURRENT_VERSION "1.0.0"
#endif

#ifndef FOTA_DEVICE_ID
#define FOTA_DEVICE_ID ""
#endif

// ════════════════════════════════════════════════════════════════════════════
// 3. AUTHENTICATION & SECURITY (DevicePKI / DeviceAuth)
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_AUTH_TOKEN
/** Static Bearer API Token or JWT. Leave empty if using dynamic DeviceAuth JWTs. */
#define FOTA_AUTH_TOKEN ""
#endif

#ifndef FOTA_NVS_SEC_NAMESPACE
/** NVS partition namespace where DevicePKI loads certificates and private keys. */
#define FOTA_NVS_SEC_NAMESPACE "fota_sec"
#endif

#ifndef FOTA_JWT_TTL_SECONDS
#define FOTA_JWT_TTL_SECONDS 3600
#endif

#ifndef FOTA_SERVER_CA_CERT
/** PEM Root CA Certificate string for server verification (nullptr = skip TLS verify). */
#define FOTA_SERVER_CA_CERT nullptr
#endif

// ════════════════════════════════════════════════════════════════════════════
// 4. FIRMWARE VERIFICATION & SECURITY
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_VERIFY_SHA256
#define FOTA_VERIFY_SHA256 1
#endif

#ifndef FOTA_VERIFY_SIGNATURE
#define FOTA_VERIFY_SIGNATURE 1
#endif

#ifndef FOTA_ALLOW_SAME_VERSION_UPDATE
#define FOTA_ALLOW_SAME_VERSION_UPDATE 0
#endif

#ifndef FOTA_SIGNING_PUBLIC_KEY
#define FOTA_SIGNING_PUBLIC_KEY ""
#endif

#ifndef FOTA_AUTO_FETCH_PUBLIC_KEY
#define FOTA_AUTO_FETCH_PUBLIC_KEY 1
#endif

// ════════════════════════════════════════════════════════════════════════════
// 5. NETWORKING, TIMEOUTS & BUFFERS
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_HTTP_TIMEOUT_MS
#define FOTA_HTTP_TIMEOUT_MS 30000
#endif

#ifndef FOTA_CONNECT_TIMEOUT_MS
#define FOTA_CONNECT_TIMEOUT_MS 10000
#endif

#ifndef FOTA_DOWNLOAD_TIMEOUT_MS
#define FOTA_DOWNLOAD_TIMEOUT_MS 60000
#endif

#ifndef FOTA_MAX_FIRMWARE_SIZE
#define FOTA_MAX_FIRMWARE_SIZE (4 * 1024 * 1024) // 4 MB
#endif

#ifndef FOTA_HTTP_RX_BUFFER_SIZE
/** RX Stream buffer allocation size for HTTP download chunks. */
#define FOTA_HTTP_RX_BUFFER_SIZE 4096
#endif

#ifndef FOTA_RETRY_COUNT
#define FOTA_RETRY_COUNT 3
#endif

#ifndef FOTA_RETRY_DELAY_MS
#define FOTA_RETRY_DELAY_MS 5000
#endif

#ifndef FOTA_WIFI_RECONNECT_TIMEOUT_MS
#define FOTA_WIFI_RECONNECT_TIMEOUT_MS 30000
#endif

#ifndef FOTA_USER_AGENT
#define FOTA_USER_AGENT "FotaClient-ESP32/2.1.0 (arduino-esp32)"
#endif

// ════════════════════════════════════════════════════════════════════════════
// 6. SYSTEM BEHAVIOUR & HEALTH WATCHDOG
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_REBOOT_ON_SUCCESS
#define FOTA_REBOOT_ON_SUCCESS 1
#endif

#ifndef FOTA_ROLLBACK_ENABLED
#define FOTA_ROLLBACK_ENABLED 1
#endif

#ifndef FOTA_WATCHDOG_FEED
#define FOTA_WATCHDOG_FEED 1
#endif

#ifndef FOTA_HEALTH_TIMEOUT_MS
#define FOTA_HEALTH_TIMEOUT_MS 0
#endif

#ifndef FOTA_REPORT_PROGRESS
#define FOTA_REPORT_PROGRESS 1
#endif

#ifndef FOTA_CHECK_INTERVAL_SEC
#define FOTA_CHECK_INTERVAL_SEC 3600
#endif

// ════════════════════════════════════════════════════════════════════════════
// 7. LOGGING
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_LOG_LEVEL
/** Log verbosity: 0: NONE, 1: ERROR, 2: WARN, 3: INFO, 4: DEBUG, 5: VERBOSE */
#define FOTA_LOG_LEVEL 3
#endif

// ════════════════════════════════════════════════════════════════════════════
// 8. SD CARD TEMP STORAGE (Optional Offloading)
// ════════════════════════════════════════════════════════════════════════════

#ifndef FOTA_USE_SD_TEMP
#define FOTA_USE_SD_TEMP 0
#endif

#ifndef FOTA_SD_TEMP_PATH
#define FOTA_SD_TEMP_PATH "/fota_tmp.bin"
#endif

#ifndef FOTA_RESUME_SD_DOWNLOAD
#define FOTA_RESUME_SD_DOWNLOAD 1
#endif

// ════════════════════════════════════════════════════════════════════════════
// 9. FILESYSTEM OTA CONFIGURATION (FSOTA)
// ════════════════════════════════════════════════════════════════════════════

#ifndef FSOTA_SERVER_URL
#define FSOTA_SERVER_URL FOTA_SERVER_URL
#endif

#ifndef FSOTA_CURRENT_FS_VERSION
#define FSOTA_CURRENT_FS_VERSION "0.0.0"
#endif

#ifndef FSOTA_FS_TYPE
#define FSOTA_FS_TYPE "LITTLEFS"
#endif

#ifndef FSOTA_PARTITION_LABEL
#define FSOTA_PARTITION_LABEL "spiffs"
#endif

#ifndef FSOTA_VERIFY_SHA256
#define FSOTA_VERIFY_SHA256 1
#endif

#ifndef FSOTA_DOWNLOAD_TIMEOUT_MS
#define FSOTA_DOWNLOAD_TIMEOUT_MS FOTA_DOWNLOAD_TIMEOUT_MS
#endif

#ifndef FSOTA_REBOOT_ON_SUCCESS
#define FSOTA_REBOOT_ON_SUCCESS 0
#endif

#ifndef FSOTA_USER_AGENT
#define FSOTA_USER_AGENT "FsotaClient-ESP32/2.1.0 (arduino-esp32)"
#endif
