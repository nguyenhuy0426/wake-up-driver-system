// native/src/vhal/vhal_publisher.cpp
#include "dms/vhal_publisher.h"

namespace dms {

bool VhalPublisher::PublishOne(int32_t prop_id, int32_t value, Cached* c,
                               int64_t now_us, bool force) {
  // ON_CHANGE: giá trị không đổi thì im — TRỪ khi đã quá hạn nhịp tim, lúc đó
  // lần ghi lại chính là bằng chứng dmsd còn sống.
  const bool due = force || c->value != value ||
                   (now_us - c->written_us) >= heartbeat_us_;
  if (!due) return true;
  if (!sink_->SetInt32(prop_id, kAreaGlobal, value)) {
    ++failures_;
    return false;  // KHÔNG ghi nhớ: nhịp sau thử lại
  }
  c->value = value;
  c->written_us = now_us;
  ++writes_;
  return true;
}

bool VhalPublisher::Publish(DriverState s, float perclos, int64_t now_us) {
  if (sink_ == nullptr) return false;
  // Ghi cả hai kể cả khi property đầu hỏng: trạng thái và cảnh báo độc lập,
  // mất cái này không có nghĩa là bỏ luôn cái kia.
  const bool a = PublishOne(kPropDrowsinessState, KssFromState(s, perclos),
                            &state_, now_us, /*force=*/false);
  const bool b = PublishOne(kPropDrowsinessWarning, WarningFromState(s),
                            &warning_, now_us, /*force=*/false);
  return a && b;
}

bool VhalPublisher::PublishUnknown(int64_t now_us) {
  if (sink_ == nullptr) return false;
  const bool a = PublishOne(kPropDrowsinessState, kErrOther, &state_, now_us,
                            /*force=*/true);
  const bool b = PublishOne(kPropDrowsinessWarning, kErrOther, &warning_,
                            now_us, /*force=*/true);
  return a && b;
}

bool VhalPublisher::PublishStatus(const DmsStatus& st, int64_t now_us) {
  if (sink_ == nullptr) return false;
  if (status_sent_ && (now_us - status_us_) < status_period_us_) return true;

  int32_t buf[kDmsStatusFields];
  EncodeDmsStatus(st, buf);
  if (!sink_->SetInt32Vec(kPropDmsStatus, kAreaGlobal, buf, kDmsStatusFields)) {
    ++failures_;
    return false;
  }
  status_sent_ = true;
  status_us_ = now_us;
  ++writes_;
  return true;
}

}  // namespace dms
