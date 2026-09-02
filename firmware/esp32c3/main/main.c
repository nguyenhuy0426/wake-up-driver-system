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
#include "can_rx.h"
#include "dms_codec.h"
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
    wd_feed(now_ms());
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

    QueueHandle_t rx_queue;
    esp_err_t err = can_rx_init(DMS_TWAI_TX_GPIO, DMS_TWAI_RX_GPIO, &rx_queue);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "can_rx_init failed: %s", esp_err_to_name(err));
        return;
    }

    if (xTaskCreate(dms_task, "dms_main", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "failed to create dms_main task");
        return;
    }
    ESP_LOGI(TAG, "DMS actuator running (grace %u ms, timeout %u ms)",
             (unsigned)DMS_WD_GRACE_MS, (unsigned)DMS_WD_TIMEOUT_MS);
}
