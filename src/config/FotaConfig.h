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

// SERVER & API ENDPOINT ROUTES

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

// DEVICE IDENTITY & METADATA

#ifndef FOTA_HARDWARE_MODEL
#define FOTA_HARDWARE_MODEL ""
#endif

#ifndef FOTA_CURRENT_VERSION
#define FOTA_CURRENT_VERSION "1.0.0"
#endif

#ifndef FOTA_DEVICE_ID
#define FOTA_DEVICE_ID ""
#endif

// AUTHENTICATION & SECURITY (DevicePKI / DeviceAuth)

#ifndef FOTA_AUTH_TOKEN
/** Application-managed Bearer token (including backend-issued JWTs). */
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
/** Application TLS trust anchor. The application must configure its Client. */
#define FOTA_SERVER_CA_CERT nullptr
#endif

// FIRMWARE VERIFICATION & SECURITY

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

// NETWORKING, TIMEOUTS & BUFFERS

#ifndef FOTA_HTTP_TIMEOUT_MS
#define FOTA_HTTP_TIMEOUT_MS 5000 // 5000ms
#endif

#ifndef FOTA_DOWNLOAD_TIMEOUT_MS
#define FOTA_DOWNLOAD_TIMEOUT_MS 60000
#endif

#ifndef FOTA_MAX_FIRMWARE_SIZE
#define FOTA_MAX_FIRMWARE_SIZE (4 * 1024 * 1024) // 4 MB
#endif

#ifndef FOTA_HTTP_RX_BUFFER_SIZE
/** RX Stream buffer allocation size for HTTP download chunks. */
#define FOTA_HTTP_RX_BUFFER_SIZE 1024
#endif

#ifndef FOTA_RETRY_COUNT
#define FOTA_RETRY_COUNT 3
#endif

#ifndef FOTA_RETRY_DELAY_MS
#define FOTA_RETRY_DELAY_MS 5000
#endif

#ifndef FOTA_USER_AGENT
#define FOTA_USER_AGENT "FotaClient-ESP32/2.0.0"
#endif

// SYSTEM BEHAVIOUR & HEALTH WATCHDOG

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
#define FOTA_HEALTH_TIMEOUT_MS 60000
#endif

#ifndef FOTA_REPORT_PROGRESS
#define FOTA_REPORT_PROGRESS 1
#endif

#ifndef FOTA_CHECK_INTERVAL_SEC
#define FOTA_CHECK_INTERVAL_SEC 3600
#endif

// LOGGING

#ifndef FOTA_LOG_LEVEL
/** Log verbosity: 0: ERROR, 1: WARN, 2: INFO, 3: DEBUG, 4: VERBOSE, 5: NONE */
#define FOTA_LOG_LEVEL 2
#endif

// SD CARD TEMP STORAGE (Optional Offloading)

#ifndef FOTA_USE_SD_TEMP
#define FOTA_USE_SD_TEMP 0
#endif

#ifndef FOTA_SD_TEMP_PATH
#define FOTA_SD_TEMP_PATH "/fota_tmp.bin"
#endif

#ifndef FOTA_RESUME_SD_DOWNLOAD
#define FOTA_RESUME_SD_DOWNLOAD 1
#endif

#ifndef FOTA_MAX_URL_LENGTH
#define FOTA_MAX_URL_LENGTH 1536
#endif
#ifndef FOTA_MAX_HEADER_BYTES
#define FOTA_MAX_HEADER_BYTES 8192
#endif
#ifndef FOTA_MAX_REDIRECTS
#define FOTA_MAX_REDIRECTS 5
#endif
#ifndef FOTA_MAX_RESPONSE_SIZE
#define FOTA_MAX_RESPONSE_SIZE 4096
#endif
#ifndef FOTA_MAX_PEM_SIZE
#define FOTA_MAX_PEM_SIZE 4096
#endif
static_assert(FOTA_HTTP_RX_BUFFER_SIZE > 0, "FOTA receive buffer must not be empty");
