#pragma once

#include <cstdint>

namespace fota::watchdog {
    class health_watchdog {
    public:
        /**
         * @brief Initializes the health watchdog, checking if the current partition is pending verification.
         */
        void init();

        /**
         * @brief Marks the running firmware partition as valid, cancelling automatic rollback.
         */
        void mark_healthy();

        /**
         * @brief Periodic check tick. Triggers automatic rollback if the health timeout expires.
         */
        void tick() const;

        [[nodiscard]] bool is_pending() const { return pending_; }

    private:
        bool pending_{false};
        uint32_t deadline_ms_{0};
    };
} // namespace fota::watchdog
