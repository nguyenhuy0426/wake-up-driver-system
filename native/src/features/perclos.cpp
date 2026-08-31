// native/src/features/perclos.cpp
#include "dms/perclos.h"
namespace dms {

void Perclos::Update(float ear, float threshold, int64_t ts_us) {
  if (ear <= 0.0f) return;                       // frame lỗi không tính
  samples_.push_back({ts_us, ear < threshold});
  while (samples_.size() > 1 && ts_us - samples_.front().ts_us > window_us_)
    samples_.pop_front();
  span_us_ = samples_.empty() ? 0 : samples_.back().ts_us - samples_.front().ts_us;
}

// Mỗi mẫu nắm giữ khoảng thời gian tới mẫu KẾ TIẾP. Mẫu cuối không có
// khoảng nào — nó chưa biết mình kéo dài bao lâu.
float Perclos::Value() const {
  if (samples_.size() < 2) return 0.0f;
  int64_t closed = 0, total = 0;
  for (size_t i = 0; i + 1 < samples_.size(); ++i) {
    const int64_t dt = samples_[i + 1].ts_us - samples_[i].ts_us;
    total += dt;
    if (samples_[i].closed) closed += dt;
  }
  return total > 0 ? static_cast<float>(closed) / static_cast<float>(total) : 0.0f;
}

float Perclos::LongestClosureSec() const {
  int64_t best = 0, run = 0;
  for (size_t i = 0; i + 1 < samples_.size(); ++i) {
    if (samples_[i].closed) {
      run += samples_[i + 1].ts_us - samples_[i].ts_us;
      if (run > best) best = run;
    } else {
      run = 0;
    }
  }
  return static_cast<float>(best) / 1e6f;
}

void Perclos::Reset() { samples_.clear(); span_us_ = 0; }
}  // namespace dms
