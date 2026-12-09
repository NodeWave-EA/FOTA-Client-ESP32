#include "FotaVersion.h"
#include <stddef.h>

static int parse(const char *text, uint32_t parts[3]) {
    if (!text) return 0;
    if (*text == 'v' || *text == 'V') ++text;
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t value = 0;
        const char *start = text;
        if (*text < '0' || *text > '9') return 0;
        while (*text >= '0' && *text <= '9') {
            const uint32_t digit = (uint32_t)(*text++ - '0');
            if (value > (UINT32_MAX - digit) / 10) return 0;
            value = value * 10 + digit;
        }
        if (text - start > 1 && *start == '0') return 0;
        parts[i] = value;
        if (i < 2 && *text++ != '.') return 0;
    }
    return *text == '\0';
}

int fota_version_compare(const char *left, const char *right, int *comparison) {
    uint32_t a[3], b[3];
    if (!comparison || !parse(left, a) || !parse(right, b)) return 0;
    *comparison = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if (a[i] != b[i]) { *comparison = a[i] > b[i] ? 1 : -1; break; }
    }
    return 1;
}
