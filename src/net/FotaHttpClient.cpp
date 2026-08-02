#include "FotaHttpClient.h"
#include "config/FotaConfig.h"
#include "utils/FotaLogger.h"
#include <NetworkClientSecure.h>

namespace fota::net {
    static auto tag = "FotaHttpClient";

    namespace {
        struct parsed_url {
            String host;
            uint16_t port = 80;
            String path = "/";
            bool is_https = false;
        };
    }

    static parsed_url parse_url(const char *url) {
        parsed_url res;
        String u(url);
        if (u.startsWith("https://")) {
            res.is_https = true;
            res.port = 443;
            u = u.substring(8);
        } else if (u.startsWith("http://")) {
            res.is_https = false;
            res.port = 80;
            u = u.substring(7);
        }
        const int slash_idx = u.indexOf('/');
        const String host_port = (slash_idx >= 0) ? u.substring(0, slash_idx) : u;
        res.path = (slash_idx >= 0) ? u.substring(slash_idx) : "/";

        if (const int colon_idx = host_port.indexOf(':'); colon_idx >= 0) {
            res.host = host_port.substring(0, colon_idx);
            res.port = static_cast<uint16_t>(host_port.substring(colon_idx + 1).toInt());
        } else {
            res.host = host_port;
        }
        return res;
    }

    fota_http_client::fota_http_client() {
        auth_token_[0] = '\0';
    }

    void fota_http_client::set_network_client(NetworkClient *client) {
        net_client_ = client;
        arduino_client_ = nullptr;
        FOTA_LOGD(tag, "Configured client path: ESP32 Native NetworkClient");
    }

    void fota_http_client::set_network_client(Client *client) {
        arduino_client_ = client;
        net_client_ = nullptr;
        FOTA_LOGD(tag, "Configured client path: Standard Arduino Client (Cellular/Ethernet stream)");
    }

    void fota_http_client::set_ca_cert(const char *pem) {
        ca_cert_ = pem;
        if (pem) {
            FOTA_LOGD(tag, "Custom CA Certificate attached to HTTP client");
        }
    }

    void fota_http_client::set_client_cert(const char *pem) {
        client_cert_ = pem;
        if (pem) {
            FOTA_LOGD(tag, "Client TLS Certificate attached to HTTP client");
        }
    }

    void fota_http_client::set_client_key(const char *pem) {
        client_key_ = pem;
        if (pem) {
            FOTA_LOGD(tag, "Client TLS Private Key attached to HTTP client");
        }
    }

    void fota_http_client::set_auth_token(const char *token) {
        if (token) {
            strncpy(auth_token_, token, sizeof(auth_token_) - 1);
            auth_token_[sizeof(auth_token_) - 1] = '\0';
            FOTA_LOGD(tag, "Bearer auth token registered (Length: %u)", static_cast<unsigned>(strlen(auth_token_)));
        } else {
            auth_token_[0] = '\0';
        }
    }

    void fota_http_client::configure_secure_client(NetworkClientSecure &client) const {
        if (ca_cert_) {
            client.setCACert(ca_cert_);
            FOTA_LOGD(tag, "TLS peer verification enabled with explicit Root CA");
        } else {
            client.setInsecure();
            FOTA_LOGW(tag, "TLS peer verification disabled! Use set_ca_cert() in production environments");
        }
        if (client_cert_) client.setCertificate(client_cert_);
        if (client_key_) client.setPrivateKey(client_key_);
    }

    bool fota_http_client::begin_native(HTTPClient &http, const char *url,
                                        std::unique_ptr<NetworkClient> &fallback_client) const {
        const parsed_url pu = parse_url(url);

        // Case 1: An external client was explicitly set
        if (net_client_) {
            // If it's already a secure client, configure TLS and use it
            if (auto *secure_client = dynamic_cast<NetworkClientSecure *>(net_client_)) {
                configure_secure_client(*secure_client);
                return http.begin(*net_client_, url);
            }

            // If HTTPS is required but net_client_ is unencrypted, override with a fallback secure client
            if (pu.is_https) {
                FOTA_LOGW(
                    tag,
                    "Provided NetworkClient does not support TLS! Switching to fallback NetworkClientSecure for HTTPS.");
                auto fallback = std::make_unique<NetworkClientSecure>();
                configure_secure_client(*fallback);
                const bool ok = http.begin(*fallback, url);
                fallback_client = std::move(fallback);
                return ok;
            }

            // Standard HTTP request using plain net_client_
            return http.begin(*net_client_, url);
        }

        // Case 2: No client set — create standard fallback client
        if (pu.is_https) {
            auto fallback = std::make_unique<NetworkClientSecure>();
            configure_secure_client(*fallback);
            const bool ok = http.begin(*fallback, url);
            fallback_client = std::move(fallback);
            return ok;
        } else {
            auto fallback = std::make_unique<NetworkClient>();
            const bool ok = http.begin(*fallback, url);
            fallback_client = std::move(fallback);
            return ok;
        }
    }

