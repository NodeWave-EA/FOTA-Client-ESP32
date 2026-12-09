#pragma once

#include "types/FotaTypes.h"
#include "pki/DevicePKI.h"

namespace fota::verify {
    /**
     * @brief Handles anti-rollback verification, image header integrity, hash matching, and digital signatures.
     */
    class fota_verify {
    public:
        explicit fota_verify(const pki::device_pki &pki);

        /**
         * @brief Parses dynamic version strings (e.g. "v1.2.3") to compare image order.
         * @return true if newVersion > currentVersion (or permitted equal), false if rollback detected.
         */
        static bool is_version_valid(const char *current_version, const char *new_version,
                                     bool allow_same_version = false);

        /**
         * @brief Evaluates complete manifest validity prior to downloading binary.
         */
        static types::fota_result verify_manifest(const types::fota_manifest &manifest, const char *current_version);

        /**
         * @brief Verifies SHA-256 digest and digital signature against configured PKI.
         */
        types::fota_result verify_firmware_image(const uint8_t sha256_digest[32],
                                                 const types::fota_manifest &manifest, bool require_signature = FOTA_VERIFY_SIGNATURE) const;

    private:
        const pki::device_pki &pki_;
    };
} // namespace fota::verify
