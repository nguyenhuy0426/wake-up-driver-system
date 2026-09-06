// native/src/vhal/vhal_publisher.cpp
#include "dms/vhal_publisher.h"

namespace dms {

bool VhalPublisher::PublishOne(int32_t prop_id, int32_t value, int32_t* last) {
  if (*last == value) return true;            // ON_CHANGE: không đổi thì im
  if (!sink_->SetInt32(prop_id, kAreaGlobal, value)) {
    ++failures_;
    return false;                             // KHÔNG ghi nhớ: nhịp sau thử lại
  }
  *last = value;
  ++writes_;
  return true;
}

bool VhalPublisher::Publish(DriverState s, float perclos) {
  if (sink_ == nullptr) return false;
  // Ghi cả hai kể cả khi property đầu hỏng: trạng thái và cảnh báo độc lập,
  // mất cái này không có nghĩa là bỏ luôn cái kia.
  const bool a = PublishOne(kPropDrowsinessState, KssFromState(s, perclos),
                            &last_state_);
  const bool b = PublishOne(kPropDrowsinessWarning, WarningFromState(s),
                            &last_warning_);
  return a && b;
}

}  // namespace dms
