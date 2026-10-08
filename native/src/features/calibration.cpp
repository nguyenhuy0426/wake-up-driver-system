// native/src/features/calibration.cpp
#include "dms/calibration.h"
#include <algorithm>
#include <cmath>
#include <vector>
namespace dms {

void Calibrator::Reset() {
  samples_.clear();
  latched_ = 0.0f;
  ready_ = false;
  last_obs_us_ = -1;
  frozen_since_us_ = -1;
}

void Calibrator::Feed(float ear, bool learning_allowed, int64_t ts_us) {
  // Không có phép đo: đồng hồ hết hạn chạy. Mẫu cũ chỉ bị đuổi khi có mẫu MỚI
  // tới, nên nếu mesh chết hẳn thì cửa sổ đóng băng và IsReady() nói dối mãi.
  if (!std::isfinite(ear) || ear <= 0.0f) {
    if (ready_ && last_obs_us_ >= 0 && ts_us - last_obs_us_ > stale_us_) Reset();
    return;
  }
  last_obs_us_ = ts_us;

  // Chỉ bằng chứng mắt mở đáng tin mới được vào cửa sổ học.
  if (learning_allowed && ear >= kMinPlausibleOpenEar)
    samples_.emplace_back(ts_us, ear);
  while (!samples_.empty() && ts_us - samples_.front().first > window_us_)
    samples_.pop_front();

  if (!learning_allowed) {
    // Đang báo động: giữ nguyên baseline đã chốt (DMS-02) — nhưng có hạn.
    // Baseline sai sinh ra báo động, báo động lại bảo vệ baseline sai: trên
    // RPi4 vòng đó giữ CRITICAL hơn 10 phút với mắt mở. Quá hạn thì bỏ hẳn
    // hiệu chuẩn (FSM báo FAULT, không phải OK) và học lại từ đầu.
    if (frozen_since_us_ < 0) frozen_since_us_ = ts_us;
    if (ready_ && ts_us - frozen_since_us_ >= max_freeze_us_) Reset();
    return;
  }
  frozen_since_us_ = -1;

  if (samples_.empty()) {
    // Cả một cửa sổ trôi qua mà không có lấy một khung mắt mở nào, trong khi
    // hệ thống KHÔNG báo động. Không còn gì để tin: thà mất hiệu chuẩn (và
    // thành FAULT) còn hơn tiếp tục chấm điểm bằng baseline của người khác.
    if (ready_) Reset();
    return;
  }
  latched_ = Percentile85();
  if (samples_.size() >= min_samples_) ready_ = true;
}

// Phân vị 85, KHÔNG phải trung bình: chớp mắt chiếm ~5-10% số frame và sẽ
// kéo trung bình xuống, làm baseline thấp giả và ngưỡng quá nhạy.
float Calibrator::Percentile85() const {
  if (samples_.empty()) return 0.0f;
  std::vector<float> v;
  v.reserve(samples_.size());
  for (const auto& s : samples_) v.push_back(s.second);
  const size_t k = static_cast<size_t>(v.size() * 0.85);
  std::nth_element(v.begin(), v.begin() + k, v.end());
  return v[k];
}

float Calibrator::OpenBaseline() const {
  return ready_ ? latched_ : Percentile85();
}
}  // namespace dms
