// test_boot.c — DMS-13: lỗi khởi tạo KHÔNG được biến ESP32 thành cục gạch im.
#include <stdio.h>

#include "alert.h"
#include "boot.h"

static int g_checks;
static int g_fails;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_fails;                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                   \
    } while (0)

// Bản ghi đè yếu: test này không chạy alert_tick, nhưng alert.c cần symbol.
void alert_output(bool buzzer_on, bool led_on)
{
    (void)buzzer_on;
    (void)led_on;
}

static void test_successful_init_runs(void)
{
    CHECK(boot_decide(true, 0, DMS_BOOT_MAX_ATTEMPTS) == BOOT_ACTION_RUN);
    CHECK(boot_decide(true, 4, DMS_BOOT_MAX_ATTEMPTS) == BOOT_ACTION_RUN);
}

static void test_transient_failure_retries(void)
{
    CHECK(boot_decide(false, 1, DMS_BOOT_MAX_ATTEMPTS) == BOOT_ACTION_RETRY);
    CHECK(boot_decide(false, DMS_BOOT_MAX_ATTEMPTS - 1, DMS_BOOT_MAX_ATTEMPTS)
          == BOOT_ACTION_RETRY);
}

// Điểm cốt lõi của DMS-13: hết lượt thử thì phải sang FAULT, không phải
// return khỏi app_main. app_main trả về là xoá task cuối cùng còn sống —
// còi im, đèn tắt, và không còn ai gọi wd_check để 120 s ân hạn có ý nghĩa.
static void test_exhausted_retries_end_in_fault_not_silence(void)
{
    CHECK(boot_decide(false, DMS_BOOT_MAX_ATTEMPTS, DMS_BOOT_MAX_ATTEMPTS)
          == BOOT_ACTION_FAULT);
    CHECK(boot_decide(false, DMS_BOOT_MAX_ATTEMPTS + 1, DMS_BOOT_MAX_ATTEMPTS)
          == BOOT_ACTION_FAULT);
}

static void test_the_fault_path_is_audible(void)
{
    const alert_pattern_t p = boot_fault_pattern();
    CHECK(p != ALERT_SILENT);
    const alert_spec_t *s = alert_spec(p);
    CHECK(s->beep_count > 0 || s->continuous);
}

static void test_backoff_grows_and_is_capped(void)
{
    CHECK(boot_backoff_ms(1, 100, 1600) == 100);
    CHECK(boot_backoff_ms(2, 100, 1600) == 200);
    CHECK(boot_backoff_ms(3, 100, 1600) == 400);
    CHECK(boot_backoff_ms(4, 100, 1600) == 800);
    CHECK(boot_backoff_ms(5, 100, 1600) == 1600);
    // Trần là trần: không được tràn thành chờ vô hạn.
    CHECK(boot_backoff_ms(6, 100, 1600) == 1600);
    CHECK(boot_backoff_ms(64, 100, 1600) == 1600);
    CHECK(boot_backoff_ms(255, 100, 1600) == 1600);
}

static void test_zero_attempts_is_still_a_first_try(void)
{
    // attempts_done = 0 nghĩa là chưa thử lần nào; không được chờ trước lần đầu.
    CHECK(boot_backoff_ms(0, 100, 1600) == 0);
}

int main(void)
{
    test_successful_init_runs();
    test_transient_failure_retries();
    test_exhausted_retries_end_in_fault_not_silence();
    test_the_fault_path_is_audible();
    test_backoff_grows_and_is_capped();
    test_zero_attempts_is_still_a_first_try();
    printf("test_boot: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