    bool fota_http_client::begin(HTTPClient &http, const char *url,
                                 std::unique_ptr<NetworkClient> &fallback_client) const {
        return begin_native(http, url, fallback_client);
    }

    bool fota_http_client::add_auth_header(HTTPClient &http) {
        if (auth_token_[0] == '\0') return false;
        char bearer[520];
        if (strncmp(auth_token_, "Bearer ", 7) == 0) {
            snprintf(bearer, sizeof(bearer), "%s", auth_token_);
        } else {
            snprintf(bearer, sizeof(bearer), "Bearer %s", auth_token_);
        }
        http.addHeader("Authorization", bearer);
        return true;
    }

    int fota_http_client::raw_http_request(const char *method, const char *url, const char *json_body, char *resp_buf,
                                           const size_t resp_buf_len, uint32_t timeout_ms) {
        if (!arduino_client_) {
            FOTA_LOGE(tag, "No active Arduino Client bound for raw HTTP request!");
            return -1;
        }

        if (timeout_ms < 15000) {
            timeout_ms = 15000;
        }

        arduino_client_->setTimeout(timeout_ms);

        const auto [host, port, path, is_https] = parse_url(url);
        FOTA_LOGD(tag, "Executing [RAW HTTP] %s -> Host: %s | Port: %d | Scheme: %s | Path: %s (Timeout: %u ms)",
                  method, host.c_str(), port, is_https ? "HTTPS" : "HTTP", path.c_str(), timeout_ms);

        if (!arduino_client_->connect(host.c_str(), port)) {
            FOTA_LOGE(tag, "Failed to establish socket connection to %s:%d", host.c_str(), port);
            return -1;
        }

        FOTA_LOGV(tag, "--- Outgoing HTTP Request Headers ---");
        FOTA_LOGV(tag, "-> %s %s HTTP/1.1", method, path.c_str());
        FOTA_LOGV(tag, "-> Host: %s", host.c_str());
        FOTA_LOGV(tag, "-> User-Agent: %s", FOTA_USER_AGENT);

        arduino_client_->printf("%s %s HTTP/1.1\r\n", method, path.c_str());
        arduino_client_->printf("Host: %s\r\n", host.c_str());
        arduino_client_->printf("User-Agent: %s\r\n", FOTA_USER_AGENT);
        arduino_client_->printf("Accept-Encoding: identity\r\n");

        if (auth_token_[0] != '\0') {
            if (strncmp(auth_token_, "Bearer ", 7) == 0) {
                arduino_client_->printf("Authorization: %s\r\n", auth_token_);
            } else {
                arduino_client_->printf("Authorization: Bearer %s\r\n", auth_token_);
            }
            FOTA_LOGV(tag, "-> Authorization: Bearer [PRESENT]");
        } else {
            FOTA_LOGV(tag, "-> Authorization: [NONE]");
        }

        if (json_body) {
            const size_t body_len = strlen(json_body);
            arduino_client_->printf("Content-Type: application/json\r\n");
            arduino_client_->printf("Content-Length: %u\r\n", static_cast<unsigned int>(body_len));
            FOTA_LOGV(tag, "-> Content-Type: application/json");
            FOTA_LOGV(tag, "-> Content-Length: %u", static_cast<unsigned int>(body_len));
        } else {
            arduino_client_->printf("Accept: application/json\r\n");
            FOTA_LOGV(tag, "-> Accept: application/json");
        }

        arduino_client_->printf("Connection: close\r\n\r\n");

        if (json_body) {
            arduino_client_->print(json_body);
        }

        arduino_client_->flush();

        const uint32_t start_time = millis();
        while (!arduino_client_->available() && arduino_client_->connected()) {
            if (millis() - start_time > timeout_ms) {
                FOTA_LOGE(tag, "HTTP response timeout while waiting for socket response from %s +%ums", host.c_str(),
                          millis() - start_time);
                arduino_client_->stop();
                return -1;
            }
            delay(20);
        }

        String status_line = arduino_client_->readStringUntil('\n');
        status_line.trim();
        FOTA_LOGD(tag, "[RAW HTTP] Response Status Line: %s", status_line.c_str());

        int http_code = -1;
        if (const int first_space = status_line.indexOf(' '); first_space != -1) {
            http_code = status_line.substring(first_space + 1, first_space + 4).toInt();
        }

        // Read response headers and detect chunked transfer encoding
        bool is_chunked = false;
        while (arduino_client_->connected() || arduino_client_->available()) {
            String line = arduino_client_->readStringUntil('\n');
            line.trim();
            if (line.length() == 0) break; // End of HTTP headers

            String lower_line = line;
            lower_line.toLowerCase();
            if (lower_line.startsWith("transfer-encoding:") && lower_line.indexOf("chunked") != -1) {
                is_chunked = true;
            }
            FOTA_LOGV(tag, "<- Header: %s", line.c_str());
        }

        // Read response payload body
        if (resp_buf && resp_buf_len > 0) {
            size_t idx = 0;
            if (is_chunked) {
                FOTA_LOGD(tag, "Decoding chunked HTTP response payload...");
                while (arduino_client_->connected() || arduino_client_->available()) {
                    String hex_line = arduino_client_->readStringUntil('\n');
                    hex_line.trim();
                    if (hex_line.length() == 0) continue;

                    const size_t chunk_size = strtoul(hex_line.c_str(), nullptr, 16);
                    if (chunk_size == 0) break; // End of chunked stream

                    size_t read_bytes = 0;
                    const uint32_t chunk_start = millis();
                    while (read_bytes < chunk_size && (arduino_client_->connected() || arduino_client_->available())) {
                        if (arduino_client_->available()) {
                            const char c = static_cast<char>(arduino_client_->read());
                            if (idx < resp_buf_len - 1) {
                                resp_buf[idx++] = c;
                            }
                            read_bytes++;
                        } else {
                            if (millis() - chunk_start > timeout_ms) break;
                            delay(5);
                        }
                    }
                    arduino_client_->readStringUntil('\n');
                }
                resp_buf[idx] = '\0';
            } else {
                const uint32_t body_start = millis();
                while ((arduino_client_->connected() || arduino_client_->available()) && idx < resp_buf_len - 1) {
                    if (arduino_client_->available()) {
                        resp_buf[idx++] = static_cast<char>(arduino_client_->read());
                    } else {
                        if (millis() - body_start > timeout_ms) break;
                        delay(5);
                    }
                }
                resp_buf[idx] = '\0';
            }
            FOTA_LOGD(tag, "[RAW HTTP] Response Body (%u bytes):\n%s", static_cast<unsigned int>(idx), resp_buf);
        }

        arduino_client_->stop();
        return http_code;
    }

