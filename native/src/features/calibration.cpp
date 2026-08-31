// native/src/features/calibration.cpp
#include "dms/calibration.h"
#include <algorithm>
#include <vector>
namespace dms {

void Calibrator::Update(float ear, int64_t ts_us) {
  if (ear <= 0.0f) return;                        // bỏ giá trị sentinel/lỗi
  samples_.emplace_back(ts_us, ear);
  while (!samples_.empty() && ts_us - samples_.front().first > window_us_)
    samples_.pop_front();
}

// Phân vị 85, KHÔNG phải trung bình: chớp mắt chiếm ~5-10% số frame và sẽ
// kéo trung bình xuống, làm baseline thấp giả và ngưỡng quá nhạy.
float Calibrator::OpenBaseline() const {
  if (samples_.empty()) return 0.0f;
  std::vector<float> v;
  v.reserve(samples_.size());
  for (const auto& s : samples_) v.push_back(s.second);
  const size_t k = static_cast<size_t>(v.size() * 0.85);
  std::nth_element(v.begin(), v.begin() + k, v.end());
  return v[k];
}
}  // namespace dms
