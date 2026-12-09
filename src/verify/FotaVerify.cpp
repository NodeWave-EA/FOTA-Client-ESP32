#include "FotaVerify.h"
#include "crypto/FotaCrypto.h"
#include "utils/FotaLogger.h"
#include <cstring>
#include "core/FotaVersion.h"

namespace fota::verify {
    static auto tag = "FotaVerify";

    fota_verify::fota_verify(const pki::device_pki &pki) : pki_(pki) {
    }

    bool fota_verify::is_version_valid(const char *current_version, const char *new_version,
                                       bool allow_same_version) {
        int comparison = 0;
        return fota_version_compare(new_version, current_version, &comparison) &&
               (comparison > 0 || (comparison == 0 && allow_same_version));
    }

    types::fota_result fota_verify::verify_manifest(const types::fota_manifest &manifest, const char *current_version) {
        FOTA_LOGD(tag, "Evaluating FOTA update manifest integrity...");

        if (!manifest.update_available) {
            FOTA_LOGI(tag, "Manifest check complete: No firmware updates available");
            return types::fota_result::no_update;
        }

        FOTA_LOGI(tag, "Target version offered: '%s' (Current device version: '%s')",
                  manifest.version, current_version);

        if (!is_version_valid(current_version, manifest.version, FOTA_ALLOW_SAME_VERSION_UPDATE != 0)) {
            FOTA_LOGE(tag, "Anti-rollback check FAILED: current='%s', candidate='%s'",
                      current_version, manifest.version);
            return types::fota_result::err_expired;
        }

        if (manifest.file_size == 0 || manifest.file_size > FOTA_MAX_FIRMWARE_SIZE) {
            FOTA_LOGE(tag, "Manifest validation FAILED: invalid or excessive image size");
            return types::fota_result::err_size;
        }

        if (strlen(manifest.hash) != 64 || strspn(manifest.hash, "0123456789abcdefABCDEF") != 64 || strcmp(manifest.hash_algorithm, "SHA256") != 0 ||
            strncmp(manifest.download_url, "https://", 8) != 0) {
            FOTA_LOGE(tag, "Manifest validation FAILED: invalid hash, algorithm, or HTTPS image URL");
            return types::fota_result::err_sha256;
        }

        FOTA_LOGI(tag, "Manifest validation PASSED (Size: %u bytes, Hash: %.8s...)",
                  static_cast<unsigned>(manifest.file_size), manifest.hash);
        return types::fota_result::ok;
    }

    types::fota_result fota_verify::verify_firmware_image(const uint8_t sha256_digest[32],
                                                          const types::fota_manifest &manifest, bool require_signature) const {
        FOTA_LOGI(tag, "Starting firmware image verification...");

        // 1. Verify SHA-256 Digest
        FOTA_LOGD(tag, "Step 1/2: Validating SHA-256 checksum against manifest hash...");
        if (crypto::crypto_engine::verify_sha256_digest(sha256_digest, manifest.hash) != 0) {
            FOTA_LOGE(tag, "Firmware SHA-256 digest validation FAILED!");
            return types::fota_result::err_sha256;
        }
        FOTA_LOGI(tag, "Step 1/2: SHA-256 checksum MATCHED successfully");

        // 2. Verify Digital Signature
        if (require_signature && manifest.signature[0] == '\0') return types::fota_result::err_signature;
        if (require_signature) {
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
            FOTA_LOGW(tag, "Step 2/2: Signature verification explicitly disabled");
        }

        FOTA_LOGI(tag, "Firmware image verification PASSED completely!");
        return types::fota_result::ok;
    }
} // namespace fota::verify
