#include "FotaCrypto.h"
#include "utils/FotaUtils.h"
#include "utils/FotaLogger.h"

#include <cstring>
#include <mbedtls/base64.h>
#include <mbedtls/version.h>
#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <mbedtls/platform_util.h>

namespace fota::crypto {
    static auto tag = "FotaCrypto";

    sha256::sha256() {
        mbedtls_sha256_init(&ctx_);
        #if MBEDTLS_VERSION_MAJOR >= 3
        mbedtls_sha256_starts(&ctx_, 0);
#else
        mbedtls_sha256_starts_ret(&ctx_, 0);
#endif
    }

    sha256::~sha256() {
        mbedtls_sha256_free(&ctx_);
    }

    void sha256::update(const uint8_t *data, const size_t len) {
        if (data && len > 0) {
            #if MBEDTLS_VERSION_MAJOR >= 3
        mbedtls_sha256_update(&ctx_, data, len);
#else
        mbedtls_sha256_update_ret(&ctx_, data, len);
#endif
        }
    }

    void sha256::finish(uint8_t digest[k_sha256_digest_len]) {
        if (digest) {
            #if MBEDTLS_VERSION_MAJOR >= 3
        mbedtls_sha256_finish(&ctx_, digest);
#else
        mbedtls_sha256_finish_ret(&ctx_, digest);
#endif
        }
    }

    int crypto_engine::base64_decode(const char *in, uint8_t *out, const size_t out_max, size_t *out_len) {
        if (!in || !out || !out_len) {
            FOTA_LOGE(tag, "Null parameter passed to base64_decode");
            return -1;
        }

        const int ret = mbedtls_base64_decode(out, out_max, out_len, reinterpret_cast<const unsigned char *>(in),
                                              strlen(in));
        if (ret != 0) {
            FOTA_LOGE(tag, "Base64 decode failed with mbedtls code: -0x%04X", -ret);
            return ret;
        }
        FOTA_LOGV(tag, "Decoded %u Base64 input bytes into %u binary bytes",
                  static_cast<unsigned>(strlen(in)), static_cast<unsigned>(*out_len));
        return 0;
    }

    int crypto_engine::verify_sha256_digest(const uint8_t hash32[k_sha256_digest_len], const char *expected_hex) {
        if (!hash32 || !expected_hex) {
            FOTA_LOGE(tag, "Null argument passed to verify_sha256_digest");
            return -1;
        }

        uint8_t expected[k_sha256_digest_len];
        if (utils::hex_to_bin(expected_hex, expected, k_sha256_digest_len) != 0) {
            FOTA_LOGE(tag, "Invalid SHA256 target hex format: '%s'", expected_hex);
            return -1;
        }

        const bool match = utils::constant_time_compare(hash32, expected, k_sha256_digest_len);
        mbedtls_platform_zeroize(expected, sizeof(expected));

        if (!match) {
            char computed_hex[65];
            utils::bytes_to_hex(hash32, k_sha256_digest_len, computed_hex);
            FOTA_LOGE(tag, "SHA256 integrity check failed! Expected: %s | Computed: %s", expected_hex, computed_hex);
            return -1;
        }

        FOTA_LOGI(tag, "SHA256 firmware digest verification successful");
        return 0;
    }

    int crypto_engine::verify_sha256_buffer(const uint8_t *data, const size_t len, const char *expected_hex) {
        if (!data || len == 0 || !expected_hex) {
            FOTA_LOGE(tag, "Invalid arguments supplied to verify_sha256_buffer");
            return -1;
        }

        uint8_t digest[k_sha256_digest_len];
        sha256 sha;
        sha.update(data, len);
        sha.finish(digest);

        const int result = verify_sha256_digest(digest, expected_hex);
        mbedtls_platform_zeroize(digest, sizeof(digest));
        return result;
    }

    int crypto_engine::verify_signature(const uint8_t hash32[k_sha256_digest_len],
                                        const char *sig_base64,
                                        const char *pubkey_pem,
                                        const char *algorithm) {
        if (!hash32 || !sig_base64 || !pubkey_pem || !algorithm) {
            FOTA_LOGE(tag, "Null argument passed to verify_signature");
            return -1;
        }

        FOTA_LOGD(tag, "Initiating digital signature verification using algorithm: %s", algorithm);

        uint8_t sig[k_max_sig_len];
        size_t sig_len = 0;
        if (base64_decode(sig_base64, sig, sizeof(sig), &sig_len) != 0) {
            FOTA_LOGE(tag, "Failed to decode base64 signature payload");
            return -1;
        }

        // RAII PK Context
        mbedtls_pk_context pk;
        mbedtls_pk_init(&pk);

        int ret = mbedtls_pk_parse_public_key(&pk, reinterpret_cast<const unsigned char *>(pubkey_pem),
                                              strlen(pubkey_pem) + 1);
        if (ret != 0) {
            FOTA_LOGE(tag, "Public key parse failed: -0x%04X", -ret);
            mbedtls_pk_free(&pk);
            mbedtls_platform_zeroize(sig, sizeof(sig));
            return ret;
        }

        const bool ecdsa = strcmp(algorithm, "ECDSA_P256") == 0;
        const bool rsa = strcmp(algorithm, "RSA_SHA256") == 0;
        bool matching_key = (rsa && mbedtls_pk_can_do(&pk, MBEDTLS_PK_RSA)) ||
                            (ecdsa && mbedtls_pk_can_do(&pk, MBEDTLS_PK_ECDSA));
        if (matching_key && ecdsa) {
#if MBEDTLS_VERSION_MAJOR >= 3
            matching_key = mbedtls_pk_ec(pk)->MBEDTLS_PRIVATE(grp).id == MBEDTLS_ECP_DP_SECP256R1;
#else
            matching_key = mbedtls_pk_ec(pk)->grp.id == MBEDTLS_ECP_DP_SECP256R1;
#endif
        }
        if (!matching_key) {
            mbedtls_pk_free(&pk);
            mbedtls_platform_zeroize(sig, sizeof(sig));
            return -1;
        }

        // Double Hash calculation for platform compatibility
        uint8_t verify_hash[k_sha256_digest_len];
        sha256 sha;
        sha.update(hash32, k_sha256_digest_len);
        sha.finish(verify_hash);

        int result = -1;

        if (strcmp(algorithm, "ECDSA_P256") == 0 || strcmp(algorithm, "RSA_SHA256") == 0) {
            ret = mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, verify_hash, k_sha256_digest_len, sig, sig_len);
            if (ret == 0) {
                FOTA_LOGI(tag, "%s signature verified successfully", algorithm);
                result = 0;
            } else {
                FOTA_LOGE(tag, "%s signature verification failed: -0x%04X", algorithm, -ret);
            }
        } else {
            FOTA_LOGE(tag, "Unsupported signature algorithm: %s", algorithm);
        }

        mbedtls_pk_free(&pk);
        mbedtls_platform_zeroize(sig, sizeof(sig));
        mbedtls_platform_zeroize(verify_hash, sizeof(verify_hash));
        return result;
    }
} // namespace fota::crypto
