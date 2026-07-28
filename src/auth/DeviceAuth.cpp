#include "DeviceAuth.h"
#include "crypto/FotaCrypto.h"
#include "utils/FotaLogger.h"

#include <mbedtls/base64.h>
#include <mbedtls/pk.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>
#include <ctime>
#include <cstring>
#include <cstdio>

namespace fota::auth {
    static auto tag = "DeviceAuth";

    device_auth::device_auth(const pki::device_pki &pki) : pki_(pki) {
        device_id_[0] = '\0';
        static_token_[0] = '\0';
    }

    void device_auth::set_static_token(const char *token) {
        if (token) {
            strncpy(static_token_, token, sizeof(static_token_) - 1);
            static_token_[sizeof(static_token_) - 1] = '\0';
            FOTA_LOGD(tag, "Static authorization token configured (%u bytes)",
                      static_cast<unsigned>(strlen(static_token_)));
        } else {
            static_token_[0] = '\0';
            FOTA_LOGD(tag, "Static authorization token cleared");
        }
    }

    void device_auth::set_device_id(const char *device_id) {
        if (device_id) {
            strncpy(device_id_, device_id, sizeof(device_id_) - 1);
            device_id_[sizeof(device_id_) - 1] = '\0';
            FOTA_LOGD(tag, "Device identity set to '%s'", device_id_);
        } else {
            device_id_[0] = '\0';
        }
    }

    static bool url_safe_base64_encode(const uint8_t *in, const size_t in_len, char *out, const size_t out_max) {
        if (!in || !out || out_max == 0) return false;

        size_t olen = 0;
        if (mbedtls_base64_encode(reinterpret_cast<unsigned char *>(out), out_max, &olen, in, in_len) != 0) {
            return false;
        }

        // Convert standard Base64 to URL-safe Base64
        for (size_t i = 0; i < olen; ++i) {
            if (out[i] == '+') out[i] = '-';
            else if (out[i] == '/') out[i] = '_';
        }

        // Strip trailing '=' padding
        while (olen > 0 && out[olen - 1] == '=') {
            out[--olen] = '\0';
        }

        return true;
    }

