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
// Chỉ hai đường MẮT (PERCLOS, nhắm liên tục) là bằng chứng về mí mắt. Xét ở
// dải giữ hysteresis, cùng mức FSM dùng để hỏi "đã nguội chưa".
bool EyeEvidenceAlarming(const Signals& s, const Thresholds& t) {
  const float k = t.deescalate_ratio;
  return s.perclos >= t.perclos_attention * k ||
         s.longest_closure_s >= t.closure_warning_s * k;
}

// Ngáp chỉ tính khi MAR cao KÉO DÀI, để loại nói chuyện và cười (H8).
// Mốc onset là timestamp frame trước: miệng mở chỉ được thấy trễ một frame.
float DrowsinessFsm::UpdateYawnHold(const Signals& s, int64_t ts_us, int64_t prev_ts_us) {
  if (s.mar < t_.mar_yawn) {
    mar_high_since_us_ = -1;
    return 0.0f;
  }
  if (mar_high_since_us_ < 0)
    mar_high_since_us_ = (prev_ts_us >= 0) ? prev_ts_us : ts_us;
  return (ts_us - mar_high_since_us_) / 1e6f;
}

// `k` nhân vào MỌI ngưỡng. k = 1.0 là ngưỡng vào; k = deescalate_ratio (0.70)
// hạ ngưỡng xuống thành dải giữ, nên tín hiệu lửng lơ quanh mốc vào vẫn bị
// coi là còn nóng và không hạ cấp được.
DriverState DrowsinessFsm::Severity(const Signals& s, float mar_held_s, float k) const {
  DriverState worst = DriverState::kOk;
  auto raise = [&worst](DriverState c) {
    if (Rank(c) > Rank(worst)) worst = c;
  };
  // Đường 1: PERCLOS tích luỹ
  if (s.perclos >= t_.perclos_critical * k)       raise(DriverState::kCritical);
  else if (s.perclos >= t_.perclos_warning * k)   raise(DriverState::kWarning);
  else if (s.perclos >= t_.perclos_attention * k) raise(DriverState::kAttention);
  // Đường 2: nhắm mắt liên tục — nhanh hơn PERCLOS nhiều (H7)
  if (s.longest_closure_s >= t_.closure_critical_s * k)     raise(DriverState::kCritical);
  else if (s.longest_closure_s >= t_.closure_warning_s * k) raise(DriverState::kWarning);
  // Đường 3: ngáp
  if (s.mar >= t_.mar_yawn * k && mar_held_s >= t_.mar_min_duration_s * k)
    raise(DriverState::kAttention);
  // Đường 4: tư thế đầu
  if (s.pitch_deg > t_.pitch_down_deg * k || std::abs(s.yaw_deg) > t_.yaw_off_deg * k)
    raise(DriverState::kAttention);
  return worst;
}

