#pragma once

#include <Arduino.h>
#include <cstdint>

#include "config/FotaConfig.h"

namespace fota::pki {
    /**
     * @brief Manages Device Keys, Certificates, and Trust Anchor storage.
     */
    class device_pki {
    public:
        device_pki() = default;

        ~device_pki() { clear(); }

        // Load credentials from NVS (supports default 'nvs' or custom partition)
        bool load_from_nvs(const char *namespace_name = FOTA_NVS_SEC_NAMESPACE,
                           const char *partition_name = nullptr);

        // Explicit setters
        void set_ca_cert(const char *ca_pem);

        void set_device_cert(const char *cert_pem);

        void set_device_private_key(const char *key_pem);

        void set_server_public_key(const char *pub_key_pem);

        // Getters
        [[nodiscard]] const char *get_ca_cert() const { return ca_pem_.c_str(); }
        [[nodiscard]] const char *get_device_cert() const { return device_cert_pem_.c_str(); }
        [[nodiscard]] const char *get_device_private_key() const { return device_private_key_pem_.c_str(); }
        [[nodiscard]] const char *get_server_public_key() const { return server_public_key_pem_.c_str(); }

        [[nodiscard]] bool has_device_identity() const {
            return device_cert_pem_.length() > 0 && device_private_key_pem_.length() > 0;
        }

        [[nodiscard]] bool has_server_public_key() const { return server_public_key_pem_.length() > 0; }

        void clear();

    private:
        String ca_pem_;
        String device_cert_pem_;
        String device_private_key_pem_;
        String server_public_key_pem_;
    };
} // namespace fota::pki
