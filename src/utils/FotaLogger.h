#pragma once

#include <Arduino.h>
#include <stdarg.h>

namespace fota::log {
    enum class level {
        error = 0,
        warn = 1,
        info = 2,
        debug = 3,
        verbose = 4,
        none = 5
    };

    class FotaLogger {
    public:
        static FotaLogger &instance() {
            static FotaLogger logger_instance;
            return logger_instance;
        }

        // --- Configuration Methods (NestJS Style) ---
        void set_level(level l) { current_level_ = l; }
        void enable_colors(bool enable) { use_colors_ = enable; }
        void enable_delta_time(bool enable) { show_delta_ = enable; }
        void enable_timestamps(bool enable) { show_timestamp_ = enable; }
        void set_app_name(const char *name) { app_name_ = name; }

        void log(level l, const char *tag, const char *fmt, ...);

    private:
        FotaLogger() = default;

        level current_level_ = level::verbose;
        bool use_colors_ = true;
        bool show_delta_ = true;
        bool show_timestamp_ = true;
        const char *app_name_ = "FOTA";
        uint32_t last_log_time_ = 0;
    };
} // namespace fota::log

// --- Convenient Logging Macros ---
#define FOTA_LOGE(tag, fmt, ...) ::fota::log::FotaLogger::instance().log(::fota::log::level::error,   tag, fmt, ##__VA_ARGS__)
#define FOTA_LOGW(tag, fmt, ...) ::fota::log::FotaLogger::instance().log(::fota::log::level::warn,    tag, fmt, ##__VA_ARGS__)
#define FOTA_LOGI(tag, fmt, ...) ::fota::log::FotaLogger::instance().log(::fota::log::level::info,    tag, fmt, ##__VA_ARGS__)
#define FOTA_LOGD(tag, fmt, ...) ::fota::log::FotaLogger::instance().log(::fota::log::level::debug,   tag, fmt, ##__VA_ARGS__)
#define FOTA_LOGV(tag, fmt, ...) ::fota::log::FotaLogger::instance().log(::fota::log::level::verbose, tag, fmt, ##__VA_ARGS__)
