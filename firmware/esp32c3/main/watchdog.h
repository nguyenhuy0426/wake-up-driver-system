// watchdog.h — heartbeat watchdog with boot grace period (H14).
// Time is injected by the caller (now_ms), so it is host-testable.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WD_BOOTING = 0,   // no frame yet, still inside grace period
    WD_OK      = 1,
    WD_LOST    = 2,   // fail-safe condition
} wd_state_t;

// (Re)arms the watchdog from scratch.
void wd_init(uint32_t grace_ms, uint32_t timeout_ms);

// Returns to the WD_BOOTING state with the same parameters as wd_init, with a
// fresh grace period starting at now_ms (not at boot).
void wd_reset(uint32_t now_ms);

void wd_feed(uint32_t now_ms);

wd_state_t wd_check(uint32_t now_ms);

#ifdef __cplusplus
}
#endif
