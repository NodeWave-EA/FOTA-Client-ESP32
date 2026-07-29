#include "FotaLogger.h"
#include <cstdio>
#include <cstdarg>
#include <Arduino.h>

namespace fota::log {
    // --- Safe Scoped Color Palette Constants ---
    constexpr auto color_reset = "\033[0m";
    constexpr auto color_bold = "\033[1m";
    constexpr auto color_dim = "\033[2m";

    constexpr auto color_green = "\033[32m";
    constexpr auto color_yellow = "\033[33m";
    constexpr auto color_red = "\033[31m";
    constexpr auto color_cyan = "\033[36m";
    constexpr auto color_magenta = "\033[35m";
    constexpr auto color_gray = "\033[90m";

    void fota_logger::log(const level l, const char *tag, const char *fmt, ...) {
        // Drop message if level::none is set OR if requested level exceeds threshold (higher enum int = lower priority)
        if (current_level_ == level::none || static_cast<int>(l) > static_cast<int>(current_level_)) {
            return;
        }

        const uint32_t now = millis();
        const uint32_t delta = now - last_log_time_;
        last_log_time_ = now;

        // Select Level Label & Color
        auto level_str = "LOG  ";
        auto level_color = color_green;

        switch (l) {
            case level::error:
                level_str = "ERROR";
                level_color = color_red;
                break;
            case level::warn:
                level_str = "WARN ";
                level_color = color_yellow;
                break;
            case level::info:
                level_str = "LOG  ";
                level_color = color_green;
                break;
            case level::debug:
                level_str = "DEBUG";
                level_color = color_cyan;
                break;
            case level::verbose:
                level_str = "VERB ";
                level_color = color_magenta;
                break;
            default: break;
        }

        // Format Message Body
        char msg_buf[256];
        va_list args;
        va_start(args, fmt);
        vsnprintf(msg_buf, sizeof(msg_buf), fmt, args);
        va_end(args);

        // Calculate Timestamps (HH:MM:SS.mmm)
        const uint32_t seconds = now / 1000;
        const uint32_t ms = now % 1000;
        const uint32_t hh = (seconds / 3600) % 24;
        const uint32_t mm = (seconds / 60) % 60;
        const uint32_t ss = seconds % 60;

        // Construct & Print Output Line
        if (use_colors_) {
            // App tag
            Serial.printf("%s[%s]%s ", color_green, app_name_, color_reset);

            // Uptime marker
            Serial.printf("%s%-5lu -%s ", color_gray, static_cast<unsigned long>(now % 100000), color_reset);

            // Timestamp (HH:MM:SS.mmm)
            if (show_timestamp_) {
                Serial.printf("%s%02lu:%02lu:%02lu.%03lu%s  ", color_gray,
                              static_cast<unsigned long>(hh), static_cast<unsigned long>(mm),
                              static_cast<unsigned long>(ss), static_cast<unsigned long>(ms), color_reset);
            }

            // Level String
            Serial.printf("%s%s%s%s ", color_bold, level_color, level_str, color_reset);

            // Sub-system Tag
            if (tag && tag[0] != '\0') {
                Serial.printf("%s[%s]%s ", color_yellow, tag, color_reset);
            }

            // Message text
            Serial.printf("%s%s%s", level_color, msg_buf, color_reset);

            // Delta Time (+12ms)
            if (show_delta_) {
                Serial.printf(" %s+%lums%s", color_yellow, static_cast<unsigned long>(delta), color_reset);
            }
        } else {
            // Plain Text Mode
            Serial.printf("[%s] %-5lu - ", app_name_, static_cast<unsigned long>(now % 100000));
            if (show_timestamp_) {
                Serial.printf("%02lu:%02lu:%02lu.%03lu  ",
                              static_cast<unsigned long>(hh), static_cast<unsigned long>(mm),
                              static_cast<unsigned long>(ss), static_cast<unsigned long>(ms));
            }
            Serial.printf("%s ", level_str);
            if (tag && tag[0] != '\0') {
                Serial.printf("[%s] ", tag);
            }
            Serial.print(msg_buf);
            if (show_delta_) {
                Serial.printf(" +%lums", static_cast<unsigned long>(delta));
            }
        }

        Serial.println();
    }
} // namespace fota::log
