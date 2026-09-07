// native/include/dms/types.h
#pragma once
#include <cstdint>
namespace dms {
enum class DriverState : uint8_t {
  kCalibrating = 0, kOk = 1, kAttention = 2, kWarning = 3, kCritical = 4, kFault = 0xFF
};

// Đang báo động = đang có kết luận về tài xế mà hệ thống phải bảo vệ. Học
// baseline trong lúc này là học chính cái bất thường mình vừa phát hiện.
inline bool IsAlarmingState(DriverState s) {
  return s == DriverState::kAttention || s == DriverState::kWarning ||
         s == DriverState::kCritical;
}
}  // namespace dms
