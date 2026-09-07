// main.c — DMS actuator: TWAI RX -> decode -> watchdog -> alerts.
#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "alert.h"
#include "boot.h"
#include "can_rx.h"
#include "dms_codec.h"
#include "rx_gate.h"
#include "watchdog.h"

// Default wiring; adjust per the harness build (plan Task 3.2).
#define DMS_TWAI_TX_GPIO  GPIO_NUM_4
#define DMS_TWAI_RX_GPIO  GPIO_NUM_5
#define DMS_BUZZER_GPIO   GPIO_NUM_6
#define DMS_LED_GPIO      GPIO_NUM_7

// H14: the ESP32 is up in well under a second; the RPi4 has to finish an
// AOSP cold boot before dmsd emits its first heartbeat. 5 s was far short
// of that, so every vehicle start began with a spurious fail-safe beep.
// 120 s is deliberately generous: over-waiting costs one silent boot,
// under-waiting trains the driver to ignore the alarm.
#define DMS_WD_GRACE_MS   120000U
#define DMS_WD_TIMEOUT_MS 1000U
#define DMS_LOOP_TICK_MS  50U

static const char *TAG = "dms";
static uint32_t s_decode_fail_cnt;
static uint32_t s_reject_cnt;
static rx_gate_t s_gate;

// Strong override of the weak default in alert.c.
void alert_output(bool buzzer_on, bool led_on)
{
    gpio_set_level(DMS_BUZZER_GPIO, buzzer_on ? 1 : 0);
    gpio_set_level(DMS_LED_GPIO, led_on ? 1 : 0);
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void handle_frame(const dms_can_frame_t *frame, dms_payload_t *last,
                         bool *have_payload)
{
    dms_payload_t p;
    if (frame->len != DMS_PAYLOAD_LEN) {
        ++s_decode_fail_cnt;
        ESP_LOGW(TAG, "bad DLC %u from 0x%08lx (total fails %lu)",
                 (unsigned)frame->len, (unsigned long)frame->id,
                 (unsigned long)s_decode_fail_cnt);
        return;
    }
    if (!dms_decode(frame->data, frame->id, &p)) {
        ++s_decode_fail_cnt;
        ESP_LOGW(TAG, "decode failed id=0x%08lx seq=%u (total fails %lu)",
                 (unsigned long)frame->id, (unsigned)frame->data[3],
                 (unsigned long)s_decode_fail_cnt);
        return;
    }

    // CRC chỉ chứng minh khung không hỏng trên đường truyền, không chứng minh
    // nó đến từ dmsd hay nội dung có nghĩa. Cho ăn watchdog trước khi kiểm tra
    // nghĩa là bất kỳ ai ghi được lên bus cũng giữ được ESP32 ở WD_OK.
    const uint32_t now = now_ms();
    const rx_verdict_t v = rx_gate_check(&s_gate, frame->id, &p, now);
    if (v != RX_ACCEPT) {
        ++s_reject_cnt;
        ESP_LOGW(TAG, "untrusted frame rejected (%s) id=0x%08lx seq=%u "
                      "state=%u (total %lu)",
                 rx_verdict_name(v), (unsigned long)frame->id,
                 (unsigned)p.seq, (unsigned)p.state,
                 (unsigned long)s_reject_cnt);
        return;
    }

    wd_feed(now);
    *last = p;
    *have_payload = true;
}

// A silent drop counter is a counter nobody reads; surface each change once.
static void report_rx_drops(void)
{
    static uint32_t s_reported;
    uint32_t drops = can_rx_drop_count();
    if (drops != s_reported) {
        ESP_LOGW(TAG, "CAN RX queue full: %lu frames dropped in total",
                 (unsigned long)drops);
        s_reported = drops;
    }
}

static void dms_task(void *arg)
{
    (void)arg;
    dms_can_frame_t frame;
    dms_payload_t last = { .state = DMS_STATE_OK };
    bool have_payload = false;

    for (;;) {
        if (can_rx_get_frame(&frame, DMS_LOOP_TICK_MS)) {
            handle_frame(&frame, &last, &have_payload);
        }
        report_rx_drops();
        uint32_t now = now_ms();
        wd_state_t wd = wd_check(now);
        if (wd == WD_LOST) {
            have_payload = false; // fail-safe: no trusted driver state
        }
        uint8_t state = have_payload ? last.state : (uint8_t)DMS_STATE_OK;
        alert_apply(alert_for(state, wd));
        alert_tick(now);
    }
}

// Một lượt khởi tạo. Dọn sạch tài nguyên trước khi báo hỏng: lần thử sau
// không cài lại được node TWAI nếu lần này còn giữ nó.
static bool try_start(void)
{
    QueueHandle_t rx_queue;
    esp_err_t err = can_rx_init(DMS_TWAI_TX_GPIO, DMS_TWAI_RX_GPIO, &rx_queue);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "can_rx_init failed: %s", esp_err_to_name(err));
        return false;
    }
    if (xTaskCreate(dms_task, "dms_main", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "failed to create dms_main task");
        can_rx_stop();
        return false;
    }
    return true;
}

// Đường cảnh báo ĐỘC LẬP khi actuator tự chẩn đoán là hỏng. Không đi qua
// watchdog: 120 s ân hạn là để chờ RPi4 boot xong, còn ở đây lỗi nằm ngay
// trong thiết bị này và sẽ không tự khỏi — im lặng chờ là im lặng vĩnh viễn.
static void fault_forever(void)
{
    alert_apply(boot_fault_pattern());
    for (;;) {
        alert_tick(now_ms());
        vTaskDelay(pdMS_TO_TICKS(DMS_LOOP_TICK_MS));
    }
}

void app_main(void)
{
    gpio_config_t io_out = {
        .pin_bit_mask = (1ULL << DMS_BUZZER_GPIO) | (1ULL << DMS_LED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io_out));
    gpio_set_level(DMS_BUZZER_GPIO, 0);
    gpio_set_level(DMS_LED_GPIO, 0);

    wd_init(DMS_WD_GRACE_MS, DMS_WD_TIMEOUT_MS);
    rx_gate_init(&s_gate, DMS_WD_TIMEOUT_MS, DMS_RX_MAX_SEQ_GAP);

    for (uint8_t attempts = 0;;) {
        const bool ok = try_start();
        ++attempts;
        switch (boot_decide(ok, attempts, DMS_BOOT_MAX_ATTEMPTS)) {
        case BOOT_ACTION_RUN:
            ESP_LOGI(TAG, "DMS actuator running (grace %u ms, timeout %u ms)",
                     (unsigned)DMS_WD_GRACE_MS, (unsigned)DMS_WD_TIMEOUT_MS);
            return;   // dms_task đang chạy và giữ đường cảnh báo
        case BOOT_ACTION_RETRY:
            vTaskDelay(pdMS_TO_TICKS(boot_backoff_ms(attempts,
                                                     DMS_BOOT_BACKOFF_BASE_MS,
                                                     DMS_BOOT_BACKOFF_MAX_MS)));
            break;
        case BOOT_ACTION_FAULT:
        default:
            ESP_LOGE(TAG, "init failed %u times; entering fault alert",
                     (unsigned)attempts);
            fault_forever();   // không bao giờ trả về
        }
    }
}
