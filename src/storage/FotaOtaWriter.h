#pragma once

#include <cstdint>
#include <esp_ota_ops.h>

namespace fota::storage {
    class ota_writer {
    public:
        ota_writer() = default;

        ~ota_writer();
        ota_writer(const ota_writer &) = delete;
        ota_writer &operator=(const ota_writer &) = delete;

        bool begin(size_t image_size);

        bool write(const uint8_t *data, size_t len);

        bool end();

        void abort();

        [[nodiscard]] size_t get_written_bytes() const { return written_bytes_; }

    private:
        esp_ota_handle_t handle_{0};
        const esp_partition_t *update_part_{nullptr};
        bool is_writing_{false};
        size_t written_bytes_{0};
        size_t total_size_{0};
    };
} // namespace fota::storage
