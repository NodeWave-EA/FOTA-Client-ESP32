#pragma once

#include "pki/DevicePKI.h"
#include <cstddef>
#include <cstdint>

namespace fota::auth {
    /**
     * @brief Handles device identity, authorization header resolution, and JWT generation.
     */
    class device_auth {
    public:
        explicit device_auth(const pki::device_pki &pki);

        void set_static_token(const char *token);

        const char *get_static_token() const { return static_token_.c_str(); }

        void set_device_id(const char *device_id);

        [[nodiscard]] const char *get_device_id() const { return device_id_; }

        /**
         * @brief Resolves an HTTP Authorization header value.
         * Prefers standard static tokens if present, or falls back to generating a device-signed JWT.
         */
        [[nodiscard]] bool get_auth_header(char *out_buf, size_t max_len);

        /**
         * @brief Generates an RFC 7519 JSON Web Token signed via ECDSA P-256 private keys stored in PKI.
         */
        [[nodiscard]] bool generate_signed_jwt(uint32_t ttl_seconds, char *out_jwt_buf, size_t max_len) const;

    private:
        const pki::device_pki &pki_;
        char device_id_[64]{0};
        String static_token_;
    };
} // namespace fota::auth
