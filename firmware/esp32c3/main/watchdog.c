// watchdog.c — heartbeat watchdog with boot grace period (H14).
// The grace period exists because the ESP32 boots long before the RPi4:
// without it the fail-safe beep would fire on every vehicle start.
#include <stdbool.h>
#include <stdint.h>

#include "watchdog.h"

static uint32_t s_grace_ms;
// Grace is measured as a DURATION from this instant, never as an absolute
// deadline: unsigned subtraction then stays correct across the ~49-day
// millisecond-counter wraparound.
static uint32_t s_grace_start_ms;
static uint32_t s_timeout_ms;
static uint32_t s_last_feed_ms;
static bool s_ever_fed;

void wd_init(uint32_t grace_ms, uint32_t timeout_ms)
{
    s_grace_ms = grace_ms;
    s_grace_start_ms = 0;  // wd_init runs at boot, so the epoch is t = 0
    s_timeout_ms = timeout_ms;
    s_last_feed_ms = 0;
    s_ever_fed = false;
}

void wd_reset(uint32_t now_ms)
{
    s_grace_start_ms = now_ms;
    s_last_feed_ms = 0;
    s_ever_fed = false;
}

void wd_feed(uint32_t now_ms)
{
    s_last_feed_ms = now_ms;
    s_ever_fed = true;
}

wd_state_t wd_check(uint32_t now_ms)
{
    if (!s_ever_fed) {
        if (now_ms - s_grace_start_ms < s_grace_ms) {
            return WD_BOOTING;
        }
        return WD_LOST;
    }
    return (now_ms - s_last_feed_ms > s_timeout_ms) ? WD_LOST : WD_OK;
}
