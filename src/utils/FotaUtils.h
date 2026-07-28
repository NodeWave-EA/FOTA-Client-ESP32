#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fota::utils {
    inline int hex_char_to_val(const char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    inline int hex_to_bin(const char *hex, uint8_t *out, const size_t expected_len) {
        if (!hex || !out) return -1;
        const size_t hex_len = strlen(hex);
        if (hex_len != expected_len * 2) return -1;

        for (size_t i = 0; i < expected_len; i++) {
            const int hi = hex_char_to_val(hex[i * 2]);
            const int lo = hex_char_to_val(hex[i * 2 + 1]);
            if (hi < 0 || lo < 0) return -1;
            out[i] = static_cast<uint8_t>((hi << 4) | lo);
        }
        return 0;
    }

    inline void bytes_to_hex(const uint8_t *data, const size_t len, char *out) {
        if (!data || !out) return;
        static constexpr char hex_chars[] = "0123456789abcdef";
        for (size_t i = 0; i < len; i++) {
            out[i * 2] = hex_chars[(data[i] >> 4) & 0x0F];
            out[i * 2 + 1] = hex_chars[data[i] & 0x0F];
        }
        out[len * 2] = '\0';
    }

    /**
     * @brief Constant-time memory comparison to mitigate timing side-channel attacks.
     */
    inline bool constant_time_compare(const uint8_t *a, const uint8_t *b, const size_t len) {
        if (!a || !b) return false;
        volatile uint8_t diff = 0;
        for (size_t i = 0; i < len; ++i) {
            diff |= (a[i] ^ b[i]);
        }
        return diff == 0;
    }
} // namespace fota::utils
