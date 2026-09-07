// native/include/dms/dms_status.h
#pragma once
#include <cstddef>
#include <cstdint>

namespace dms {

// Property vendor mang SỨC KHOẺ của dmsd. Hai property DDAW chuẩn chỉ nói
// được tài xế buồn ngủ tới mức nào; chúng không có chỗ để nói "camera chết"
// hay "CAN rớt", mà đó đúng là thứ ứng dụng phải hiển thị (DMS-08).
//   VENDOR(0x20000000) | GLOBAL(0x01000000) | INT32_VEC(0x00410000) | 0x0F00
//   = 0x21410F00 = 557911808
constexpr int32_t kPropDmsStatus = 557911808;

// [flags, perclos_pct, fps_x10, frames, send_failures, vhal_failures]
constexpr size_t kDmsStatusFields = 6;

constexpr int32_t kFlagCameraOk = 1 << 0;
constexpr int32_t kFlagInferenceOk = 1 << 1;
constexpr int32_t kFlagCanOk = 1 << 2;
constexpr int32_t kFlagCalibrated = 1 << 3;

// Giá trị canh cho perclos_pct: "chưa đo được", phân biệt với 0% (mắt mở suốt).
constexpr int32_t kPerclosUnknown = -1;

struct DmsStatus {
  bool camera_ok = false;
  bool inference_ok = false;
  bool can_ok = false;
  bool calibrated = false;
  float perclos = -1.0f;  // < 0 hoặc NaN = chưa biết
  float fps = 0.0f;
  uint64_t frames = 0;
  uint64_t send_failures = 0;
  uint64_t vhal_failures = 0;
};

// Đóng gói thành đúng kDmsStatusFields số nguyên. Bộ đếm uint64 được BÃO HOÀ
// về INT32_MAX chứ không ép kiểu quấn vòng thành số âm.
void EncodeDmsStatus(const DmsStatus& s, int32_t* out);

}  // namespace dms
