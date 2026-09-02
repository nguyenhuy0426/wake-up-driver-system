// test_alert.c — alert mapping precedence + pattern rendering.
#include <stdio.h>

#include "alert.h"
#include "dms_codec.h"

static int g_checks;
static int g_fails;

#define CHECK(cond)                                                       \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(cond)) {                                                    \
            ++g_fails;                                                    \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                 \
    } while (0)

static bool s_out_buzzer;
static bool s_out_led;

// Strong override of the weak default: captures what alert_tick drives.
void alert_output(bool buzzer_on, bool led_on)
{
    s_out_buzzer = buzzer_on;
    s_out_led = led_on;
}

static void test_fail_safe_overrides_last_known_state(void)
{
    CHECK(alert_for(DMS_STATE_OK, WD_LOST) == ALERT_TRIPLE_SLOW);
    CHECK(alert_for(DMS_STATE_CRITICAL, WD_LOST) == ALERT_TRIPLE_SLOW);
    CHECK(alert_for(DMS_STATE_ATTENTION, WD_LOST) == ALERT_TRIPLE_SLOW);
    CHECK(alert_for(0xFF, WD_LOST) == ALERT_TRIPLE_SLOW);
}

static void test_booting_is_silent(void)
{
    CHECK(alert_for(DMS_STATE_OK, WD_BOOTING) == ALERT_SILENT);
    CHECK(alert_for(DMS_STATE_CRITICAL, WD_BOOTING) == ALERT_SILENT);
}

static void test_calibrating_is_silent_not_alarming(void)
{
    CHECK(alert_for(DMS_STATE_CALIBRATING, WD_OK) == ALERT_SILENT);
}

static void test_escalating_states_map_to_escalating_patterns(void)
{
    CHECK(alert_for(DMS_STATE_OK, WD_OK) == ALERT_SILENT);
    CHECK(alert_for(DMS_STATE_ATTENTION, WD_OK) == ALERT_SINGLE);
    CHECK(alert_for(DMS_STATE_WARNING, WD_OK) == ALERT_DOUBLE);
    CHECK(alert_for(DMS_STATE_CRITICAL, WD_OK) == ALERT_CONTINUOUS);
}

static void test_fault_state_maps_to_triple_slow(void)
{
    // FAULT with a HEALTHY heartbeat: the host is reporting that monitoring
    // itself has failed. That must reach the driver, exactly like WD_LOST.
    CHECK(alert_for(DMS_STATE_FAULT, WD_OK) == ALERT_TRIPLE_SLOW);
}

static void test_unknown_state_stays_silent(void)
{
    // An undecodable state is not the same as a declared FAULT: a garbled
    // payload byte must not be able to trigger the fail-safe beep.
    CHECK(alert_for(0x42, WD_OK) == ALERT_SILENT);
    CHECK(alert_for(0x07, WD_OK) == ALERT_SILENT);
}

static void test_pattern_specs_are_distinct(void)
{
    CHECK(alert_spec(ALERT_TRIPLE_SLOW)->beep_count == 3);
    CHECK(alert_spec(ALERT_SILENT)->beep_count == 0);
    CHECK(alert_spec(ALERT_SINGLE)->beep_count == 1);
    CHECK(alert_spec(ALERT_DOUBLE)->beep_count == 2);
    CHECK(alert_spec(ALERT_CONTINUOUS)->continuous);
}

static void test_render_triple_slow_pattern(void)
{
    bool buzzer, led;
    alert_render(ALERT_TRIPLE_SLOW, 0, &buzzer, &led);
    CHECK(buzzer && led);
    alert_render(ALERT_TRIPLE_SLOW, 399, &buzzer, &led);
    CHECK(buzzer);
    alert_render(ALERT_TRIPLE_SLOW, 400, &buzzer, &led);
    CHECK(!buzzer);
    alert_render(ALERT_TRIPLE_SLOW, 1000, &buzzer, &led);
    CHECK(buzzer);      // second beep
    alert_render(ALERT_TRIPLE_SLOW, 3999, &buzzer, &led);
    CHECK(!buzzer);     // cycle gap
    alert_render(ALERT_TRIPLE_SLOW, 4000, &buzzer, &led);
    CHECK(buzzer);      // next cycle
}

static void test_render_continuous_and_silent(void)
{
    bool buzzer, led;
    alert_render(ALERT_CONTINUOUS, 123456, &buzzer, &led);
    CHECK(buzzer && led);
    alert_render(ALERT_SILENT, 123456, &buzzer, &led);
    CHECK(!buzzer && !led);
}

static void test_apply_then_tick_drives_output(void)
{
    alert_apply(ALERT_TRIPLE_SLOW);
    s_out_buzzer = s_out_led = false;
    alert_tick(100);
    CHECK(s_out_buzzer && s_out_led);

    alert_apply(ALERT_SILENT);
    s_out_buzzer = s_out_led = true;
    alert_tick(100);
    CHECK(!s_out_buzzer && !s_out_led);
}

int main(void)
{
    test_fail_safe_overrides_last_known_state();
    test_booting_is_silent();
    test_calibrating_is_silent_not_alarming();
    test_escalating_states_map_to_escalating_patterns();
    test_fault_state_maps_to_triple_slow();
    test_unknown_state_stays_silent();
    test_pattern_specs_are_distinct();
    test_render_triple_slow_pattern();
    test_render_continuous_and_silent();
    test_apply_then_tick_drives_output();

    printf("test_alert: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