    bool device_auth::generate_signed_jwt(const uint32_t ttl_seconds, char *out_jwt_buf, const size_t max_len) const {
        if (!out_jwt_buf || max_len == 0) {
            FOTA_LOGE(tag, "Invalid output buffer supplied for JWT generation!");
            return false;
        }

        if (!pki_.has_device_identity()) {
            FOTA_LOGE(tag, "Cannot generate JWT: Device certificate or private key missing from PKI store!");
            return false;
        }

        FOTA_LOGD(tag, "Initiating device-signed JWT generation (TTL: %u seconds)...",
                  static_cast<unsigned>(ttl_seconds));

        // 1. JWT Header Construction
        constexpr auto header_json = R"({"alg":"ES256","typ":"JWT"})";
        char header_b64[128];
        if (!url_safe_base64_encode(reinterpret_cast<const uint8_t *>(header_json), strlen(header_json), header_b64,
                                    sizeof(header_b64))) {
            FOTA_LOGE(tag, "JWT header Base64 encoding failed");
            return false;
        }

        // 2. JWT Payload Claims Construction
        const auto now = static_cast<uint32_t>(time(nullptr));
        char payload_json[256];
        const int payload_len = snprintf(payload_json, sizeof(payload_json),
                                         R"({"iss":"%s","iat":%u,"exp":%u})",
                                         device_id_[0] != '\0' ? device_id_ : "unknown-device",
                                         static_cast<unsigned>(now),
                                         static_cast<unsigned>(now + ttl_seconds));

        if (payload_len < 0 || static_cast<size_t>(payload_len) >= sizeof(payload_json)) {
            FOTA_LOGE(tag, "JWT payload buffer overflow during formatting");
            return false;
        }

        FOTA_LOGV(tag, "JWT Claims Payload: %s", payload_json);

        char payload_b64[256];
        if (!url_safe_base64_encode(reinterpret_cast<const uint8_t *>(payload_json), strlen(payload_json),
                                    payload_b64, sizeof(payload_b64))) {
            FOTA_LOGE(tag, "JWT payload Base64 encoding failed");
            return false;
        }

        // 3. Prepare Unsigned Signing Input
        char unsigned_jwt[384];
        const int unsigned_len = snprintf(unsigned_jwt, sizeof(unsigned_jwt), "%s.%s", header_b64, payload_b64);
        if (unsigned_len < 0 || static_cast<size_t>(unsigned_len) >= sizeof(unsigned_jwt)) {
            FOTA_LOGE(tag, "Unsigned JWT buffer overflow");
            return false;
        }

        // 4. Compute Hash of Signing Input
        uint8_t hash[crypto::k_sha256_digest_len];
        crypto::sha256 sha;
        sha.update(reinterpret_cast<const uint8_t *>(unsigned_jwt), strlen(unsigned_jwt));
        sha.finish(hash);

        // 5. Sign Hash using Private Key via Mbed TLS 3.x
        mbedtls_pk_context pk;
        mbedtls_pk_init(&pk);

        const char *key_pem = pki_.get_device_private_key();

        // Parse key using Mbed TLS 3.x signature (7 arguments)
        int ret = mbedtls_pk_parse_key(&pk, reinterpret_cast<const unsigned char *>(key_pem), strlen(key_pem) + 1,
                                       nullptr, 0, nullptr, nullptr);
        if (ret != 0) {
            FOTA_LOGE(tag, "Failed to parse device private key for JWT signing: -0x%04X", -ret);
            mbedtls_pk_free(&pk);
            mbedtls_platform_zeroize(hash, sizeof(hash));
            return false;
        }

        uint8_t sig[256];
        size_t sig_len = 0;

        // Sign hash using Mbed TLS 3.x signature (9 arguments)
        ret = mbedtls_pk_sign(&pk, MBEDTLS_MD_SHA256, hash, crypto::k_sha256_digest_len, sig, sizeof(sig), &sig_len,
                              nullptr, nullptr);
        mbedtls_pk_free(&pk);
        mbedtls_platform_zeroize(hash, sizeof(hash));

        if (ret != 0) {
            FOTA_LOGE(tag, "JWT signature generation failed: -0x%04X", -ret);
            mbedtls_platform_zeroize(sig, sizeof(sig));
            return false;
        }

        // 6. Base64 Encode Signature
        char sig_b64[256];
        if (!url_safe_base64_encode(sig, sig_len, sig_b64, sizeof(sig_b64))) {
            FOTA_LOGE(tag, "JWT signature Base64 encoding failed");
            mbedtls_platform_zeroize(sig, sizeof(sig));
            return false;
        }
        mbedtls_platform_zeroize(sig, sizeof(sig));

        // 7. Assemble Final Compact JWT
        const int final_len = snprintf(out_jwt_buf, max_len, "%s.%s", unsigned_jwt, sig_b64);
        if (final_len < 0 || static_cast<size_t>(final_len) >= max_len) {
            FOTA_LOGE(tag, "JWT output buffer too small (Required > %d, Allocated: %u)", final_len,
                      static_cast<unsigned>(max_len));
            return false;
        }

        FOTA_LOGI(tag, "Successfully generated device-signed JWT authentication token");
        return true;
    }

    bool device_auth::get_auth_header(char *out_buf, const size_t max_len) {
        if (!out_buf || max_len == 0) {
            FOTA_LOGE(tag, "Invalid output buffer passed to get_auth_header");
            return false;
        }

        if (static_token_[0] != '\0') {
            FOTA_LOGD(tag, "Applying static Bearer token for HTTP authorization header");
            const int ret = snprintf(out_buf, max_len, "Bearer %s", static_token_);
            return (ret > 0 && static_cast<size_t>(ret) < max_len);
        }

        FOTA_LOGD(tag, "Static token absent. Attempting JWT authorization generation...");
        char jwt[512];
        if (generate_signed_jwt(3600, jwt, sizeof(jwt))) {
            const int ret = snprintf(out_buf, max_len, "Bearer %s", jwt);
            mbedtls_platform_zeroize(jwt, sizeof(jwt));
            return (ret > 0 && static_cast<size_t>(ret) < max_len);
        }

        FOTA_LOGE(tag, "Failed to resolve HTTP authorization header (No static token or valid JWT identity)");
        return false;
    }
} // namespace fota::auth
