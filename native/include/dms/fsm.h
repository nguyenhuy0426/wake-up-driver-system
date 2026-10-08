#pragma once
#include <cstdint>
#include "dms/types.h"
#include "dms/thresholds.h"
namespace dms {
struct Signals {
  float ear = -1.0f;
  float eye_closed_threshold = -1.0f;
  float perclos = 0.0f;
  float longest_closure_s = 0.0f;
  float mar = 0.0f;
  float pitch_deg = 0.0f;
  float yaw_deg = 0.0f;
  bool face_found = true;
  // Có bbox KHÔNG có nghĩa là đo được. Mesh hỏng, crop rỗng hay EAR suy biến
  // đều là mất quan sát, dù detector vẫn khoanh được một khuôn mặt (DMS-01).
  bool measurement_valid = true;
  bool calibrated = false;
};
// Tín hiệu MẮT có đang ở mức báo động không. Báo động do tư thế đầu hay ngáp
// không phải bằng chứng về mí mắt, nên không được khoá việc học baseline EAR:
// camera đặt lệch 38° từng giữ Attention vĩnh viễn và đóng băng hiệu chuẩn.
bool EyeEvidenceAlarming(const Signals& s, const Thresholds& t);

class DrowsinessFsm {
 public:
  explicit DrowsinessFsm(Thresholds t = {}) : t_(t) {}
  DriverState Step(const Signals& s, int64_t ts_us);
  DriverState state() const { return state_; }
 private:
  // Mức nghiêm trọng theo tín hiệu hiện tại với mọi ngưỡng nhân `scale`.
  // scale = 1.0 để leo thang; scale = deescalate_ratio để hỏi "đã nguội chưa".
  DriverState Severity(const Signals& s, float mar_held_s, float scale) const;
  // Cập nhật mốc onset ngáp, trả về số giây MAR đã liên tục ở mức cao.
  float UpdateYawnHold(const Signals& s, int64_t ts_us, int64_t prev_ts_us);
  Thresholds t_;
  DriverState state_ = DriverState::kCalibrating;
  int64_t prev_ts_us_ = -1;
  int64_t first_ts_us_ = -1;
  int64_t face_lost_since_us_ = -1;
  int64_t mar_high_since_us_ = -1;
  int64_t cooldown_since_us_ = -1;
  DriverState pending_escalate_ = DriverState::kOk;
  int64_t escalate_since_us_ = -1;
  // Phân biệt warm-up lúc khởi động với mất calibration giữa đường.
  bool ever_calibrated_ = false;
};
}  // namespace dms
