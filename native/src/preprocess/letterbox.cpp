// native/src/preprocess/letterbox.cpp
#include "dms/preprocess.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>
namespace dms {
namespace {
// BT.601 dải giới hạn (Y 16-235). Camera Android trả về đúng dải này; coi Y
// là 0-255 sẽ làm ảnh xám bệch và đẩy lệch mọi ngưỡng đã hiệu chuẩn.
inline float Clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
void YuvToRgb(float y, float u, float v, float* out) {
  const float yy = 1.164f * (y - 16.0f);
  const float cu = u - 128.0f;
  const float cv = v - 128.0f;
  out[0] = Clamp01((yy + 1.596f * cv) / 255.0f);
  out[1] = Clamp01((yy - 0.813f * cv - 0.391f * cu) / 255.0f);
  out[2] = Clamp01((yy + 2.018f * cu) / 255.0f);
}

// Một khoảng nguồn [lo, hi) cho mỗi pixel đích dọc một trục.
struct Span {
  int lo, hi;
};

// Pixel đích k phủ đoạn nguồn [origin + k*len/dst, origin + (k+1)*len/dst),
// luôn ít nhất một pixel (khi phóng to) và không bao giờ vượt `limit`.
std::vector<Span> Spans(int origin, int len, int dst, int limit) {
  std::vector<Span> s(static_cast<size_t>(dst));
  for (int k = 0; k < dst; ++k) {
    const int lo = std::min(origin + static_cast<int>(static_cast<int64_t>(k) * len / dst), limit - 1);
    const int hi = origin + static_cast<int>(static_cast<int64_t>(k + 1) * len / dst);
    s[static_cast<size_t>(k)] = {lo, std::clamp(hi, lo + 1, limit)};
  }
  return s;
}

// Trung bình Y, U, V trên hộp nguồn rồi mới đổi màu. Ảnh thiếu sáng thì mỗi
// pixel lẻ gần như là nhiễu: nhặt một pixel (láng giềng gần nhất) cho BlazeFace
// thấy mặt 3% số khung tối đo trên RPi4, trung bình vùng thấy 100%. Phép đổi
// màu tuyến tính nên trung bình YUV rồi đổi = đổi rồi trung bình (trừ phần
// kẹp), mà cộng byte thì rẻ hơn nhiều.
void BoxToRgb(const Frame& f, const Span& sx, const Span& sy, float* out) {
  uint32_t ysum = 0;
  for (int y = sy.lo; y < sy.hi; ++y) {
    const uint8_t* row = f.y + static_cast<size_t>(y) * f.y_stride;
    for (int x = sx.lo; x < sx.hi; ++x) ysum += row[x];
  }
  // Mẫu sắc độ thứ (x/2) của hàng (y/2) cách đầu hàng đúng (x/2)*pixel_stride
  // byte. Coi pixel stride luôn là 1 trên buffer NV12 sẽ đọc mẫu V làm U.
  uint32_t usum = 0, vsum = 0, cn = 0;
  for (int cy = sy.lo / 2; cy <= (sy.hi - 1) / 2; ++cy) {
    for (int cx = sx.lo / 2; cx <= (sx.hi - 1) / 2; ++cx) {
      const size_t ci = static_cast<size_t>(cy) * f.uv_stride +
                        static_cast<size_t>(cx) * f.uv_pixel_stride;
      usum += f.u[ci];
      vsum += f.v[ci];
      ++cn;
    }
  }
  const float n = static_cast<float>((sx.hi - sx.lo) * (sy.hi - sy.lo));
  YuvToRgb(ysum / n, usum / static_cast<float>(cn), vsum / static_cast<float>(cn), out);
}
}  // namespace
void LetterboxToRgb(const Frame& f, int dst, float* out) {
  if (dst <= 0 || f.width <= 0 || f.height <= 0 || !f.y || !f.u || !f.v) return;
  const LetterboxParams p = ComputeLetterbox(f.width, f.height, dst);
  const int nw = std::max(1, static_cast<int>(f.width * p.scale));
  const int nh = std::max(1, static_cast<int>(f.height * p.scale));
  const std::vector<Span> xs = Spans(0, f.width, nw, f.width);
  const std::vector<Span> ys = Spans(0, f.height, nh, f.height);
  for (int j = 0; j < dst; ++j) {
    const int sy_l = j - p.pad_y;
    for (int i = 0; i < dst; ++i) {
      float* px = out + (static_cast<size_t>(j) * dst + i) * 3;
      const int sx_l = i - p.pad_x;
      if (sx_l < 0 || sx_l >= nw || sy_l < 0 || sy_l >= nh) {
        px[0] = px[1] = px[2] = 0.0f;   // viền đệm
        continue;
      }
      BoxToRgb(f, xs[static_cast<size_t>(sx_l)], ys[static_cast<size_t>(sy_l)], px);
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
  const std::vector<Span> xs = Spans(x0, bw, dst, f.width);
  const std::vector<Span> ys = Spans(y0, bh, dst, f.height);
  for (int j = 0; j < dst; ++j)
    for (int i = 0; i < dst; ++i)
      BoxToRgb(f, xs[static_cast<size_t>(i)], ys[static_cast<size_t>(j)],
               out + (static_cast<size_t>(j) * dst + i) * 3);
  return true;
}
}  // namespace dms
