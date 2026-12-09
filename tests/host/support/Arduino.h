#pragma once
// Small host shim for Arduino's String/Print/Stream API. HTTP parsing is the real
// ArduinoHttpClient source installed by PlatformIO, not a mock HTTP implementation.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
using byte = uint8_t;
using std::min;
inline uint32_t host_clock = 0;
inline uint32_t millis() { return host_clock++; }
inline void delay(uint32_t ms) { host_clock += ms; }
inline bool isHexadecimalDigit(char c) { return std::isxdigit(static_cast<unsigned char>(c)); }
inline bool isSpace(char c) { return std::isspace(static_cast<unsigned char>(c)); }
class String {
    std::string value_;
public:
    String() = default;
    String(const char *s) : value_(s ? s : "") {}
    String(std::string s) : value_(std::move(s)) {}
    explicit String(unsigned int n) : value_(std::to_string(n)) {}
    explicit String(int n) : value_(std::to_string(n)) {}
    size_t length() const { return value_.size(); }
    const char *c_str() const { return value_.c_str(); }
    char operator[](size_t i) const { return value_[i]; }
    char &operator[](size_t i) { return value_[i]; }
    bool concat(char c) { value_ += c; return true; }
    bool concat(const char *s, size_t n) { value_.append(s, n); return true; }
    bool reserve(size_t n) { value_.reserve(n); return true; }
    int indexOf(char c) const { auto i = value_.find(c); return i == std::string::npos ? -1 : int(i); }
    int indexOf(const char *s) const { auto i = value_.find(s); return i == std::string::npos ? -1 : int(i); }
    int lastIndexOf(char c) const { auto i = value_.rfind(c); return i == std::string::npos ? -1 : int(i); }
    String substring(size_t a, size_t b = std::string::npos) const {
        return a >= value_.size() ? String() : String(value_.substr(a, b == std::string::npos ? b : b-a));
    }
    bool startsWith(const char *s) const { return value_.rfind(s, 0) == 0; }
    bool equalsIgnoreCase(const String &s) const {
        if (length() != s.length()) return false;
        for (size_t i = 0; i < length(); ++i) if (std::tolower(value_[i]) != std::tolower(s[i])) return false;
        return true;
    }
    void trim() {
        while (!value_.empty() && std::isspace(value_.back())) value_.pop_back();
        value_.erase(0, value_.find_first_not_of(" \r\n\t"));
    }
    String &operator+=(char c) { value_ += c; return *this; }
    friend String operator+(const String &a, const String &b) { return a.value_ + b.value_; }
};
class Print {
public:
    virtual ~Print() = default;
    virtual size_t write(uint8_t) = 0;
    virtual size_t write(const uint8_t *p, size_t n) {
        size_t i = 0; for (; i < n && write(p[i]); ++i) {} return i;
    }
    size_t print(const char *s) { return write(reinterpret_cast<const uint8_t *>(s), strlen(s)); }
    size_t print(const String &s) { return print(s.c_str()); }
    size_t print(int n) { return print(std::to_string(n).c_str()); }
    size_t print(unsigned n) { return print(std::to_string(n).c_str()); }
    size_t println() { return print("\r\n"); }
    template<class T> size_t println(const T &t) { size_t n = print(t); return n + println(); }
};
class Stream : public Print {
    uint32_t timeout_ = 1000;
protected:
    int timedRead() {
        uint32_t start = millis();
        do { int c = read(); if (c >= 0) return c; } while (millis() - start < timeout_);
        return -1;
    }
public:
    virtual int available() = 0;
    virtual int read() = 0;
    virtual int peek() = 0;
    virtual void flush() = 0;
    void setTimeout(uint32_t t) { timeout_ = t; }
    size_t readBytes(char *p, size_t n) {
        size_t i = 0;
        for (; i < n; ++i) { int c = timedRead(); if (c < 0) break; p[i] = char(c); }
        return i;
    }
};
