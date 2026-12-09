#include "net/FotaHttpClient.h"
#include "core/FotaVersion.h"
#include <cassert>
#include <iostream>
#include <vector>

// Intentionally no ESP32 network base class. Simulates wire bytes, not HTTP semantics.
class FakeClient final : public Client {
public:
    std::vector<std::string> responses, requests, hosts;
    std::vector<unsigned> ports;
    size_t cursor = 0, next = 0;
    bool opened = false, keep_open = false;
    int connect(IPAddress, uint16_t) override { return 0; }
    int connect(const char *host, uint16_t port) override {
        if (next >= responses.size()) return 0;
        hosts.emplace_back(host); ports.push_back(port); requests.emplace_back();
        ++next; cursor = 0; opened = true; return 1;
    }
    size_t write(uint8_t c) override { requests.back() += char(c); return 1; }
    size_t write(const uint8_t *p, size_t n) override { requests.back().append(reinterpret_cast<const char *>(p), n); return n; }
    int available() override { return opened ? int(responses[next - 1].size() - cursor) : 0; }
    int read() override { return available() ? static_cast<unsigned char>(responses[next - 1][cursor++]) : -1; }
    int read(uint8_t *p, size_t n) override { size_t i=0; for (; i<n && available(); ++i) p[i]=read(); return int(i); }
    int peek() override { return available() ? responses[next-1][cursor] : -1; }
    void flush() override {}
    void stop() override { opened = false; }
    uint8_t connected() override { return opened && (keep_open || available()); }
    operator bool() override { return opened; }
};
static std::string response(std::string body, std::string headers = "", int status = 200) {
    return "HTTP/1.1 " + std::to_string(status) + " Test\r\nContent-Length: " + std::to_string(body.size()) + "\r\n" + headers + "\r\n" + body;
}
int main() {
    using fota::net::fota_http_client;
    char body[32];
    {
        fota_http_client http;
        assert(http.get("https://example.test", body, sizeof(body)) < 0 && body[0] == '\0');
        FakeClient client; client.responses = {response("hello")}; http.set_network_client(client);
        assert(http.get("https://example.test:8443/a?x=1", body, sizeof(body)) == 200);
        assert(std::string(body) == "hello" && client.ports[0] == 8443);
        assert(client.requests[0].find("Host: example.test:8443\r\n") != std::string::npos);
        assert(!client.opened);
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        for (const char *url : {"http://example.test", "ftp://x", "https://", "https://x:0", "https://x:99999", "https://user@x", "https://x/\r\nInjected:yes"}) {
            assert(http.get(url, body, sizeof(body)) < 0);
        }
        assert(client.requests.empty());
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client); http.set_auth_token("secret");
        client.responses = {response("", "Location: next\r\n", 302), response("", "Location: https://cdn.test/file\r\n", 307), response("abc")};
        int code, size; Stream *stream;
        assert(http.open_download_stream("https://origin.test/dir/start", code, size, stream, 0, 3));
        assert(client.requests[1].find("GET /dir/next HTTP/1.1") == 0);
        assert(client.requests[1].find("Authorization: Bearer secret") != std::string::npos);
        assert(client.requests[2].find("Authorization:") == std::string::npos);
        assert(stream && stream->readBytes(body, 3) == 3 && std::string(body, 3) == "abc");
        assert(http.get("https://origin.test", body, sizeof(body)) < 0); // Live stream is preserved.
        http.close_download_stream(); assert(!client.opened);
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        client.responses = {response("", "Location: http://downgrade.test/file\r\n", 302)};
        int code, size; Stream *stream;
        assert(!http.open_download_stream("https://origin.test", code, size, stream));
        assert(client.hosts.size() == 1 && stream == nullptr && !client.opened);
    }
    {
        for (const auto &range : {"bytes 3-5/6", "bytes 2-4/6", "bytes 3-5/7", "bytes 3-5/*", ""}) {
            FakeClient client; fota_http_client http; http.set_network_client(client);
            client.responses = {response("def", "Content-Range: " + std::string(range) + "\r\n", 206)};
            int code, size; Stream *stream;
            assert(http.open_download_stream("https://x.test/f", code, size, stream, 3, 6) == (std::string(range) == "bytes 3-5/6"));
            assert(client.requests[0].find("Range: bytes=3-") != std::string::npos);
        }
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        client.responses = {response("toolong"), "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nx", response("abc"), "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 3\r\n\r\nabc"};
        assert(http.get("https://x.test", body, 3) < 0 && body[2] == '\0');
        assert(http.get("https://x.test", body, sizeof(body)) < 0);
        int code, size; Stream *stream;
        assert(!http.open_download_stream("https://x.test", code, size, stream, 0, 4));
        assert(http.get("https://x.test", body, sizeof(body)) < 0);
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client); client.keep_open = true;
        client.responses = {"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n", "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nx"};
        auto start = millis(); assert(http.get("https://x.test", body, sizeof(body), 20) < 0);
        assert(millis() - start < 100 && !client.opened);
        start = millis(); assert(http.get("https://x.test", body, sizeof(body), 20) < 0);
        assert(millis() - start < 100 && !client.opened);
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        client.responses = {"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nab\r\n1\r\nc\r\n0\r\n\r\n"};
        assert(http.get("https://x.test", body, sizeof(body)) == 200 && std::string(body) == "abc");
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        client.responses = {response("{}")}; http.set_auth_token("Bearer token");
        assert(http.post("https://x.test/p", "{}", body, sizeof(body)) == 200);
        assert(client.requests[0].find("Authorization: Bearer token\r\n") != std::string::npos);
        assert(client.requests[0].find("Content-Length: 2\r\n") != std::string::npos);
        assert(client.requests[0].substr(client.requests[0].size() - 6) == "\r\n\r\n{}");
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        http.set_auth_token("backend-secret"); http.set_auth_origin("https://backend.test/base");
        client.responses = {response("abc")};
        int code, size; Stream *stream;
        assert(http.open_download_stream("https://storage.test/file?signature=abc", code, size, stream, 0, 3));
        assert(client.requests[0].find("Authorization:") == std::string::npos);
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        client.responses = {response("abc", "Content-Encoding: gzip\r\n"),
                            "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n",
                            response("abc", "Content-Range: bytes 0-2/3\r\n", 206)};
        int code, size; Stream *stream;
        assert(!http.open_download_stream("https://x.test", code, size, stream, 0, 3));
        assert(!http.open_download_stream("https://x.test", code, size, stream, 0, 3));
        assert(!http.open_download_stream("https://x.test", code, size, stream, 0, 3));
    }
    {
        FakeClient client; fota_http_client http; http.set_network_client(client);
        client.responses = {"HTTP/1.1 200 OK\r\ncontent-length: 3\r\n\r\nabc", response("abcdef")};
        assert(http.get("https://x.test", body, sizeof(body)) == 200 && std::string(body) == "abc");
        int code, size; Stream *stream;
        assert(http.open_download_stream("https://x.test", code, size, stream, 3, 6) && code == 200 && size == 6);
    }
    std::cout << "transport regressions passed\n";
}