DriverState DrowsinessFsm::Step(const Signals& s, int64_t ts_us) {
  const int64_t prev_ts_us = prev_ts_us_;
  prev_ts_us_ = ts_us;
  if (first_ts_us_ < 0) first_ts_us_ = ts_us;

  // Quan sát được = vừa thấy mặt VỪA đo được trên khuôn mặt đó. Detector trả
  // bbox trong khi mesh/crop/EAR hỏng vẫn là mù, chỉ là mù im lặng (DMS-01).
  const bool observing = s.face_found && s.measurement_valid;

  if (!s.calibrated) {
    // Chưa từng chạy được: warm-up im lặng, đúng như thiết kế. Nhưng mất
    // calibration GIỮA ĐƯỜNG là hỏng giám sát — không được im lặng tắt còi
    // đang kêu, phải báo FAULT.
    //
    // Và warm-up KHÔNG vô hạn. Camera mù thì calibrator không bao giờ sẵn
    // sàng, nên nhánh này sẽ trả kCalibrating vĩnh viễn — mà kCalibrating là
    // một heartbeat hợp lệ: ESP32 thấy dmsd còn sống và không báo động bao
    // giờ. Mù quá face_lost_fault_s là hỏng giám sát, y hệt mù giữa đường.
    state_ = ever_calibrated_ ? DriverState::kFault : DriverState::kCalibrating;
    if (!observing) {
      if (face_lost_since_us_ < 0)
        face_lost_since_us_ = (prev_ts_us >= 0) ? prev_ts_us : ts_us;
      if ((ts_us - face_lost_since_us_) / 1e6f >= t_.face_lost_fault_s)
        state_ = DriverState::kFault;
    } else {
      face_lost_since_us_ = -1;
      // Đo được đều đặn mà vẫn không hiệu chuẩn nổi là bằng chứng không đáng
      // tin (mắt nhắm ngay từ đầu). Warm-up phải có hạn chót, vì kCalibrating
      // là heartbeat hợp lệ: ESP32 thấy dmsd còn sống và không báo động.
      // So sánh nguyên microsecond: chia cho 1e6f làm tròn 29.999999 thành
      // 30.0f, tức hạn chót bị kích hoạt sớm hơn đúng một khung.
      if (ts_us - first_ts_us_ >= static_cast<int64_t>(t_.warmup_fault_s * 1e6f))
        state_ = DriverState::kFault;
    }
    return state_;
  }
  ever_calibrated_ = true;

  // FAULT khi mất quan sát quá lâu; mất ngắn thì giữ nguyên trạng thái cũ.
  if (!observing) {
    // Thời gian mù không sinh ra bằng chứng nào, nên mọi bộ đếm dựa trên
    // quan sát liên tục (onset ngáp, đồng hồ nguội, leo thang) phải dừng lại.
    mar_high_since_us_ = -1;
    cooldown_since_us_ = -1;
    pending_escalate_ = DriverState::kOk;
    escalate_since_us_ = -1;
    if (face_lost_since_us_ < 0)
      face_lost_since_us_ = (prev_ts_us >= 0) ? prev_ts_us : ts_us;
    if ((ts_us - face_lost_since_us_) / 1e6f >= t_.face_lost_fault_s)
      state_ = DriverState::kFault;
    return state_;
  }
  face_lost_since_us_ = -1;
  if (state_ == DriverState::kFault || state_ == DriverState::kCalibrating)
    state_ = DriverState::kOk;

  const float mar_held_s = UpdateYawnHold(s, ts_us, prev_ts_us);
  const DriverState raw = Severity(s, mar_held_s, 1.0f);
  if (Rank(raw) > Rank(state_)) {
    cooldown_since_us_ = -1;
    // kCritical phản ứng tức thời để bảo vệ tính mạng
    if (raw == DriverState::kCritical) {
      state_ = raw;
      pending_escalate_ = DriverState::kOk;
      escalate_since_us_ = -1;
      return state_;
    }
    // kAttention và kWarning cần giữ đủ cửa sổ debounce để loại bỏ nhiễu frame
    if (pending_escalate_ != raw) {
      pending_escalate_ = raw;
      escalate_since_us_ = (prev_ts_us >= 0) ? prev_ts_us : ts_us;
    }
    if ((ts_us - escalate_since_us_) / 1e6f >= t_.escalate_debounce_s) {
      state_ = raw;
      pending_escalate_ = DriverState::kOk;
      escalate_since_us_ = -1;
    }
    return state_;
  }

  pending_escalate_ = DriverState::kOk;
  escalate_since_us_ = -1;
  if (raw == state_) {
    cooldown_since_us_ = -1;
    return state_;
  }
  // Hạ cấp cần HAI điều kiện (H8): tín hiệu phải nguội xuống DƯỚI dải
  // hysteresis, rồi giữ nguội đủ deescalate_hold_s. Thiếu điều kiện đầu thì
  // tín hiệu dao động sát ngưỡng sẽ làm trạng thái nhấp nháy.
  if (Rank(Severity(s, mar_held_s, t_.deescalate_ratio)) >= Rank(state_)) {
    cooldown_since_us_ = -1;
    return state_;
  }
  if (cooldown_since_us_ < 0) cooldown_since_us_ = ts_us;
  if ((ts_us - cooldown_since_us_) / 1e6f >= t_.deescalate_hold_s) {
    state_ = raw;
    cooldown_since_us_ = -1;
  }
  return state_;
}
}  // namespace dms
