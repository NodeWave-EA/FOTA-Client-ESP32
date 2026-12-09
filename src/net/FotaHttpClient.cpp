#include "FotaHttpClient.h"
#include <HttpClient.h>
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <new>

namespace fota::net {
    namespace {
        struct url_parts {
            String host;
            String path;
            uint16_t port{443};
        };

        bool safe_text(const char *text) {
            if (!text) return false;
            for (; *text; ++text) {
                if (static_cast<unsigned char>(*text) <= 32 || *text == 127) return false;
            }
            return true;
        }

        bool parse_url(const char *url, url_parts &out) {
            if (!url || strlen(url) > FOTA_MAX_URL_LENGTH || strncmp(url, "https://", 8) || !safe_text(url)) {
                return false;
            }
            const char *authority = url + 8;
            const char *end = authority + strcspn(authority, "/?#");
            if (end == authority || static_cast<size_t>(end - authority) > 259) return false;
            String host_port;
            if (!host_port.concat(authority, end - authority) || host_port.indexOf('@') >= 0 ||
                host_port.indexOf('[') >= 0 || host_port.indexOf(']') >= 0) return false;
            const int colon = host_port.indexOf(':');
            if (colon >= 0) {
                const char *port = host_port.c_str() + colon + 1;
                if (!*port || strspn(port, "0123456789") != strlen(port)) return false;
                const unsigned long value = strtoul(port, nullptr, 10);
                if (value == 0 || value > 65535) return false;
                out.port = static_cast<uint16_t>(value);
                out.host = host_port.substring(0, colon);
            } else {
                out.host = host_port;
            }
            if (out.host.length() == 0 || out.host.length() > 253) return false;
            for (size_t i = 0; i < out.host.length(); ++i) {
                const char c = out.host[i];
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '.' || c == '-')) return false;
            }
            out.path = (*end == '/') ? "" : "/";
            if (!out.path.concat(end, strcspn(end, "#"))) return false;
            return out.path.length() > 0;
        }

        String origin(const url_parts &url) {
            return String("https://") + url.host + ":" + String(url.port);
        }

        bool number(const char *&text, unsigned long &value) {
            if (*text < '0' || *text > '9') return false;
            char *end = nullptr;
            errno = 0;
            value = strtoul(text, &end, 10);
            if (errno || value > INT_MAX) return false;
            text = end;
            return true;
        }

        bool redirect_status(int code) {
            return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
        }
    }

    struct fota_http_client::session {
        String host; // HttpClient borrows this address.
        HttpClient http;
        String location;
        String content_range;
        int length{-1};
        bool chunked{false};
        bool encoded{false};

        session(Client &client, const url_parts &url, uint32_t timeout)
            : host(url.host), http(client, host.c_str(), url.port) {
            http.setHttpResponseTimeout(timeout);
            http.setHttpWaitForDataDelay(1);
            http.setTimeout(timeout);
        }
        ~session() { http.stop(); }

        // Read through ArduinoHttpClient's header state machine, bounding both header
        // memory and time. headerAvailable() in upstream has no timeout or size limit.
        int headers(uint32_t timeout) {
            String line;
            size_t total = 0;
            uint32_t last_data = millis();
            while (!http.endOfHeadersReached()) {
                if (!http.available()) {
                    if (!http.connected() || millis() - last_data >= timeout) return HTTP_ERROR_TIMED_OUT;
                    delay(1);
                    continue;
                }
                const int c = http.readHeader();
                if (c < 0) continue;
                last_data = millis();
                if (++total > FOTA_MAX_HEADER_BYTES) return HTTP_ERROR_INVALID_RESPONSE;
                if (c == '\r') continue;
                if (c != '\n') {
                    if (line.length() >= FOTA_MAX_URL_LENGTH || !line.concat(static_cast<char>(c))) {
                        return HTTP_ERROR_INVALID_RESPONSE;
                    }
                    continue;
                }
                const int colon = line.indexOf(':');
                if (colon > 0) {
                    const String name = line.substring(0, colon);
                    String value = line.substring(colon + 1);
                    value.trim();
                    if (name.equalsIgnoreCase("Location")) location = value;
                    else if (name.equalsIgnoreCase("Content-Range")) content_range = value;
                    else if (name.equalsIgnoreCase("Content-Length")) {
                        const char *p = value.c_str();
                        unsigned long n;
                        if (!number(p, n) || *p || (length >= 0 && length != static_cast<int>(n))) {
                            return HTTP_ERROR_INVALID_RESPONSE;
                        }
                        length = static_cast<int>(n);
                    } else if (name.equalsIgnoreCase("Transfer-Encoding")) {
                        // Firmware rejects chunked responses; metadata uses HttpClient's decoder.
                        if (!value.equalsIgnoreCase("identity")) chunked = true;
                    } else if (name.equalsIgnoreCase("Content-Encoding")) {
                        encoded = !value.equalsIgnoreCase("identity");
                    }
                } else if (line.length()) return HTTP_ERROR_INVALID_RESPONSE;
                line = "";
            }
            if (encoded || (chunked && length >= 0)) return HTTP_ERROR_INVALID_RESPONSE;
            return HTTP_SUCCESS;
        }
    };

    fota_http_client::fota_http_client() = default;
    fota_http_client::~fota_http_client() = default;

    void fota_http_client::set_network_client(Client *client) {
        close_download_stream();
        client_ = client;
    }

    int fota_http_client::open(const char *method, const char *url, const char *body,
                               uint32_t timeout, size_t offset, bool redirects) {
        if (session_) return HTTP_ERROR_API; // Never interrupt a live firmware stream.
        if (!client_ || !timeout) return HTTP_ERROR_API;
        url_parts initial;
        if (!parse_url(url, initial)) return HTTP_ERROR_INVALID_RESPONSE;
        url_parts auth_target;
        if (auth_origin_ && !parse_url(auth_origin_, auth_target)) return HTTP_ERROR_INVALID_RESPONSE;
        const String initial_origin = auth_origin_ ? origin(auth_target) : origin(initial);
        String current(url);
        bool send_auth = true;
        for (unsigned hop = 0; hop <= FOTA_MAX_REDIRECTS; ++hop) {
            url_parts target;
            if (!parse_url(current.c_str(), target)) return HTTP_ERROR_INVALID_RESPONSE;
            send_auth = send_auth && origin(target).equalsIgnoreCase(initial_origin);
            session_.reset(new (std::nothrow) session(*client_, target, timeout));
            if (!session_) return HTTP_ERROR_API;
            auto &http = session_->http;
            http.noDefaultRequestHeaders();
            http.beginRequest();
            const int result = http.startRequest(target.path.c_str(), method);
            if (result != HTTP_SUCCESS) { session_.reset(); return result; }
            http.sendHeader("Host", (target.port == 443 ? target.host : target.host + ":" + String(target.port)).c_str());
            http.sendHeader("User-Agent", FOTA_USER_AGENT);
            http.sendHeader("Accept-Encoding", "identity");
            if (send_auth && auth_token_ && *auth_token_) {
                if (strpbrk(auth_token_, "\r\n")) {
                    session_.reset();
                    return HTTP_ERROR_API;
                }
                http.sendHeader("Authorization", strncmp(auth_token_, "Bearer ", 7) == 0
                    ? auth_token_ : (String("Bearer ") + auth_token_).c_str());
            }
            if (offset) http.sendHeader("Range", (String("bytes=") + String(static_cast<unsigned>(offset)) + "-").c_str());
            if (body) {
                http.sendHeader("Content-Type", "application/json");
                http.sendHeader("Content-Length", static_cast<int>(strlen(body)));
                http.beginBody();
                if (http.write(reinterpret_cast<const uint8_t *>(body), strlen(body)) != strlen(body)) {
                    session_.reset();
                    return HTTP_ERROR_CONNECTION_FAILED;
                }
            }
            http.endRequest();
            const int code = http.responseStatusCode();
            const int header_result = code > 0 ? session_->headers(timeout) : code;
            if (header_result < 0) { session_.reset(); return header_result; }
            if (!redirects || !redirect_status(code)) return code;
            String location = session_->location;
            session_.reset();
            if (!location.length() || hop == FOTA_MAX_REDIRECTS) return HTTP_ERROR_INVALID_RESPONSE;
            if (location.startsWith("https://")) current = location;
            else if (location.startsWith("//")) current = String("https:") + location;
            else if (location.indexOf(":") >= 0 && !location.startsWith("/")) return HTTP_ERROR_INVALID_RESPONSE;
            else if (location.startsWith("/")) current = origin(target) + location;
            else {
                String path = target.path;
                const int query = path.indexOf('?');
                if (query >= 0) path = path.substring(0, query);
                if (location.startsWith("?")) current = origin(target) + path + location;
                else current = origin(target) + path.substring(0, path.lastIndexOf('/') + 1) + location;
            }
        }
        return HTTP_ERROR_INVALID_RESPONSE;
    }

    int fota_http_client::request(const char *method, const char *url, const char *body,
                                  char *buffer, size_t capacity, uint32_t timeout) {
        if (buffer && capacity) buffer[0] = '\0';
        const int code = open(method, url, body, timeout, 0, body == nullptr);
        if (code < 0) return code;
        if (!buffer || !capacity) { session_.reset(); return code; }
        auto &http = session_->http;
        size_t used = 0;
        uint32_t last_data = millis();
        int result = code;
        while (session_->length < 0 || used < static_cast<size_t>(session_->length)) {
            if (http.available()) {
                // Use the byte API: upstream's bulk read bypasses its chunk decoder.
                const int c = http.read();
                if (c < 0) continue;
                if (used + 1 >= capacity) { result = HTTP_ERROR_INVALID_RESPONSE; break; }
                buffer[used++] = static_cast<char>(c);
                last_data = millis();
            } else if (!http.connected()) {
                if (session_->length >= 0 && used != static_cast<size_t>(session_->length)) result = HTTP_ERROR_INVALID_RESPONSE;
                break;
            } else if (millis() - last_data >= timeout) { result = HTTP_ERROR_TIMED_OUT; break; }
            else delay(1);
        }
        buffer[used] = '\0';
        session_.reset();
        return result;
    }

    int fota_http_client::get(const char *url, char *buffer, size_t capacity, uint32_t timeout) {
        return request("GET", url, nullptr, buffer, capacity, timeout);
    }
    int fota_http_client::post(const char *url, const char *body, char *buffer, size_t capacity, uint32_t timeout) {
        return request("POST", url, body ? body : "", buffer, capacity, timeout);
    }

    bool fota_http_client::open_download_stream(const char *url, int &code, int &size, Stream *&stream,
                                                size_t offset, size_t expected) {
        stream = nullptr;
        size = -1;
        code = open("GET", url, nullptr, FOTA_DOWNLOAD_TIMEOUT_MS, offset, true);
        if (code < 0) return false;
        size = session_->length;
        bool valid = (code == 200 || (offset && code == 206)) && size > 0 &&
                     static_cast<size_t>(size) <= FOTA_MAX_FIRMWARE_SIZE && !session_->chunked;
        if (code == 206) {
            const char *p = session_->content_range.c_str();
            unsigned long start = 0, end = 0, total = 0;
            valid = valid && strncmp(p, "bytes ", 6) == 0;
            if (valid) {
                p += 6;
                valid = number(p, start) && *p++ == '-' && number(p, end) && *p++ == '/' && number(p, total) && !*p &&
                        start == offset && end >= start && end < total && end + 1 == total &&
                        end - start + 1 == static_cast<unsigned>(size) && total <= FOTA_MAX_FIRMWARE_SIZE &&
                        (!expected || total == expected);
            }
        } else if (expected) valid = valid && static_cast<size_t>(size) == expected;
        if (!valid) { session_.reset(); return false; }
        stream = &session_->http;
        return true;
    }

    bool fota_http_client::is_download_connected() const { return session_ && session_->http.connected(); }
    void fota_http_client::close_download_stream() { session_.reset(); }
}
