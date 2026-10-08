// native/src/preprocess/crop.cpp
// CropToRgb nằm cùng letterbox.cpp (chung bộ trung bình YUV). File này giữ
// phần xử lý RIÊNG của ROI mặt sau khi crop: chuẩn hoá tương phản cho mesh.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "dms/preprocess.h"

namespace dms {
namespace {

// Mịn hơn 8 bit: sau trung bình vùng giá trị là số thực, và ROI tối chỉ trải
// vài mức xám — histogram 256 ô làm lệch phân vị tới ~5% dải sáng.
constexpr int kBins = 4096;
constexpr int kLut = 1024;
// Dải sáng hẹp hơn mức này là ROI phẳng: không có tương phản để kéo, chỉ có
// nhiễu lượng tử hoá — kéo nó ra là vẽ một khuôn mặt ma cho mesh.
constexpr float kMinRange = 2.0f / 255.0f;

inline float Luma(const float* p) { return (p[0] + p[1] + p[2]) / 3.0f; }

// Phân vị qua histogram: 37k điểm mỗi khung, sắp xếp là phí trên A72.
float Percentile(const std::array<uint32_t, kBins>& hist, size_t n, float q) {
  const double target = q * static_cast<double>(n);
  double acc = 0.0;
  for (int b = 0; b < kBins; ++b) {
    acc += hist[static_cast<size_t>(b)];
    if (acc >= target) return static_cast<float>(b) / (kBins - 1);
  }
  return 1.0f;
}

}  // namespace

// Mesh được huấn luyện trên ảnh phơi sáng bình thường. Mặt ngược sáng buổi tối
// chỉ chiếm vài mức xám dưới đáy; kéo dải THEO CHÍNH ROI (không theo cả khung,
// nơi cửa sổ sáng chiếm hết dải) đưa nó về miền model quen. Đo trên RPi4:
// presence qua cổng 72% -> 100% ở khung tối, tách EAR ban ngày +0.085 -> +0.096.
void NormalizeRoiContrast(float* rgb, size_t pixels, float gamma) {
  if (rgb == nullptr || pixels == 0 || !(gamma > 0.0f)) return;
  std::array<uint32_t, kBins> hist{};
  for (size_t i = 0; i < pixels; ++i) {
    const float l = std::clamp(Luma(rgb + i * 3), 0.0f, 1.0f);
    ++hist[static_cast<size_t>(std::lround(l * (kBins - 1)))];
  }
  const float lo = Percentile(hist, pixels, 0.01f);
  const float hi = Percentile(hist, pixels, 0.99f);
  if (hi - lo < kMinRange) return;

  std::array<float, kLut> lut{};
  for (int k = 0; k < kLut; ++k)
    lut[static_cast<size_t>(k)] = std::pow(static_cast<float>(k) / (kLut - 1), gamma);
  const float inv = 1.0f / (hi - lo);
  for (size_t i = 0; i < pixels * 3; ++i) {
    const float t = std::clamp((rgb[i] - lo) * inv, 0.0f, 1.0f);
    rgb[i] = lut[static_cast<size_t>(std::lround(t * (kLut - 1)))];
  }
}

}  // namespace dms
