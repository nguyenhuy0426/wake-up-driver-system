// native/include/dms/geometry.h
#pragma once
#include <algorithm>
namespace dms {
struct Rect { float x, y, w, h; };            // chuẩn hoá 0..1 theo frame gốc
struct LetterboxParams { float scale; int pad_x, pad_y, out; };

inline LetterboxParams ComputeLetterbox(int src_w, int src_h, int dst) {
  const float scale = std::min(static_cast<float>(dst) / src_w,
                               static_cast<float>(dst) / src_h);
  const int nw = static_cast<int>(src_w * scale);
  const int nh = static_cast<int>(src_h * scale);
  return {scale, (dst - nw) / 2, (dst - nh) / 2, dst};
}

inline Rect MapToLetterbox(const Rect& r, const LetterboxParams& p,
                           int src_w, int src_h, int dst) {
  const float d = static_cast<float>(dst);
  return {(r.x * src_w * p.scale + p.pad_x) / d, (r.y * src_h * p.scale + p.pad_y) / d,
          (r.w * src_w * p.scale) / d,           (r.h * src_h * p.scale) / d};
}

// Nghịch đảo của MapToLetterbox. Detector chạy trên ảnh 192x192 nhưng crop
// PHẢI lấy từ frame gốc, nếu không ROI mắt còn quá ít pixel để tính EAR (H9).
inline Rect MapToFullRes(const Rect& r, const LetterboxParams& p,
                         int src_w, int src_h, int dst) {
  const float d = static_cast<float>(dst);
  return {(r.x * d - p.pad_x) / (src_w * p.scale), (r.y * d - p.pad_y) / (src_h * p.scale),
          (r.w * d) / (src_w * p.scale),           (r.h * d) / (src_h * p.scale)};
}

inline Rect ExpandRect(const Rect& r, float factor) {
  const float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
  float nw = r.w * factor, nh = r.h * factor;
  float nx = std::clamp(cx - nw * 0.5f, 0.0f, 1.0f);
  float ny = std::clamp(cy - nh * 0.5f, 0.0f, 1.0f);
  nw = std::min(nw, 1.0f - nx);
  nh = std::min(nh, 1.0f - ny);
  return {nx, ny, nw, nh};
}
}  // namespace dms
