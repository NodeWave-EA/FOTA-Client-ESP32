#pragma once

#include <Arduino.h>
#include "config/FotaConfig.h"
#include <cstdarg>

namespace fota::log {
    enum class level {
        error = 0,
        warn = 1,
        info = 2,
        debug = 3,
        verbose = 4,
        none = 5
    };

    class fota_logger {
    public:
        static fota_logger &instance() {
            static fota_logger logger_instance;
            return logger_instance;
        }

        // --- Configuration Methods ---
        void set_level(const level l) { current_level_ = l; }
        void enable_colors(const bool enable) { use_colors_ = enable; }
        void enable_delta_time(const bool enable) { show_delta_ = enable; }
        void enable_timestamps(const bool enable) { show_timestamp_ = enable; }
        void set_app_name(const char *name) { app_name_ = name; }

        void log(level l, const char *tag, const char *fmt, ...);

    private:
        fota_logger() = default;

        level current_level_ = static_cast<level>(FOTA_LOG_LEVEL);
        bool use_colors_ = true;
        bool show_delta_ = true;
        bool show_timestamp_ = true;
        const char *app_name_ = "FOTA";
        uint32_t last_log_time_ = 0;
    };
} // namespace fota::log

// Compile out disabled messages, including their format strings and arguments.
#if FOTA_LOG_LEVEL != 5 && FOTA_LOG_LEVEL >= 0
#define FOTA_LOGE(tag, fmt, ...) ::fota::log::fota_logger::instance().log(::fota::log::level::error, tag, fmt, ##__VA_ARGS__)
#else
#define FOTA_LOGE(...) ((void)0)
#endif
#if FOTA_LOG_LEVEL != 5 && FOTA_LOG_LEVEL >= 1
#define FOTA_LOGW(tag, fmt, ...) ::fota::log::fota_logger::instance().log(::fota::log::level::warn, tag, fmt, ##__VA_ARGS__)
#else
#define FOTA_LOGW(...) ((void)0)
#endif
#if FOTA_LOG_LEVEL != 5 && FOTA_LOG_LEVEL >= 2
#define FOTA_LOGI(tag, fmt, ...) ::fota::log::fota_logger::instance().log(::fota::log::level::info, tag, fmt, ##__VA_ARGS__)
#else
#define FOTA_LOGI(...) ((void)0)
#endif
#if FOTA_LOG_LEVEL != 5 && FOTA_LOG_LEVEL >= 3
#define FOTA_LOGD(tag, fmt, ...) ::fota::log::fota_logger::instance().log(::fota::log::level::debug, tag, fmt, ##__VA_ARGS__)
#else
#define FOTA_LOGD(...) ((void)0)
#endif
#if FOTA_LOG_LEVEL != 5 && FOTA_LOG_LEVEL >= 4
#define FOTA_LOGV(tag, fmt, ...) ::fota::log::fota_logger::instance().log(::fota::log::level::verbose, tag, fmt, ##__VA_ARGS__)
#else
#define FOTA_LOGV(...) ((void)0)
#endif
