// boot.c — xem boot.h.
#include "boot.h"

boot_action_t boot_decide(bool init_ok, uint8_t attempts_done,
                          uint8_t max_attempts)
{
    if (init_ok) {
        return BOOT_ACTION_RUN;
    }
    return (attempts_done >= max_attempts) ? BOOT_ACTION_FAULT
                                           : BOOT_ACTION_RETRY;
}

uint32_t boot_backoff_ms(uint8_t attempts_done, uint32_t base_ms,
                         uint32_t max_ms)
{
    if (attempts_done == 0) {
        return 0;
    }
    uint32_t ms = base_ms;
    for (uint8_t i = 1; i < attempts_done; ++i) {
        if (ms >= max_ms || ms > (max_ms / 2U)) {
            return max_ms;
        }
        ms *= 2U;
    }
    return ms > max_ms ? max_ms : ms;
}

alert_pattern_t boot_fault_pattern(void)
{
    return ALERT_TRIPLE_SLOW;
}
