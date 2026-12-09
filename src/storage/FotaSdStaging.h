#pragma once

#include "config/FotaConfig.h"
#if FOTA_USE_SD_TEMP
#include <FS.h>
#include <SD.h>
#include <functional>
#include "net/FotaHttpClient.h"
#include "storage/FotaOtaWriter.h"

namespace fota::storage {
    using progress_fn = std::function<void(size_t written, size_t total)>;

    /**
     * @brief Manages persistent firmware download staging on SD card with HTTP Range resume support.
     */
    class sd_staging {
    public:
        explicit sd_staging(fs::FS &filesystem = SD, const char *filepath = FOTA_SD_TEMP_PATH);

        /**
         * @brief Returns current byte size of partially downloaded firmware file on SD card.
         */
        [[nodiscard]] size_t get_staged_size() const;

        /**
         * @brief Deletes pending firmware staging binary on SD card.
         */
        [[nodiscard]] bool clear_staged_file() const;

        /**
         * @brief Streams firmware payload from HTTP into SD staging file with range resume support.
         */
        bool download_to_sd(net::fota_http_client &client, const char *url, size_t expected_total_size,
                            const progress_fn &on_progress = nullptr) const;

        /**
         * @brief Computes SHA-256 digest over the complete staged SD binary file.
         */
        bool compute_sha256(uint8_t out_hash[32], const progress_fn &on_progress = nullptr) const;

        /**
         * @brief Flashes completed SD card firmware binary directly into internal ESP32 OTA partition.
         */
        bool flash_staged_to_ota(ota_writer &writer, const progress_fn &on_progress = nullptr) const;

    private:
        fs::FS &fs_;
        const char *filepath_;
    };
} // namespace fota::storage

#endif
