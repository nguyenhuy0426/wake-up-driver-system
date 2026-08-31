// dms_codec.c — CRC-8 and payload layout ported 1:1 from native/src/can/codec.cpp.
#include "dms_codec.h"

static uint8_t crc8_update(uint8_t crc, uint8_t byte)
{
    crc = (uint8_t)(crc ^ byte);
    for (int i = 0; i < 8; ++i) {
        crc = (crc & 0x80U) ? (uint8_t)((uint8_t)(crc << 1) ^ 0x1DU)
                            : (uint8_t)(crc << 1);
    }
    return crc;
}

uint8_t dms_crc8(const uint8_t *data, size_t len, uint32_t can_id)
{
    uint8_t crc = 0xFFU;
    for (int b = 3; b >= 0; --b) {
        crc = crc8_update(crc, (uint8_t)((can_id >> (8 * b)) & 0xFFU));
    }
    for (size_t i = 0; i < len; ++i) {
        crc = crc8_update(crc, data[i]);
    }
    return (uint8_t)(crc ^ 0xFFU);
}

void dms_encode(const dms_payload_t *in, uint32_t can_id, uint8_t out[8])
{
    out[0] = in->state;
    out[1] = in->perclos_pct;
    out[2] = in->fps_x4;
    out[3] = in->seq;
    out[4] = in->flags;
    out[5] = (uint8_t)in->pitch_deg;
    out[6] = (uint8_t)in->yaw_deg;
    out[7] = dms_crc8(out, 7, can_id);
}

bool dms_decode(const uint8_t in[8], uint32_t can_id, dms_payload_t *out)
{
    if (in == NULL || out == NULL) {
        return false;
    }
    if (in[7] != dms_crc8(in, 7, can_id)) {
        return false;
    }
    out->state       = in[0];
    out->perclos_pct = in[1];
    out->fps_x4      = in[2];
    out->seq         = in[3];
    out->flags       = in[4];
    out->pitch_deg   = (int8_t)in[5];
    out->yaw_deg     = (int8_t)in[6];
    return true;
}

float dms_decode_fps(uint8_t fps_x4)
{
    return (float)fps_x4 / 4.0f;
}
