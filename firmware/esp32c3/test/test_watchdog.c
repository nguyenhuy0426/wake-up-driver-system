// test_watchdog.c — heartbeat watchdog grace-period logic (H14).
#include <stdio.h>

#include "watchdog.h"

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

// Plan Task 4.2 test set.
static void test_no_alarm_during_boot_grace_period(void)
{
    wd_init(5000, 1000);
    CHECK(wd_check(3000) == WD_BOOTING);
    CHECK(wd_check(0) == WD_BOOTING);
    CHECK(wd_check(4999) == WD_BOOTING);
}

static void test_alarms_after_grace_when_no_frame_ever_arrives(void)
{
    wd_init(5000, 1000);
    CHECK(wd_check(6500) == WD_LOST);
    CHECK(wd_check(5000) == WD_LOST); // grace boundary is inclusive-exit
}

static void test_healthy_while_frames_keep_arriving(void)
{
    wd_init(5000, 1000);
    wd_feed(6000);
    CHECK(wd_check(6500) == WD_OK);
    CHECK(wd_check(7000) == WD_OK); // exactly timeout: still OK
}

static void test_alarms_when_frames_stop_after_being_healthy(void)
{
    wd_init(5000, 1000);
    wd_feed(6000);
    CHECK(wd_check(7001) == WD_LOST);
    CHECK(wd_check(7500) == WD_LOST);
}

static void test_recovers_when_frames_resume(void)
{
    wd_init(5000, 1000);
    wd_feed(6000);
    CHECK(wd_check(7500) == WD_LOST);
    wd_feed(8000);
    CHECK(wd_check(8500) == WD_OK);
}

static void test_reset_rearms_grace_from_the_reset_instant(void)
{
    // A mid-drive reset must re-arm the grace window from NOW, not from boot.
    // The old contract re-tested an absolute t < grace_ms, so a reset after
    // the grace window had already elapsed went straight to WD_LOST.
    wd_init(5000, 1000);
    wd_feed(6000);
    CHECK(wd_check(6500) == WD_OK);
    wd_reset(6500);
    CHECK(wd_check(6500) == WD_BOOTING);
    CHECK(wd_check(11499) == WD_BOOTING);  // 6500 + 5000 - 1
    CHECK(wd_check(11500) == WD_LOST);     // grace spent, nothing ever heard
}

static void test_grace_survives_millisecond_counter_wraparound(void)
{
    // esp_timer ms wraps every ~49 days. Grace must stay a duration, never an
    // absolute deadline, or a wrap mid-grace flips WD_BOOTING to WD_LOST.
    const uint32_t near_wrap = 0xFFFFF000U;
    wd_init(5000, 1000);
    wd_reset(near_wrap);
    CHECK(wd_check(near_wrap) == WD_BOOTING);
    CHECK(wd_check(near_wrap + 4999U) == WD_BOOTING);  // wraps past 0
    CHECK(wd_check(near_wrap + 5000U) == WD_LOST);
}

static void test_time_source_is_injected(void)
{
    // No real clock anywhere: same check with same now_ms is idempotent.
    wd_init(5000, 1000);
    wd_feed(100000);
    CHECK(wd_check(100000) == WD_OK);
    CHECK(wd_check(100000) == WD_OK);
}

int main(void)
{
    test_no_alarm_during_boot_grace_period();
    test_alarms_after_grace_when_no_frame_ever_arrives();
    test_healthy_while_frames_keep_arriving();
    test_alarms_when_frames_stop_after_being_healthy();
    test_recovers_when_frames_resume();
    test_reset_rearms_grace_from_the_reset_instant();
    test_grace_survives_millisecond_counter_wraparound();
    test_time_source_is_injected();

    printf("test_watchdog: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
