#include "FotaLogger.h"

namespace fota::log {
    // --- ANSI Escape Sequences for Color Palette ---
#define COLOR_RESET   "\033[0m"
#define COLOR_BOLD    "\033[1m"
#define COLOR_DIM     "\033[2m"

    // NestJS Color Palette
#define COLOR_GREEN   "\033[32m"
#define COLOR_YELLOW  "\033[33m"
#define COLOR_RED     "\033[31m"
#define COLOR_CYAN    "\033[36m"
#define COLOR_MAGENTA "\033[35m"
#define COLOR_GRAY    "\033[90m"

    void FotaLogger::log(const level l, const char *tag, const char *fmt, ...) {
        // 1. Filter out logs lower than the configured threshold
        if (l > current_level_ || current_level_ == level::none) {
            return;
        }

        const uint32_t now = millis();
        const uint32_t delta = now - last_log_time_;
        last_log_time_ = now;

        // 2. Select Level Label & Color
        auto level_str = "LOG  ";
        auto level_color = COLOR_GREEN;

        switch (l) {
            case level::error:
                level_str = "ERROR";
                level_color = COLOR_RED;
                break;
            case level::warn:
                level_str = "WARN ";
                level_color = COLOR_YELLOW;
                break;
            case level::info:
                level_str = "LOG  ";
                level_color = COLOR_GREEN;
                break;
            case level::debug:
                level_str = "DEBUG";
                level_color = COLOR_CYAN;
                break;
            case level::verbose:
                level_str = "VERB ";
                level_color = COLOR_MAGENTA;
                break;
            default: break;
        }

        // 3. Format Message Body
        char msg_buf[256];
        va_list args;
        va_start(args, fmt);
        vsnprintf(msg_buf, sizeof(msg_buf), fmt, args);
        va_end(args);

        // 4. Calculate Timestamps (HH:MM:SS.mmm)
        const uint32_t seconds = now / 1000;
        const uint32_t ms = now % 1000;
        const uint32_t hh = (seconds / 3600) % 24;
        const uint32_t mm = (seconds / 60) % 60;
        const uint32_t ss = seconds % 60;

        // 5. Construct & Print NestJS-style Output Line
        if (use_colors_) {
            // [FOTA] in Green
            Serial.printf("%s[%s]%s ", COLOR_GREEN, app_name_, COLOR_RESET);

            // PID/Uptime in Gray
            Serial.printf("%s%-5lu -%s ", COLOR_GRAY, now % 100000, COLOR_RESET);

            // Timestamp in Dim Gray
            if (show_timestamp_) {
                Serial.printf("%s%02lu:%02lu:%02lu.%03lu%s  ", COLOR_GRAY, hh, mm, ss, ms, COLOR_RESET);
            }

            // Level String (Colored)
            Serial.printf("%s%s%s%s ", COLOR_BOLD, level_color, level_str, COLOR_RESET);

            // Context Tag [FotaClient] in Yellow
            if (tag && tag[0] != '\0') {
                Serial.printf("%s[%s]%s ", COLOR_YELLOW, tag, COLOR_RESET);
            }

            // Main Message text
            Serial.printf("%s%s%s", level_color, msg_buf, COLOR_RESET);

            // Delta Time (+12ms) in Yellow
            if (show_delta_) {
                Serial.printf(" %s+%lums%s", COLOR_YELLOW, delta, COLOR_RESET);
            }
        } else {
            // Plain Text Mode (No ANSI codes)
            Serial.printf("[%s] %-5lu - ", app_name_, now % 100000);
            if (show_timestamp_) {
                Serial.printf("%02lu:%02lu:%02lu.%03lu  ", hh, mm, ss, ms);
            }
            Serial.printf("%s ", level_str);
            if (tag && tag[0] != '\0') {
                Serial.printf("[%s] ", tag);
            }
            Serial.print(msg_buf);
            if (show_delta_) {
                Serial.printf(" +%lums", delta);
            }
        }

        Serial.println();
    }
} // namespace fota::log
