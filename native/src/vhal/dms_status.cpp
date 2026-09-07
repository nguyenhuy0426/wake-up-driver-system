// native/src/vhal/dms_status.cpp
#include "dms/dms_status.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dms {
namespace {

constexpr int32_t kI32Max = std::numeric_limits<int32_t>::max();

int32_t Saturate(uint64_t v) {
  return v > static_cast<uint64_t>(kI32Max) ? kI32Max : static_cast<int32_t>(v);
}

// NaN trượt qua mọi phép so sánh, nên phải chặn bằng isfinite trước.
int32_t EncodePerclosPct(float perclos) {
  if (!std::isfinite(perclos) || perclos < 0.0f) return kPerclosUnknown;
  return static_cast<int32_t>(std::lround(std::min(perclos, 1.0f) * 100.0f));
}

int32_t EncodeFpsX10(float fps) {
  if (!std::isfinite(fps) || fps < 0.0f) return 0;
  const double x10 = std::lround(static_cast<double>(fps) * 10.0);
  return x10 > kI32Max ? kI32Max : static_cast<int32_t>(x10);
}

int32_t EncodeFlags(const DmsStatus& s) {
  return (s.camera_ok ? kFlagCameraOk : 0) |
         (s.inference_ok ? kFlagInferenceOk : 0) |
         (s.can_ok ? kFlagCanOk : 0) | (s.calibrated ? kFlagCalibrated : 0);
}

}  // namespace

void EncodeDmsStatus(const DmsStatus& s, int32_t* out) {
  out[0] = EncodeFlags(s);
  out[1] = EncodePerclosPct(s.perclos);
  out[2] = EncodeFpsX10(s.fps);
  out[3] = Saturate(s.frames);
  out[4] = Saturate(s.send_failures);
  out[5] = Saturate(s.vhal_failures);
}

}  // namespace dms
