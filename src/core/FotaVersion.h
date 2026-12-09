#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Strict unsigned major.minor.patch, optionally prefixed with v/V.
// Returns 1 on valid input, setting comparison to -1, 0, or 1; otherwise 0.
int fota_version_compare(const char *left, const char *right, int *comparison);
#ifdef __cplusplus
}
#endif