    int fota_http_client::get(const char *url, char *resp_buf, const size_t resp_buf_len, const uint32_t timeout_ms) {
        FOTA_LOGI(tag, "GET -> %s", url);
        if (arduino_client_) {
            return raw_http_request("GET", url, nullptr, resp_buf, resp_buf_len, timeout_ms);
        }

        HTTPClient http;
        if (std::unique_ptr<NetworkClient> fallback_client; !begin_native(http, url, fallback_client)) {
            FOTA_LOGE(tag, "HTTP begin failed for URL: %s", url);
            return -1;
        }

        add_auth_header(http);
        http.addHeader("Accept", "application/json");
        http.addHeader("User-Agent", FOTA_USER_AGENT);
        http.setTimeout(timeout_ms < 15000 ? 15000 : timeout_ms);

        const int http_code = http.GET();
        FOTA_LOGI(tag, "Native GET status code: %d", http_code);

        if (resp_buf && resp_buf_len > 0) {
            const String body = http.getString();
            strncpy(resp_buf, body.c_str(), resp_buf_len - 1);
            resp_buf[resp_buf_len - 1] = '\0';
            FOTA_LOGD(tag, "Native GET Response Body:\n%s", resp_buf);
        }

        http.end();
        return http_code;
    }

    int fota_http_client::post(const char *url, const char *json_body, char *resp_buf, const size_t resp_buf_len,
                               const uint32_t timeout_ms) {
        FOTA_LOGI(tag, "POST -> %s", url);
        if (arduino_client_) {
            return raw_http_request("POST", url, json_body, resp_buf, resp_buf_len, timeout_ms);
        }

        HTTPClient http;
        if (std::unique_ptr<NetworkClient> fallback_client; !begin_native(http, url, fallback_client)) {
            FOTA_LOGE(tag, "HTTP begin failed for URL: %s", url);
            return -1;
        }

        add_auth_header(http);
        http.addHeader("Content-Type", "application/json");
        http.addHeader("User-Agent", FOTA_USER_AGENT);
        http.setTimeout(timeout_ms < 15000 ? 15000 : timeout_ms);

        const int http_code = http.POST(reinterpret_cast<uint8_t *>(const_cast<char *>(json_body)), strlen(json_body));
        FOTA_LOGI(tag, "Native POST status code: %d", http_code);

        if (resp_buf && resp_buf_len > 0) {
            const String body = http.getString();
            strncpy(resp_buf, body.c_str(), resp_buf_len - 1);
            resp_buf[resp_buf_len - 1] = '\0';
            FOTA_LOGD(tag, "Native POST Response Body:\n%s", resp_buf);
        }

        http.end();
        return http_code;
    }

