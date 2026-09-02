// alert.c — alert pattern mapping with fail-safe precedence (plan 2997-3038).
// Platform-independent: compiles on host for tests. ESP logging is hidden
// behind DMS_LOGI(); GPIO driving goes through the weak alert_output() hook.
#include "alert.h"
#include "dms_codec.h"

#ifdef DMS_HOST_TEST
#include <stdio.h>
#define DMS_LOGI(fmt, ...) printf("dms_alert: " fmt "\n", ##__VA_ARGS__)
#else
#include "esp_log.h"
#define DMS_LOGI(fmt, ...) ESP_LOGI(TAG, fmt, ##__VA_ARGS__)
#endif

#ifdef DMS_HOST_TEST
#define TAG "dms_alert"
#else
static const char *TAG = "dms_alert";
#endif

static alert_pattern_t s_current = ALERT_SILENT;

__attribute__((weak)) void alert_output(bool buzzer_on, bool led_on)
{
    (void)buzzer_on;
    (void)led_on;
}

alert_pattern_t alert_for(uint8_t state, wd_state_t wd)
{
    // WD_LOST is the fail-safe condition: it beats every state, even OK.
    if (wd == WD_LOST) {
        return ALERT_TRIPLE_SLOW;
    }
    if (wd == WD_BOOTING) {
        return ALERT_SILENT;
    }
    switch (state) {
    case DMS_STATE_OK:
        return ALERT_SILENT;
    case DMS_STATE_ATTENTION:
        return ALERT_SINGLE;
    case DMS_STATE_WARNING:
        return ALERT_DOUBLE;
    case DMS_STATE_CRITICAL:
        return ALERT_CONTINUOUS;
    case DMS_STATE_FAULT:
        // Host reports that monitoring itself is broken (camera blind, face
        // lost past the fault timeout). Same fail-safe signal as a lost
        // heartbeat: the driver must know nothing is watching them.
        return ALERT_TRIPLE_SLOW;
    default: // calibrating or unknown payload state: stay quiet, not alarming
        return ALERT_SILENT;
    }
}

const alert_spec_t *alert_spec(alert_pattern_t pattern)
{
    static const alert_spec_t specs[5] = {
        [ALERT_SILENT]      = {0, 0, 0, 0, false},
        [ALERT_SINGLE]      = {1, 200, 800, 2000, false},   // soft chime
        [ALERT_DOUBLE]      = {2, 200, 200, 2000, false},   // buzzer pattern
        [ALERT_CONTINUOUS]  = {0, 0, 0, 0, true},           // urgent alarm
        [ALERT_TRIPLE_SLOW] = {3, 400, 600, 4000, false},   // slow triple beep
    };
    if (pattern < ALERT_SILENT || pattern > ALERT_TRIPLE_SLOW) {
        return &specs[ALERT_SILENT];
    }
    return &specs[pattern];
}

void alert_render(alert_pattern_t pattern, uint32_t now_ms,
                  bool *buzzer_on, bool *led_on)
{
    const alert_spec_t *s = alert_spec(pattern);
    bool buzzer = false;
    if (s->continuous) {
        buzzer = true;
    } else if (s->beep_count > 0 && s->cycle_ms > 0) {
        uint32_t pos = now_ms % s->cycle_ms;
        uint32_t unit = (uint32_t)s->beep_on_ms + (uint32_t)s->beep_off_ms;
        if (unit > 0 && pos < (uint32_t)s->beep_count * unit) {
            buzzer = (pos % unit) < s->beep_on_ms;
        }
    }
    *buzzer_on = buzzer;
    *led_on = buzzer || (pattern == ALERT_CONTINUOUS);
}

void alert_apply(alert_pattern_t pattern)
{
    if (s_current != pattern) {
        DMS_LOGI("pattern %d -> %d", (int)s_current, (int)pattern);
        s_current = pattern;
    }
}

void alert_tick(uint32_t now_ms)
{
    bool buzzer = false;
    bool led = false;
    alert_render(s_current, now_ms, &buzzer, &led);
    alert_output(buzzer, led);
}
