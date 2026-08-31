// native/include/dms/can_codec.h
#pragma once
#include <cstddef>
#include <cstdint>
#include "dms/types.h"

// Layout 8 byte của payload CAN (Phase 4 ESP32 phải dùng đúng layout này):
//
// | Byte | Nội dung                                                            |
// |------|---------------------------------------------------------------------|
// | 0    | state (enum DriverState)                                            |
// | 1    | PERCLOS phần trăm, 0–100                                            |
// | 2    | FPS × 4 (0–63,75 fps) — bản gốc dùng ×10 nên bão hoà ở 25,5 (M12)   |
// | 3    | seq counter, cuộn vòng 0–255                                        |
// | 4    | flags bitfield: b0=yawn, b1=head_down, b2=gaze_off, b3=calibrated   |
// | 5    | pitch độ, int8 có dấu                                               |
// | 6    | yaw độ, int8 có dấu                                                 |
// | 7    | CRC8 trên byte 0–6 cộng thêm CAN ID (bản gốc không phủ ID)          |

namespace dms {
struct DmsPayload {
  DriverState state = DriverState::kOk;
  uint8_t perclos_pct = 0;
  uint8_t fps_x4 = 0;
  uint8_t seq = 0;
  uint8_t flags = 0;      // b0 yawn, b1 head_down, b2 gaze_off, b3 calibrated
  int8_t pitch_deg = 0;
  int8_t yaw_deg = 0;
};
uint8_t Crc8(const uint8_t* data, size_t len, uint32_t can_id);
void Encode(const DmsPayload& in, uint32_t can_id, uint8_t out[8]);
bool Decode(const uint8_t in[8], uint32_t can_id, DmsPayload* out);
uint8_t EncodeFps(float fps);
float DecodeFps(uint8_t v);
uint8_t EncodePerclos(float ratio);
}  // namespace dms
