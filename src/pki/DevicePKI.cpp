#include "DevicePKI.h"
#include "utils/FotaLogger.h"
#include <nvs.h>
#include <esp_err.h>
#include <cstring>

namespace fota::pki {
    static auto tag = "DevicePKI";

    static bool read_nvs_blob(const nvs_handle_t handle, const char *key, char *out_buf, const size_t max_len) {
        size_t required = 0;
        esp_err_t err = nvs_get_str(handle, key, nullptr, &required);
        if (err != ESP_OK || required > max_len || required == 0) {
            return false;
        }
        err = nvs_get_str(handle, key, out_buf, &required);
        return err == ESP_OK;
    }

     bool device_pki::load_from_nvs(const char *namespace_name, const char *partition_name) {
        FOTA_LOGI(tag, "Attempting to load PKI credentials from NVS namespace '%s' (Partition: %s)...",
                  namespace_name, partition_name ? partition_name : "default");

        nvs_handle_t handle;
        esp_err_t err;

        if (partition_name != nullptr) {
            err = nvs_open_from_partition(partition_name, namespace_name, NVS_READONLY, &handle);
        } else {
            err = nvs_open(namespace_name, NVS_READONLY, &handle);
        }

        if (err != ESP_OK) {
            if (err == ESP_ERR_NVS_NOT_FOUND) {
                FOTA_LOGI(tag, "NVS namespace '%s' not found. Device running unprovisioned/in-memory configuration.",
                          namespace_name);
            } else {
                FOTA_LOGW(tag, "Unable to open NVS namespace '%s' (Error: 0x%X - %s)",
                          namespace_name, err, esp_err_to_name(err));
            }
            return false;
        }

        const bool has_ca = read_nvs_blob(handle, "ca_pem", ca_pem_, sizeof(ca_pem_));
        const bool has_dev_cert = read_nvs_blob(handle, "dev_cert", device_cert_pem_, sizeof(device_cert_pem_));
        const bool has_dev_key = read_nvs_blob(handle, "dev_key", device_private_key_pem_,
                                               sizeof(device_private_key_pem_));
        const bool has_srv_pub = read_nvs_blob(handle, "srv_pubkey", server_public_key_pem_,
                                               sizeof(server_public_key_pem_));

        nvs_close(handle);

        FOTA_LOGI(tag, "NVS PKI Summary -> Root CA: %s | Dev Cert: %s | Dev Key: %s | Server PubKey: %s",
                  has_ca ? "[PRESENT]" : "[MISSING]",
                  has_dev_cert ? "[PRESENT]" : "[MISSING]",
                  has_dev_key ? "[PRESENT]" : "[MISSING]",
                  has_srv_pub ? "[PRESENT]" : "[MISSING]");

        return (has_ca || has_dev_cert || has_dev_key || has_srv_pub);
    }

    void device_pki::set_ca_cert(const char *ca_pem) {
        if (ca_pem) {
            strncpy(ca_pem_, ca_pem, sizeof(ca_pem_) - 1);
            ca_pem_[sizeof(ca_pem_) - 1] = '\0';
            FOTA_LOGD(tag, "Root CA certificate configured in-memory (%u bytes)",
                      static_cast<unsigned>(strlen(ca_pem_)));
        }
    }

    void device_pki::set_device_cert(const char *cert_pem) {
        if (cert_pem) {
            strncpy(device_cert_pem_, cert_pem, sizeof(device_cert_pem_) - 1);
            device_cert_pem_[sizeof(device_cert_pem_) - 1] = '\0';
            FOTA_LOGD(tag, "Device client certificate configured in-memory (%u bytes)",
                      static_cast<unsigned>(strlen(device_cert_pem_)));
        }
    }

    void device_pki::set_device_private_key(const char *key_pem) {
        if (key_pem) {
            strncpy(device_private_key_pem_, key_pem, sizeof(device_private_key_pem_) - 1);
            device_private_key_pem_[sizeof(device_private_key_pem_) - 1] = '\0';
            FOTA_LOGD(tag, "Device private key configured in-memory (%u bytes)",
                      static_cast<unsigned>(strlen(device_private_key_pem_)));
        }
    }

    void device_pki::set_server_public_key(const char *pub_key_pem) {
        if (pub_key_pem) {
            strncpy(server_public_key_pem_, pub_key_pem, sizeof(server_public_key_pem_) - 1);
            server_public_key_pem_[sizeof(server_public_key_pem_) - 1] = '\0';
            FOTA_LOGD(tag, "Server public verification key configured in-memory (%u bytes)",
                      static_cast<unsigned>(strlen(server_public_key_pem_)));
        }
    }

    void device_pki::clear() {
        memset(ca_pem_, 0, sizeof(ca_pem_));
        memset(device_cert_pem_, 0, sizeof(device_cert_pem_));
        memset(device_private_key_pem_, 0, sizeof(device_private_key_pem_));
        memset(server_public_key_pem_, 0, sizeof(server_public_key_pem_));
        FOTA_LOGW(tag, "All in-memory PKI certificates and private keys explicitly cleared");
    }
} // namespace fota::pki
