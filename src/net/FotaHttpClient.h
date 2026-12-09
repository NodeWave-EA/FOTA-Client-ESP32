#pragma once

#include <Arduino.h>
#include <Client.h>
#include <memory>
#include "config/FotaConfig.h"

namespace fota::net {
    // Borrows the application's TLS-capable Client. Never creates or configures a transport.
    // One request at a time; the client must outlive this object.
    class fota_http_client {
    public:
        fota_http_client();
        ~fota_http_client();
        fota_http_client(const fota_http_client &) = delete;
        fota_http_client &operator=(const fota_http_client &) = delete;

        bool is_configured() const { return client_ != nullptr; }
        void set_network_client(Client *client);
        void set_network_client(Client &client) { set_network_client(&client); }

        // The token is borrowed and must remain valid until replaced or cleared.
        void set_auth_token(const char *token) { auth_token_ = token; }
        void set_auth_origin(const char *url) { auth_origin_ = url; }

        int get(const char *url, char *buffer, size_t capacity, uint32_t timeout_ms = FOTA_HTTP_TIMEOUT_MS);
        int post(const char *url, const char *body, char *buffer, size_t capacity,
                 uint32_t timeout_ms = FOTA_HTTP_TIMEOUT_MS);

        // Firmware responses require Content-Length and identity encoding. Range responses
        // must describe exactly the requested suffix. Stream remains valid until close.
        bool open_download_stream(const char *url, int &code, int &content_size, Stream *&stream,
                                  size_t resume_offset = 0, size_t expected_total_size = 0);
        bool is_download_connected() const;
        void close_download_stream();

    private:
        struct session;
        int request(const char *method, const char *url, const char *body,
                    char *buffer, size_t capacity, uint32_t timeout_ms);
        int open(const char *method, const char *url, const char *body,
                 uint32_t timeout_ms, size_t resume_offset, bool redirects);

        Client *client_{nullptr};
        const char *auth_token_{nullptr};
        const char *auth_origin_{nullptr};
        std::unique_ptr<session> session_;
    };
}
