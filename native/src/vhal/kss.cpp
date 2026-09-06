// native/src/vhal/kss.cpp
#include "dms/vhal_publisher.h"

namespace dms {

int KssFromState(DriverState s, float perclos) {
  switch (s) {
    case DriverState::kOk:        return 2;   // very alert
    case DriverState::kAttention: return 5;   // neither alert nor sleepy
    case DriverState::kWarning:   return 7;   // sleepy, no effort to stay awake
    case DriverState::kCritical:
      // 8 = "sleepy, some effort"; 9 = "very sleepy" — chỉ leo lên 9 khi
      // PERCLOS đã vượt hẳn ngưỡng critical, không phải vừa chạm.
      return perclos >= 0.40f ? 9 : 8;
    case DriverState::kFault:
      // FSM chỉ vào kFault khi mất mặt quá face_lost_fault_s — nghĩa là
      // không nhìn thấy tài xế, đúng nghĩa POOR_VISIBILITY.
      return kErrPoorVisibility;
    case DriverState::kCalibrating:
    default:
      // Chưa có đường cơ sở của tài xế này thì chưa có thứ hạng nào để nói.
      return kErrOther;
  }
}

int32_t WarningFromState(DriverState s) {
  switch (s) {
    case DriverState::kWarning:
    case DriverState::kCritical:
      return kWarningYes;
    case DriverState::kOk:
    case DriverState::kAttention:
      return kWarningNo;
    default:
      // NO_WARNING nghĩa là "đã đo và không có gì đáng lo". Khi đang mù
      // hoặc chưa hiệu chuẩn thì đó là lời nói dối; dùng ErrorState.
      return KssFromState(s, 0.0f);
  }
}

}  // namespace dms
