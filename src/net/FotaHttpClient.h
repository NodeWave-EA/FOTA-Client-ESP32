#pragma once

#include <Arduino.h>
#include <Client.h>
#include <NetworkClient.h>
#include <HTTPClient.h>
#include <memory>
#include "config/FotaConfig.h"

namespace fota::net {
    class fota_http_client {
    public:
        fota_http_client();

        ~fota_http_client() = default;

        [[nodiscard]] bool is_configured() const { return net_client_ != nullptr || arduino_client_ != nullptr; }

        // Transport Path 1: Native ESP32 Core 3.x NetworkClient (WiFiClient, NetworkClientSecure, etc.)
        void set_network_client(NetworkClient *client);

        void set_network_client(NetworkClient &client) { set_network_client(&client); }

        // Transport Path 2: Generic Standard Arduino Client (TinyGsmClient, EthernetClient, etc.)
        void set_network_client(Client *client);

        void set_network_client(Client &client) { set_network_client(&client); }

        // TLS Credentials & Authentication
        void set_ca_cert(const char *pem);

        void set_client_cert(const char *pem);

        void set_client_key(const char *pem);

        void set_auth_token(const char *token);

        bool add_auth_header(HTTPClient &http);

        // Native HTTPClient Wrapper
        bool begin(HTTPClient &http, const char *url, std::unique_ptr<NetworkClient> &fallback_client) const;

        // REST Operations
        int get(const char *url, char *resp_buf, size_t resp_buf_len, uint32_t timeout_ms = FOTA_HTTP_TIMEOUT_MS);

        int post(const char *url, const char *json_body, char *resp_buf, size_t resp_buf_len,
                 uint32_t timeout_ms = FOTA_HTTP_TIMEOUT_MS);

        // Stream Transfer Operations
        bool open_download_stream(const char *url, int &http_code, int &content_size, Stream *&stream,
                                  HTTPClient &http_out, std::unique_ptr<NetworkClient> &fallback_client);

        [[nodiscard]] bool is_download_connected(HTTPClient &http_out) const;

        void close_download_stream(HTTPClient &http_out) const;

    private:
        void configure_secure_client(class NetworkClientSecure &client) const;

        bool begin_native(HTTPClient &http, const char *url, std::unique_ptr<NetworkClient> &fallback_client) const;

        int raw_http_request(const char *method, const char *url, const char *json_body, char *resp_buf,
                             size_t resp_buf_len, uint32_t timeout_ms);

        NetworkClient *net_client_{nullptr};
        Client *arduino_client_{nullptr};

        const char *ca_cert_{nullptr};
        const char *client_cert_{nullptr};
        const char *client_key_{nullptr};
        char auth_token_[512]{0};
    };
} // namespace fota::net
