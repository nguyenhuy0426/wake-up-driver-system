// can_rx.h — TWAI receiver for the DMS CAN stream (ESP-IDF v6 driver API).
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "hal/gpio_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DMS_CAN_BITRATE       500000U
#define DMS_CAN_RX_QUEUE_LEN  16U
#define DMS_CAN_DATA_MAX      8U

typedef struct {
    uint32_t id;
    uint8_t len;
    uint8_t data[DMS_CAN_DATA_MAX];
} dms_can_frame_t;

// Installs the TWAI node at 500 kbps, hardware-filters extended ID 0x18FFD010,
// and starts an ISR-fed RX queue. The queue handle is returned for the task loop.
esp_err_t can_rx_init(gpio_num_t tx_gpio, gpio_num_t rx_gpio, QueueHandle_t *out_queue);

// Blocking read of one received frame; false on timeout.
bool can_rx_get_frame(dms_can_frame_t *out, uint32_t timeout_ms);

// Frames the ISR had to discard because the RX queue was full, since can_rx_init.
uint32_t can_rx_drop_count(void);

// Disables and deletes the node.
void can_rx_stop(void);

#ifdef __cplusplus
}
#endif
