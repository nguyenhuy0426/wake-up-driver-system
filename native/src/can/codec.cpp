// native/src/can/codec.cpp
#include "dms/can_codec.h"
#include <algorithm>
namespace dms {
namespace {
// CRC-8 SAE J1850: poly 0x1D, init 0xFF, xorout 0xFF.
uint8_t Crc8Update(uint8_t crc, uint8_t byte) {
  crc ^= byte;
  for (int i = 0; i < 8; ++i)
    crc = (crc & 0x80) ? static_cast<uint8_t>((crc << 1) ^ 0x1D)
                       : static_cast<uint8_t>(crc << 1);
  return crc;
}
}  // namespace

// Phủ cả CAN ID để một frame giả mạo ID khác không lọt qua (bản gốc thiếu).
uint8_t Crc8(const uint8_t* data, size_t len, uint32_t can_id) {
  uint8_t crc = 0xFF;
  for (int b = 3; b >= 0; --b)
    crc = Crc8Update(crc, static_cast<uint8_t>((can_id >> (8 * b)) & 0xFF));
  for (size_t i = 0; i < len; ++i) crc = Crc8Update(crc, data[i]);
  return crc ^ 0xFF;
}

// fps*4 cho dải 0..63.75. Bản gốc dùng *10 nên bão hoà ở 25.5 fps (M12).
uint8_t EncodeFps(float fps) {
  return static_cast<uint8_t>(std::clamp(fps * 4.0f, 0.0f, 255.0f));
}
float DecodeFps(uint8_t v) { return v / 4.0f; }

uint8_t EncodePerclos(float ratio) {
  return static_cast<uint8_t>(std::clamp(ratio * 100.0f, 0.0f, 100.0f));
}

void Encode(const DmsPayload& in, uint32_t can_id, uint8_t out[8]) {
  out[0] = static_cast<uint8_t>(in.state);
  out[1] = in.perclos_pct;
  out[2] = in.fps_x4;
  out[3] = in.seq;
  out[4] = in.flags;
  out[5] = static_cast<uint8_t>(in.pitch_deg);
  out[6] = static_cast<uint8_t>(in.yaw_deg);
  out[7] = Crc8(out, 7, can_id);
}

bool Decode(const uint8_t in[8], uint32_t can_id, DmsPayload* out) {
  if (in[7] != Crc8(in, 7, can_id)) return false;
  out->state       = static_cast<DriverState>(in[0]);
  out->perclos_pct = in[1];
  out->fps_x4      = in[2];
  out->seq         = in[3];
  out->flags       = in[4];
  out->pitch_deg   = static_cast<int8_t>(in[5]);
  out->yaw_deg     = static_cast<int8_t>(in[6]);
  return true;
}
}  // namespace dms
