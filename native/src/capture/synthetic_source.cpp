// native/src/capture/synthetic_source.cpp
#include "dms/synthetic_source.h"

#include <algorithm>
#include <cstddef>

namespace dms {
namespace {
constexpr uint8_t kBackground = 20;
constexpr uint8_t kFace = 200;
}  // namespace

SyntheticFrameSource::SyntheticFrameSource(int n_frames, int fps, int width, int height)
    : n_frames_(std::max(n_frames, 0)),
      fps_(std::max(fps, 1)),
      width_(std::max(width, 2)),
      height_(std::max(height, 2)) {}

void SyntheticFrameSource::Paint() {
  y_.assign(static_cast<size_t>(width_) * height_, kBackground);
  u_.assign(static_cast<size_t>(width_ / 2) * (height_ / 2), 128);
  v_.assign(static_cast<size_t>(width_ / 2) * (height_ / 2), 128);
  // Ellipse giữa khung, rộng 30% và cao 40% — cùng cỡ với bbox mặt mà
  // detector giả trả về trong test.
  const float cx = width_ * 0.5f, cy = height_ * 0.5f;
  const float rx = width_ * 0.15f, ry = height_ * 0.20f;
  for (int j = 0; j < height_; ++j) {
    const float dy = (j - cy) / ry;
    for (int i = 0; i < width_; ++i) {
      const float dx = (i - cx) / rx;
      if (dx * dx + dy * dy <= 1.0f)
        y_[static_cast<size_t>(j) * width_ + i] = kFace;
    }
  }
}

bool SyntheticFrameSource::Open() {
  Paint();
  index_ = 0;
  open_ = true;
  return true;
}

bool SyntheticFrameSource::NextFrame(Frame* out) {
  if (!open_ || !out || index_ >= n_frames_) return false;
  out->ts_us = static_cast<int64_t>(index_) * (1'000'000 / fps_);
  out->width = width_;
  out->height = height_;
  out->y = y_.data();
  out->u = u_.data();
  out->v = v_.data();
  out->y_stride = width_;
  out->uv_stride = width_ / 2;
  ++index_;
  return true;
}

void SyntheticFrameSource::Close() { open_ = false; }

}  // namespace dms
