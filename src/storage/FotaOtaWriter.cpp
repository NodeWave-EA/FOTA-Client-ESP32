#include "FotaOtaWriter.h"
#include "utils/FotaLogger.h"
#include <esp_err.h>

namespace fota::storage {
    static auto tag = "OtaWriter";

    ota_writer::~ota_writer() {
        if (is_writing_) {
            FOTA_LOGW(tag, "Destructor invoked while write operation was in progress — aborting OTA write");
            abort();
        }
    }

    bool ota_writer::begin(const size_t image_size) {
        if (is_writing_ || image_size == 0) return false;
        FOTA_LOGI(tag, "Initializing flash memory partition for OTA update...");

        update_part_ = esp_ota_get_next_update_partition(nullptr);
        if (!update_part_) {
            FOTA_LOGE(tag, "Failed to locate an available target OTA partition in table!");
            return false;
        }

        FOTA_LOGI(
            tag, "Target partition selected: label='%s', subtype=0x%02x, address=0x%08x, capacity=%u bytes (%u KB)",
            update_part_->label,
            update_part_->subtype,
            static_cast<unsigned>(update_part_->address),
            static_cast<unsigned>(update_part_->size),
            static_cast<unsigned>(update_part_->size / 1024));

        if (image_size > update_part_->size) {
            FOTA_LOGE(tag, "Incoming firmware image size (%u bytes) exceeds target partition capacity (%u bytes)!",
                      static_cast<unsigned>(image_size),
                      static_cast<unsigned>(update_part_->size));
            return false;
        }

        if (const esp_err_t err = esp_ota_begin(update_part_, image_size, &handle_); err != ESP_OK) {
            FOTA_LOGE(tag, "esp_ota_begin failed with error code: 0x%x (%s)", err, esp_err_to_name(err));
            return false;
        }

        is_writing_ = true;
        written_bytes_ = 0;
        total_size_ = image_size;

        FOTA_LOGI(tag, "Flash partition erased and prepared. Handle ID: %d. Ready for payload streaming", handle_);
        return true;
    }

    bool ota_writer::write(const uint8_t *data, const size_t len) {
        if (!is_writing_ || !data || len > total_size_ - written_bytes_) {
            FOTA_LOGE(tag, "Flash write attempted while OTA writer is inactive!");
            return false;
        }

        if (const esp_err_t err = esp_ota_write(handle_, data, len); err != ESP_OK) {
            FOTA_LOGE(tag, "esp_ota_write failed at byte offset %u with error: 0x%x (%s)",
                      static_cast<unsigned>(written_bytes_), err, esp_err_to_name(err));
            return false;
        }

        written_bytes_ += len;

        if (total_size_ > 0) {
            const auto progress = static_cast<uint8_t>((written_bytes_ * 100) / total_size_);
            FOTA_LOGV(tag, "Flash write chunk: %u bytes | Written: %u/%u bytes (%u%%)",
                      static_cast<unsigned>(len),
                      static_cast<unsigned>(written_bytes_),
                      static_cast<unsigned>(total_size_),
                      progress);
        } else {
            FOTA_LOGV(tag, "Flash write chunk: %u bytes | Total written: %u bytes",
                      static_cast<unsigned>(len),
                      static_cast<unsigned>(written_bytes_));
        }

        return true;
    }

    bool ota_writer::end() {
        if (!is_writing_ || written_bytes_ != total_size_) {
            FOTA_LOGE(tag, "Finalize end attempted while OTA writer is inactive!");
            return false;
        }

        is_writing_ = false;

        FOTA_LOGI(tag, "Finalizing OTA flash handle (%u total bytes written)...",
                  static_cast<unsigned>(written_bytes_));

        esp_err_t err = esp_ota_end(handle_);
        if (err != ESP_OK) {
            FOTA_LOGE(tag, "esp_ota_end failed — image header or integrity check failed with error: 0x%x (%s)",
                      err, esp_err_to_name(err));
            return false;
        }

        FOTA_LOGI(tag, "Image header validated. Updating boot partition to: '%s'...", update_part_->label);

        err = esp_ota_set_boot_partition(update_part_);
        if (err != ESP_OK) {
            FOTA_LOGE(tag, "esp_ota_set_boot_partition failed with error: 0x%x (%s)", err, esp_err_to_name(err));
            return false;
        }

        FOTA_LOGI(tag, "OTA update successfully committed! Next reboot will boot partition: '%s'", update_part_->label);
        return true;
    }

    void ota_writer::abort() {
        if (is_writing_) {
            esp_ota_abort(handle_);
            is_writing_ = false;
            FOTA_LOGW(tag, "OTA flash write operation ABORTED and handle closed");
        }
    }
} // namespace fota::storage
