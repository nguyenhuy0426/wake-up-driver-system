// native/src/preprocess/letterbox.cpp
#include "dms/preprocess.h"

#include <algorithm>
#include <cstddef>

namespace dms {
namespace {

// BT.601 dải giới hạn (Y 16-235). Camera Android trả về đúng dải này; coi Y
// là 0-255 sẽ làm ảnh xám bệch và đẩy lệch mọi ngưỡng đã hiệu chuẩn.
inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

void YuvPixelToRgb(const Frame& f, int x, int y, float* out) {
  const float yy = 1.164f * (f.y[static_cast<size_t>(y) * f.y_stride + x] - 16.0f);
  // Mẫu sắc độ thứ (x/2) của hàng (y/2) cách đầu hàng đúng (x/2)*pixel_stride
  // byte. Coi pixel stride luôn là 1 trên buffer NV12 sẽ đọc mẫu V làm U.
  const size_t ci = static_cast<size_t>(y / 2) * f.uv_stride +
                    static_cast<size_t>(x / 2) * f.uv_pixel_stride;
  const float cu = f.u[ci] - 128.0f;
  const float cv = f.v[ci] - 128.0f;
  out[0] = Clamp01((yy + 1.596f * cv) / 255.0f);
  out[1] = Clamp01((yy - 0.813f * cv - 0.391f * cu) / 255.0f);
  out[2] = Clamp01((yy + 2.018f * cu) / 255.0f);
}

}  // namespace

void LetterboxToRgb(const Frame& f, int dst, float* out) {
  if (dst <= 0 || f.width <= 0 || f.height <= 0 || !f.y || !f.u || !f.v) return;
  const LetterboxParams p = ComputeLetterbox(f.width, f.height, dst);
  const int nw = static_cast<int>(f.width * p.scale);
  const int nh = static_cast<int>(f.height * p.scale);
  for (int j = 0; j < dst; ++j) {
    const int sy_l = j - p.pad_y;
    for (int i = 0; i < dst; ++i) {
      float* px = out + (static_cast<size_t>(j) * dst + i) * 3;
      const int sx_l = i - p.pad_x;
      if (sx_l < 0 || sx_l >= nw || sy_l < 0 || sy_l >= nh) {
        px[0] = px[1] = px[2] = 0.0f;   // viền đệm
        continue;
      }
      const int sx = std::min(static_cast<int>(sx_l / p.scale), f.width - 1);
      const int sy = std::min(static_cast<int>(sy_l / p.scale), f.height - 1);
      YuvPixelToRgb(f, sx, sy, px);
    }
  }
}

bool CropToRgb(const Frame& f, const Rect& r, int dst, float* out) {
  if (dst <= 0 || f.width <= 0 || f.height <= 0 || !f.y || !f.u || !f.v) return false;
  const int x0 = std::clamp(static_cast<int>(r.x * f.width), 0, f.width - 1);
  const int y0 = std::clamp(static_cast<int>(r.y * f.height), 0, f.height - 1);
  const int bw = std::min(static_cast<int>(r.w * f.width), f.width - x0);
  const int bh = std::min(static_cast<int>(r.h * f.height), f.height - y0);
  if (bw < 1 || bh < 1) return false;   // rect suy biến: không ghi gì cả
  for (int j = 0; j < dst; ++j) {
    const int sy = std::min(y0 + static_cast<int>((j + 0.5f) * bh / dst), f.height - 1);
    for (int i = 0; i < dst; ++i) {
      const int sx = std::min(x0 + static_cast<int>((i + 0.5f) * bw / dst), f.width - 1);
      YuvPixelToRgb(f, sx, sy, out + (static_cast<size_t>(j) * dst + i) * 3);
    }
  }
  return true;
}

}  // namespace dms
