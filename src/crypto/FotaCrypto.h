#pragma once

#include <cstdint>
#include <mbedtls/sha256.h>

namespace fota::crypto {
    constexpr size_t k_sha256_digest_len = 32;
    constexpr size_t k_max_sig_len = 512;

    /**
     * @brief RAII Wrapper for mbedtls SHA256 context.
     */
    class sha256 {
    public:
        sha256();

        ~sha256();

        sha256(const sha256 &) = delete;

        sha256 &operator=(const sha256 &) = delete;

        void update(const uint8_t *data, size_t len);

        void finish(uint8_t digest[k_sha256_digest_len]);

    private:
        mbedtls_sha256_context ctx_{};
    };

    /**
     * @brief Cryptographic verification helpers.
     */
    class crypto_engine {
    public:
        [[nodiscard]] static int base64_decode(const char *in, uint8_t *out, size_t out_max, size_t *out_len);

        [[nodiscard]] static int verify_sha256_digest(const uint8_t hash32[k_sha256_digest_len],
                                                      const char *expected_hex);

        [[nodiscard]] static int verify_sha256_buffer(const uint8_t *data, size_t len, const char *expected_hex);

        [[nodiscard]] static int verify_signature(const uint8_t hash32[k_sha256_digest_len],
                                                  const char *sig_base64,
                                                  const char *pubkey_pem,
                                                  const char *algorithm);
    };
} // namespace fota::crypto
