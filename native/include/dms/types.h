// native/include/dms/types.h
#pragma once
#include <cstdint>
namespace dms {
enum class DriverState : uint8_t {
  kCalibrating = 0, kOk = 1, kAttention = 2, kWarning = 3, kCritical = 4, kFault = 0xFF
};
}  // namespace dms
