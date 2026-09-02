// native/src/features/perclos.cpp
#include "dms/perclos.h"
namespace dms {

void Perclos::Update(float ear, float threshold, int64_t ts_us) {
  const bool measured = ear > 0.0f;
  samples_.push_back({ts_us, measured && ear < threshold, measured});
  while (samples_.size() > 1 && ts_us - samples_.front().ts_us > window_us_)
    samples_.pop_front();
}

// Mỗi mẫu nắm giữ khoảng thời gian tới mẫu KẾ TIẾP. Mẫu cuối không có khoảng
// nào — nó chưa biết mình kéo dài bao lâu. Mẫu không đo được cũng không nắm
// khoảng nào: thời gian mù không được quy cho mở lẫn nhắm, nó bị loại khỏi
// mẫu số. Quy nhầm cho "nhắm" đẻ ra CRITICAL giả; quy nhầm cho "mở" pha
// loãng PERCLOS và giấu mất cơn buồn ngủ thật.
Perclos::Sum Perclos::Accumulate() const {
  Sum sum;
  for (size_t i = 0; i + 1 < samples_.size(); ++i) {
    if (!samples_[i].measured) continue;
    const int64_t dt = samples_[i + 1].ts_us - samples_[i].ts_us;
    sum.total_us += dt;
    if (samples_[i].closed) sum.closed_us += dt;
  }
  return sum;
}

float Perclos::Value() const {
  const Sum sum = Accumulate();
  if (sum.total_us <= 0) return 0.0f;
  return static_cast<float>(sum.closed_us) / static_cast<float>(sum.total_us);
}

bool Perclos::HasFullWindow() const { return Accumulate().total_us >= window_us_; }

float Perclos::LongestClosureSec() const {
  int64_t best = 0, run = 0;
  for (size_t i = 0; i + 1 < samples_.size(); ++i) {
    if (!samples_[i].measured) {   // chuỗi nhắm bị cắt bởi khoảng mù
      run = 0;
      continue;
    }
    if (samples_[i].closed) {
      run += samples_[i + 1].ts_us - samples_[i].ts_us;
      if (run > best) best = run;
    } else {
      run = 0;
    }
  }
  return static_cast<float>(best) / 1e6f;
}

void Perclos::Reset() { samples_.clear(); }
}  // namespace dms
