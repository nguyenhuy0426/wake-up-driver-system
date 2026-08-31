// alert.h — alert pattern mapping with fail-safe precedence.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "watchdog.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ALERT_SILENT      = 0,  // OK / booting / calibrating
    ALERT_SINGLE      = 1,  // ATTENTION: soft chime
    ALERT_DOUBLE      = 2,  // WARNING: buzzer pattern
    ALERT_CONTINUOUS  = 3,  // CRITICAL: urgent alarm
    ALERT_TRIPLE_SLOW = 4,  // FAULT/fail-safe: slow triple beep
} alert_pattern_t;

typedef struct {
    uint8_t beep_count;   // beeps per cycle, 0 = never sounds
    uint16_t beep_on_ms;  // buzzer on time per beep
    uint16_t beep_off_ms; // gap between beeps inside a cycle
    uint16_t cycle_ms;    // full pattern cycle length
    bool continuous;      // buzzer held on (urgent alarm)
} alert_spec_t;

// Precedence: fail-safe (WD_LOST) overrides the last known driver state.
alert_pattern_t alert_for(uint8_t state, wd_state_t wd);

// Buzzer/LED timing table for a pattern (static, never NULL).
const alert_spec_t *alert_spec(alert_pattern_t pattern);

// Pure time-slice render of one pattern instance.
void alert_render(alert_pattern_t pattern, uint32_t now_ms,
                  bool *buzzer_on, bool *led_on);

// Stores the active pattern; takes effect on the next alert_tick().
void alert_apply(alert_pattern_t pattern);

// Renders the active pattern at now_ms and drives the outputs.
void alert_tick(uint32_t now_ms);

// Output sink. Weak no-op in alert.c; main.c overrides it with GPIO writes,
// host tests override it to capture the driven state.
void alert_output(bool buzzer_on, bool led_on);

#ifdef __cplusplus
}
#endif
