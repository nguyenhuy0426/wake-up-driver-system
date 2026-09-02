// can_rx.c — TWAI receiver, ported from the plan's v5 legacy API to the
// installed ESP-IDF v6.0.1 API (esp_driver_twai):
//   twai_driver_install + twai_start  ->  twai_new_node_onchip + twai_node_enable
//   blocking twai_receive             ->  on_rx_done ISR + twai_node_receive_from_isr,
//                                         frames pushed to a FreeRTOS RX queue
// Behavior preserved: 500 kbps, acceptance filter for extended ID 0x18FFD010,
// RX queue depth 16.
#include "can_rx.h"
#include <string.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "dms_codec.h"

static const char *TAG = "dms_can";

static twai_node_handle_t s_node;
static QueueHandle_t s_rx_queue;
// Written from the ISR, read from the task loop. A full queue means the task
// loop fell behind; dropping silently would hide a stalled consumer.
static volatile uint32_t s_rx_drop_cnt;

static IRAM_ATTR bool can_rx_done_cb(twai_node_handle_t handle,
                                     const twai_rx_done_event_data_t *edata,
                                     void *user_ctx)
{
    QueueHandle_t queue = (QueueHandle_t)user_ctx;
    BaseType_t woken = pdFALSE;
    uint8_t buf[TWAI_FRAME_MAX_LEN];

    for (int i = 0; i < (int)DMS_CAN_RX_QUEUE_LEN; ++i) {
        twai_frame_t rx = {
            .buffer = buf,
            .buffer_len = sizeof(buf),
        };
        if (twai_node_receive_from_isr(handle, &rx) != ESP_OK) {
            break;
        }
        dms_can_frame_t out = {
            .id = rx.header.id,
            .len = (rx.header.dlc > DMS_CAN_DATA_MAX) ? DMS_CAN_DATA_MAX
                                                      : (uint8_t)rx.header.dlc,
        };
        memcpy(out.data, buf, out.len);
        if (xQueueSendFromISR(queue, &out, &woken) != pdTRUE) {
            ++s_rx_drop_cnt;
        }
    }
    return woken == pdTRUE;
}

static IRAM_ATTR bool can_error_cb(twai_node_handle_t handle,
                                   const twai_error_event_data_t *edata,
                                   void *user_ctx)
{
    (void)handle;
    (void)user_ctx;
    ESP_EARLY_LOGW(TAG, "TWAI error flags=0x%x", (unsigned int)edata->err_flags.val);
    return false;
}

static IRAM_ATTR bool can_state_change_cb(twai_node_handle_t handle,
                                          const twai_state_change_event_data_t *edata,
                                          void *user_ctx)
{
    (void)handle;
    (void)user_ctx;
    ESP_EARLY_LOGW(TAG, "TWAI state %d -> %d",
                   (int)edata->old_sta, (int)edata->new_sta);
    return false;
}

// Registers the RX/error callbacks and the extended-ID acceptance filter.
// The HAL shifts the full 29-bit ID/mask into hardware layout itself (v6 API).
static esp_err_t can_rx_configure(twai_node_handle_t node, QueueHandle_t queue)
{
    twai_mask_filter_config_t filter_cfg = {
        .id = DMS_CAN_ID,
        .mask = TWAI_EXT_ID_MASK,
        .is_ext = true,
    };
    esp_err_t err = twai_node_config_mask_filter(node, 0, &filter_cfg);
    if (err != ESP_OK) {
        return err;
    }

    twai_event_callbacks_t cbs = {
        .on_rx_done = can_rx_done_cb,
        .on_error = can_error_cb,
        .on_state_change = can_state_change_cb,
    };
    return twai_node_register_event_callbacks(node, &cbs, queue);
}

esp_err_t can_rx_init(gpio_num_t tx_gpio, gpio_num_t rx_gpio, QueueHandle_t *out_queue)
{
    if (s_node != NULL || out_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    s_rx_drop_cnt = 0;
    QueueHandle_t queue = xQueueCreate(DMS_CAN_RX_QUEUE_LEN, sizeof(dms_can_frame_t));
    if (queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    twai_onchip_node_config_t node_cfg = {
        .io_cfg = {
            .tx = tx_gpio,
            .rx = rx_gpio,
            .quanta_clk_out = GPIO_NUM_NC,
            .bus_off_indicator = GPIO_NUM_NC,
        },
        .bit_timing = { .bitrate = DMS_CAN_BITRATE },
        .fail_retry_cnt = 3,
        .tx_queue_depth = 1,
    };
    esp_err_t err = twai_new_node_onchip(&node_cfg, &s_node);
    if (err != ESP_OK) {
        goto fail;
    }

    err = can_rx_configure(s_node, queue);
    if (err != ESP_OK) {
        goto fail;
    }

    err = twai_node_enable(s_node);
    if (err != ESP_OK) {
        goto fail;
    }

    s_rx_queue = queue;
    *out_queue = queue;
    ESP_LOGI(TAG, "TWAI RX ready: 500 kbps, ext filter 0x%08lx",
             (unsigned long)DMS_CAN_ID);
    return ESP_OK;

fail:
    if (s_node != NULL) {
        twai_node_delete(s_node);
        s_node = NULL;
    }
    vQueueDelete(queue);
    return err;
}

bool can_rx_get_frame(dms_can_frame_t *out, uint32_t timeout_ms)
{
    if (s_rx_queue == NULL || out == NULL) {
        return false;
    }
    return xQueueReceive(s_rx_queue, out, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

uint32_t can_rx_drop_count(void)
{
    return s_rx_drop_cnt;
}

void can_rx_stop(void)
{
    if (s_node != NULL) {
        twai_node_disable(s_node);
        twai_node_delete(s_node);
        s_node = NULL;
    }
    if (s_rx_queue != NULL) {
        vQueueDelete(s_rx_queue);
        s_rx_queue = NULL;
    }
}
