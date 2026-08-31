// dms/calibration.h
#pragma once
#include <cstdint>
#include <deque>
#include <utility>
namespace dms {
// Học mức EAR mắt-mở của TỪNG tài xế. PERCLOS P80 chỉ có nghĩa khi so với
// baseline riêng của người đó — ngưỡng cứng 0.2 phân loại sai người mắt hẹp (H5).
class Calibrator {
 public:
  Calibrator(int64_t window_us, size_t min_samples)
      : window_us_(window_us), min_samples_(min_samples) {}
  void Update(float ear, int64_t ts_us);
  bool IsReady() const { return samples_.size() >= min_samples_; }
  float OpenBaseline() const;      // phân vị 85 của EAR quan sát được
  float P80Threshold() const { return OpenBaseline() * 0.8f; }
  void Reset() { samples_.clear(); }
 private:
  int64_t window_us_;
  size_t min_samples_;
  std::deque<std::pair<int64_t, float>> samples_;
};
}  // namespace dms
