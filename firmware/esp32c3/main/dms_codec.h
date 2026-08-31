// dms_codec.h — platform-independent DMS CAN payload codec (firmware side).
// Must stay byte-for-byte compatible with native/src/can/codec.cpp.
// No ESP headers allowed in this file: it is compiled for host tests too.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DMS_CAN_ID      0x18FFD010U
#define DMS_PAYLOAD_LEN 8U

// Mirrors native dms::DriverState.
enum {
    DMS_STATE_CALIBRATING = 0,
    DMS_STATE_OK          = 1,
    DMS_STATE_ATTENTION   = 2,
    DMS_STATE_WARNING     = 3,
    DMS_STATE_CRITICAL    = 4,
    DMS_STATE_FAULT       = 0xFF,
};

// Byte 4 flags bitfield.
#define DMS_FLAG_YAWN        0x01U
#define DMS_FLAG_HEAD_DOWN   0x02U
#define DMS_FLAG_GAZE_OFF    0x04U
#define DMS_FLAG_CALIBRATED  0x08U

typedef struct {
    uint8_t state;
    uint8_t perclos_pct;   // 0..100
    uint8_t fps_x4;        // fps * 4
    uint8_t seq;
    uint8_t flags;
    int8_t pitch_deg;
    int8_t yaw_deg;
} dms_payload_t;

// CRC-8 SAE J1850: poly 0x1D, init 0xFF, xorout 0xFF.
// Computed over the 4 CAN-ID bytes big-endian (MSB first), then data[0..len-1].
uint8_t dms_crc8(const uint8_t *data, size_t len, uint32_t can_id);

void dms_encode(const dms_payload_t *in, uint32_t can_id, uint8_t out[8]);

// Rejects frames with wrong CRC — which also rejects wrong CAN IDs, since the
// CRC covers the CAN-ID bytes. can_id must be the ID the frame arrived with.
bool dms_decode(const uint8_t in[8], uint32_t can_id, dms_payload_t *out);

float dms_decode_fps(uint8_t fps_x4);

#ifdef __cplusplus
}
#endif
