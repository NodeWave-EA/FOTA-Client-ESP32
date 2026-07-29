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

        void set_network_client(NetworkClient *client);

        void set_network_client(NetworkClient &client) { set_network_client(&client); }

        void set_network_client(Client *client);

        void set_network_client(Client &client) { set_network_client(&client); }

        void set_ca_cert(const char *pem);

        void set_client_cert(const char *pem);

        void set_client_key(const char *pem);

        void set_auth_token(const char *token);

        bool add_auth_header(HTTPClient &http);

        bool begin(HTTPClient &http, const char *url, std::unique_ptr<NetworkClient> &fallback_client) const;

        int get(const char *url, char *resp_buf, size_t resp_buf_len, uint32_t timeout_ms = FOTA_HTTP_TIMEOUT_MS);

        int post(const char *url, const char *json_body, char *resp_buf, size_t resp_buf_len,
                 uint32_t timeout_ms = FOTA_HTTP_TIMEOUT_MS);

        // Supports HTTP Range requests with cross-domain redirect header preservation
        bool open_download_stream(const char *url, int &http_code, int &content_size, Stream *&stream,
                                  HTTPClient &http_out, std::unique_ptr<NetworkClient> &fallback_client,
                                  size_t resume_offset = 0);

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
