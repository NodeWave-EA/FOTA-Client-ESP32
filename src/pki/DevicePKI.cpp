#include "DevicePKI.h"
#include <nvs.h>
#include <memory>
#include <new>
#include <mbedtls/platform_util.h>

namespace fota::pki {
    static bool read_value(nvs_handle_t handle, const char *key, String &value) {
        size_t size = 0;
        if (nvs_get_str(handle, key, nullptr, &size) != ESP_OK || size == 0 || size > FOTA_MAX_PEM_SIZE) return false;
        std::unique_ptr<char[]> buffer(new (std::nothrow) char[size]);
        if (!buffer || nvs_get_str(handle, key, buffer.get(), &size) != ESP_OK) return false;
        value = buffer.get();
        mbedtls_platform_zeroize(buffer.get(), size);
        return value.length() + 1 == size;
    }
    bool device_pki::load_from_nvs(const char *name, const char *partition) {
        nvs_handle_t handle;
        const auto err = partition ? nvs_open_from_partition(partition, name, NVS_READONLY, &handle)
                                   : nvs_open(name, NVS_READONLY, &handle);
        if (err != ESP_OK) return false;
        const bool ca = read_value(handle, "ca_pem", ca_pem_);
        const bool cert = read_value(handle, "dev_cert", device_cert_pem_);
        const bool key = read_value(handle, "dev_key", device_private_key_pem_);
        const bool pub = read_value(handle, "srv_pubkey", server_public_key_pem_);
        nvs_close(handle);
        return ca || cert || key || pub;
    }
    void device_pki::set_ca_cert(const char *pem) { ca_pem_ = pem ? pem : ""; }
    void device_pki::set_device_cert(const char *pem) { device_cert_pem_ = pem ? pem : ""; }
    void device_pki::set_device_private_key(const char *pem) { device_private_key_pem_ = pem ? pem : ""; }
    void device_pki::set_server_public_key(const char *pem) { server_public_key_pem_ = pem ? pem : ""; }
    void device_pki::clear() {
        if (device_private_key_pem_.length()) mbedtls_platform_zeroize(&device_private_key_pem_[0], device_private_key_pem_.length());
        ca_pem_ = "";
        device_cert_pem_ = "";
        device_private_key_pem_ = "";
        server_public_key_pem_ = "";
    }
}
