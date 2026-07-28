#include "FotaVerify.h"
#include "crypto/FotaCrypto.h"
#include "utils/FotaLogger.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <climits>

namespace fota::verify {
    static auto tag = "FotaVerify";

    fota_verify::fota_verify(const pki::device_pki &pki) : pki_(pki) {
    }

    static void parse_sem_ver(const char *ver, int &major, int &minor, int &patch) {
        major = minor = patch = 0;
        if (!ver) return;

        // Skip 'v' prefix if present
        if (ver[0] == 'v' || ver[0] == 'V') {
            ver++;
        }

        char *end_ptr = nullptr;

        // Parse Major Version
        errno = 0;
        long val = std::strtol(ver, &end_ptr, 10);
        if (end_ptr == ver || errno == ERANGE || val > INT_MAX || val < INT_MIN) return;
        major = static_cast<int>(val);

        // Expecting a '.' delimiter after major version
        if (*end_ptr != '.') return;
        ver = end_ptr + 1; // Move past the '.'

        // Parse Minor Version
        errno = 0;
        val = std::strtol(ver, &end_ptr, 10);
        if (end_ptr == ver || errno == ERANGE || val > INT_MAX || val < INT_MIN) return;
        minor = static_cast<int>(val);

        // Expecting a '.' delimiter after minor version
        if (*end_ptr != '.') return;
        ver = end_ptr + 1; // Move past the '.'

        // Parse Patch Version
        errno = 0;
        val = std::strtol(ver, &end_ptr, 10);
        if (end_ptr == ver || errno == ERANGE || val > INT_MAX || val < INT_MIN) return;
        patch = static_cast<int>(val);
    }

    bool fota_verify::is_version_valid(const char *current_version, const char *new_version,
                                       const bool allow_same_version) {
        int cur_maj = 0, cur_min = 0, cur_pat = 0;
        int new_maj = 0, new_min = 0, new_pat = 0;

        parse_sem_ver(current_version, cur_maj, cur_min, cur_pat);
        parse_sem_ver(new_version, new_maj, new_min, new_pat);

        FOTA_LOGV(tag, "SemVer evaluation: current=%d.%d.%d | candidate=%d.%d.%d",
                  cur_maj, cur_min, cur_pat, new_maj, new_min, new_pat);

        if (new_maj > cur_maj) return true;
        if (new_maj < cur_maj) return false;

        if (new_min > cur_min) return true;
        if (new_min < cur_min) return false;

        if (new_pat > cur_pat) return true;
        if (new_pat < cur_pat) return false;

        return allow_same_version;
    }

    types::fota_result fota_verify::verify_manifest(const types::fota_manifest &manifest, const char *current_version) {
        FOTA_LOGD(tag, "Evaluating FOTA update manifest integrity...");

        if (!manifest.update_available) {
            FOTA_LOGI(tag, "Manifest check complete: No firmware updates available");
            return types::fota_result::no_update;
        }

        FOTA_LOGI(tag, "Target version offered: '%s' (Current device version: '%s')",
                  manifest.version, current_version);

        if (!is_version_valid(current_version, manifest.version, false)) {
            FOTA_LOGE(tag, "Anti-rollback check FAILED: current='%s', candidate='%s'",
                      current_version, manifest.version);
            return types::fota_result::err_expired;
        }

        if (manifest.file_size == 0) {
            FOTA_LOGE(tag, "Manifest validation FAILED: invalid image size (0 bytes)");
            return types::fota_result::err_size;
        }

        if (manifest.hash[0] == '\0') {
            FOTA_LOGE(tag, "Manifest validation FAILED: missing target image SHA-256 hash");
            return types::fota_result::err_sha256;
        }

        FOTA_LOGI(tag, "Manifest validation PASSED (Size: %u bytes, Hash: %.8s...)",
                  static_cast<unsigned>(manifest.file_size), manifest.hash);
        return types::fota_result::ok;
    }

    types::fota_result fota_verify::verify_firmware_image(const uint8_t sha256_digest[32],
                                                          const types::fota_manifest &manifest) const {
        FOTA_LOGI(tag, "Starting firmware image verification...");

        // 1. Verify SHA-256 Digest
        FOTA_LOGD(tag, "Step 1/2: Validating SHA-256 checksum against manifest hash...");
        if (crypto::crypto_engine::verify_sha256_digest(sha256_digest, manifest.hash) != 0) {
            FOTA_LOGE(tag, "Firmware SHA-256 digest validation FAILED!");
            return types::fota_result::err_sha256;
        }
        FOTA_LOGI(tag, "Step 1/2: SHA-256 checksum MATCHED successfully");

        // 2. Verify Digital Signature
        if (manifest.signature[0] != '\0') {
            FOTA_LOGD(tag, "Step 2/2: Validating digital signature (Algorithm: %s)...",
                      manifest.signature_algorithm[0] != '\0' ? manifest.signature_algorithm : "RSA/ECDSA");

            const char *pub_key = pki_.get_server_public_key();
            if (!pub_key || pub_key[0] == '\0') {
                FOTA_LOGE(tag, "Signature check required, but Server Public Key is missing from PKI store!");
                return types::fota_result::err_pubkey;
            }

            if (crypto::crypto_engine::verify_signature(sha256_digest, manifest.signature, pub_key,
                                                        manifest.signature_algorithm) != 0) {
                FOTA_LOGE(tag, "Firmware digital signature verification FAILED!");
                return types::fota_result::err_signature;
            }
            FOTA_LOGI(tag, "Step 2/2: Digital signature VALIDATED successfully");
        } else {
            FOTA_LOGW(tag, "Step 2/2: Digital signature is empty in manifest — skipping signature verification");
        }

        FOTA_LOGI(tag, "Firmware image verification PASSED completely!");
        return types::fota_result::ok;
    }
} // namespace fota::verify
