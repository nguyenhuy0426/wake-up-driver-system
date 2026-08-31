#include "dms/fsm.h"
#include <algorithm>
namespace dms {
namespace {
inline int Rank(DriverState s) {
  switch (s) {
    case DriverState::kOk:        return 0;
    case DriverState::kAttention: return 1;
    case DriverState::kWarning:   return 2;
    case DriverState::kCritical:  return 3;
    default:                      return -1;   // calibrating / fault
  }
}
}  // namespace

// Mức nghiêm trọng thô từ tín hiệu hiện tại, chưa áp hysteresis.
DriverState DrowsinessFsm::RawSeverity(const Signals& s, int64_t ts_us, int64_t prev_ts_us) {
  DriverState worst = DriverState::kOk;
  auto raise = [&worst](DriverState c) {
    if (Rank(c) > Rank(worst)) worst = c;
  };
  // Đường 1: PERCLOS tích luỹ
  if (s.perclos >= t_.perclos_critical)       raise(DriverState::kCritical);
  else if (s.perclos >= t_.perclos_warning)   raise(DriverState::kWarning);
  else if (s.perclos >= t_.perclos_attention) raise(DriverState::kAttention);
  // Đường 2: nhắm mắt liên tục — nhanh hơn PERCLOS nhiều (H7)
  if (s.longest_closure_s >= t_.closure_critical_s)     raise(DriverState::kCritical);
  else if (s.longest_closure_s >= t_.closure_warning_s) raise(DriverState::kWarning);
  // Đường 3: ngáp, yêu cầu MAR cao KÉO DÀI để loại nói chuyện (H8)
  if (s.mar >= t_.mar_yawn) {
    if (mar_high_since_us_ < 0)
      mar_high_since_us_ = (prev_ts_us >= 0) ? prev_ts_us : ts_us;
    const float held_s = (ts_us - mar_high_since_us_) / 1e6f;
    if (held_s >= t_.mar_min_duration_s) raise(DriverState::kAttention);
  } else {
    mar_high_since_us_ = -1;
  }
  // Đường 4: tư thế đầu
  if (s.pitch_deg > t_.pitch_down_deg || std::abs(s.yaw_deg) > t_.yaw_off_deg)
    raise(DriverState::kAttention);
  return worst;
}

DriverState DrowsinessFsm::Step(const Signals& s, int64_t ts_us) {
  // Mọi điều kiện (mất mặt, miệng mở) chỉ được phát hiện trễ một frame,
  // nên thời điểm onset mốc là timestamp của frame trước — frame gần nhất
  // mà ta biết chắc trạng thái cũ.
  const int64_t prev_ts_us = prev_ts_us_;
  prev_ts_us_ = ts_us;

  if (!s.calibrated) { state_ = DriverState::kCalibrating; return state_; }

  // FAULT khi mất mặt quá lâu; mất ngắn thì giữ nguyên trạng thái cũ.
  if (!s.face_found) {
    if (face_lost_since_us_ < 0)
      face_lost_since_us_ = (prev_ts_us >= 0) ? prev_ts_us : ts_us;
    if ((ts_us - face_lost_since_us_) / 1e6f >= t_.face_lost_fault_s) {
      state_ = DriverState::kFault;
      return state_;
    }
    return state_;
  }
  face_lost_since_us_ = -1;
  if (state_ == DriverState::kFault || state_ == DriverState::kCalibrating)
    state_ = DriverState::kOk;

  const DriverState raw = RawSeverity(s, ts_us, prev_ts_us);
  if (Rank(raw) >= Rank(state_)) {         // leo thang: lập tức
    state_ = raw;
    cooldown_since_us_ = -1;
    return state_;
  }
  // Hạ cấp: tín hiệu phải nguội và GIỮ đủ lâu — nếu không sẽ nhấp nháy (H8).
  if (cooldown_since_us_ < 0) cooldown_since_us_ = ts_us;
  if ((ts_us - cooldown_since_us_) / 1e6f >= t_.deescalate_hold_s) {
    state_ = raw;
    cooldown_since_us_ = -1;
  }
  return state_;
}
}  // namespace dms