    bool fota_http_client::open_download_stream(const char *url, int &http_code, int &content_size, Stream *&stream,
                                                HTTPClient &http_out, std::unique_ptr<NetworkClient> &fallback_client,
                                                const size_t resume_offset) {
        FOTA_LOGI(tag, "Opening download stream: %s (Resume Offset: %u bytes)", url,
                  static_cast<unsigned>(resume_offset));

        // Path A: Arduino Client Stream (Custom / Cellular / Ethernet Client)
        if (arduino_client_) {
            arduino_client_->setTimeout(FOTA_DOWNLOAD_TIMEOUT_MS);

            auto current_url = String(url);
            int redirect_count = 0;
            constexpr int max_redirects = 5;

            while (redirect_count < max_redirects) {
                http_code = -1; // Reset status code for new attempt

                const auto [host, port, path, is_https] = parse_url(current_url.c_str());
                FOTA_LOGD(tag, "[Stream] Connecting to Host: %s | Port: %d | Path: %s",
                          host.c_str(), port, path.c_str());

                if (!arduino_client_->connect(host.c_str(), port)) {
                    FOTA_LOGE(tag, "Download stream socket connect failed: %s:%d", host.c_str(), port);
                    return false;
                }

                arduino_client_->printf("GET %s HTTP/1.1\r\n", path.c_str());
                arduino_client_->printf("Host: %s\r\n", host.c_str());
                arduino_client_->printf("User-Agent: %s\r\n", FOTA_USER_AGENT);

                // Preserve Range header across redirects
                if (resume_offset > 0) {
                    arduino_client_->printf("Range: bytes=%u-\r\n", static_cast<unsigned>(resume_offset));
                }

                // Send authorization token only on initial domain request
                if (redirect_count == 0 && auth_token_[0] != '\0') {
                    if (strncmp(auth_token_, "Bearer ", 7) == 0) {
                        arduino_client_->printf("Authorization: %s\r\n", auth_token_);
                    } else {
                        arduino_client_->printf("Authorization: Bearer %s\r\n", auth_token_);
                    }
                }

                arduino_client_->printf("Connection: close\r\n\r\n");
                arduino_client_->flush();

                const uint32_t start_time = millis();
                while (!arduino_client_->available() && arduino_client_->connected()) {
                    if (millis() - start_time > FOTA_DOWNLOAD_TIMEOUT_MS) {
                        FOTA_LOGE(tag, "Download response timeout while waiting for stream headers");
                        arduino_client_->stop();
                        return false;
                    }
                    delay(20);
                }

                const String status_line = arduino_client_->readStringUntil('\n');
                if (const int first_space = status_line.indexOf(' '); first_space != -1) {
                    http_code = status_line.substring(first_space + 1, first_space + 4).toInt();
                }

                FOTA_LOGI(tag, "Download Stream Status Code: %d (%s)", http_code, status_line.c_str());

                content_size = -1;
                String location_header = "";

                while (arduino_client_->connected() || arduino_client_->available()) {
                    String line = arduino_client_->readStringUntil('\n');
                    line.trim();
                    if (line.length() == 0) break; // End of HTTP headers

                    if (const int colon = line.indexOf(':'); colon != -1) {
                        String header_name = line.substring(0, colon);
                        header_name.trim();
                        if (header_name.equalsIgnoreCase("Content-Length")) {
                            content_size = line.substring(colon + 1).toInt();
                        } else if (header_name.equalsIgnoreCase("Location")) {
                            location_header = line.substring(colon + 1);
                            location_header.trim();
                        }
                    }
                }

                // Handle HTTP Redirects
                if (http_code == 301 || http_code == 302 || http_code == 303 || http_code == 307 || http_code == 308) {
                    if (location_header.length() > 0) {
                        FOTA_LOGI(tag, "Following HTTP %d redirect to: %s", http_code, location_header.c_str());
                        arduino_client_->stop();
                        delay(100); // Allow socket/TLS state to properly clear before connecting to new host

                        if (location_header.startsWith("http://") || location_header.startsWith("https://")) {
                            current_url = location_header;
                        } else {
                            String scheme = is_https ? "https://" : "http://";
                            if (!location_header.startsWith("/")) {
                                location_header = "/" + location_header;
                            }
                            current_url = scheme + host + (port != 80 && port != 443
                                                               ? ":" + String(port)
                                                               : "") + location_header;
                        }

                        redirect_count++;
                        continue;
                    }

                    FOTA_LOGE(tag, "Received HTTP %d redirect but 'Location' header was missing!", http_code);
                    arduino_client_->stop();
                    return false;
                }

                FOTA_LOGI(tag, "Download Content-Length: %d bytes (%d KB)", content_size, content_size / 1024);
                stream = arduino_client_;
                return (http_code == HTTP_CODE_OK || http_code == 206);
            }

            FOTA_LOGE(tag, "Exceeded maximum HTTP redirect limit (%d redirects)", max_redirects);
            arduino_client_->stop();
            return false;
        }

        // Path B: Native ESP32 NetworkClient Path (HTTPClient)
        auto current_url = String(url);
        int redirect_count = 0;
        constexpr int max_redirects = 5;

        while (redirect_count < max_redirects) {
            http_code = -1;

            if (redirect_count > 0) {
                http_out.end();
                delay(100); // Allow underlying socket/TLS layer to clear
            }

            if (!begin_native(http_out, current_url.c_str(), fallback_client)) {
                FOTA_LOGE(tag, "HTTP begin failed for download stream: %s", current_url.c_str());
                return false;
            }

            http_out.setTimeout(FOTA_DOWNLOAD_TIMEOUT_MS);
            http_out.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
            // Manual redirect handling preserves custom headers

            const char *header_keys[] = {"Location", "Content-Length", "Content-Range"};
            http_out.collectHeaders(header_keys, 3);

            // Re-apply Range header on every redirect attempt
            if (resume_offset > 0) {
                char range_header[64];
                snprintf(range_header, sizeof(range_header), "bytes=%u-", static_cast<unsigned int>(resume_offset));
                http_out.addHeader("Range", range_header);
            }

            if (redirect_count == 0 && auth_token_[0] != '\0') {
                add_auth_header(http_out);
            }

            http_out.addHeader("User-Agent", FOTA_USER_AGENT);

            http_code = http_out.GET();
            content_size = http_out.getSize();

            FOTA_LOGI(tag, "Native Stream Code: %d | Content-Length: %d bytes (%d KB)",
                      http_code, content_size, content_size / 1024);

            if (http_code == 301 || http_code == 302 || http_code == 303 || http_code == 307 || http_code == 308) {
                String location = http_out.getLocation();
                if (location.length() == 0) {
                    location = http_out.header("Location");
                }

                if (location.length() > 0) {
                    FOTA_LOGI(tag, "Following HTTP %d redirect to: %s", http_code, location.c_str());
                    if (location.startsWith("http://") || location.startsWith("https://")) {
                        current_url = location;
                    } else {
                        const parsed_url pu = parse_url(current_url.c_str());
                        String scheme = pu.is_https ? "https://" : "http://";
                        if (!location.startsWith("/")) location = "/" + location;
                        current_url = scheme + pu.host + (pu.port != 80 && pu.port != 443 ? ":" + String(pu.port) : "")
                                      + location;
                    }
                    redirect_count++;
                    continue;
                }

                FOTA_LOGE(tag, "Received HTTP %d redirect but 'Location' header was missing!", http_code);
                http_out.end();
                return false;
            }

            stream = http_out.getStreamPtr();
            return (http_code == HTTP_CODE_OK || http_code == 206);
        }

        FOTA_LOGE(tag, "Exceeded maximum HTTP redirect limit (%d redirects)", max_redirects);
        http_out.end();
        return false;
    }

    bool fota_http_client::is_download_connected(HTTPClient &http_out) const {
        if (arduino_client_) return arduino_client_->connected();
        return http_out.connected();
    }

    void fota_http_client::close_download_stream(HTTPClient &http_out) const {
        FOTA_LOGI(tag, "Closing download stream link");
        if (arduino_client_) {
            arduino_client_->stop();
        } else {
            // Force-stop the stream socket to avoid mbedTLS close_notify timeout
            if (auto *stream = http_out.getStreamPtr()) {
                stream->stop();
            }
            http_out.end();
        }
    }
} // namespace fota::net
