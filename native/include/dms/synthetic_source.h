// native/include/dms/synthetic_source.h
#pragma once
#include <cstdint>
#include <vector>
#include "dms/interfaces.h"

namespace dms {

// Nguồn khung tổng hợp: YUV420 planar với một ellipse sáng làm "mặt". Không
// cần camera, không cần file, không cần phần cứng — nhờ vậy toàn bộ pipeline
// chạy được end-to-end trên host và trong CI.
// Dấu thời gian tăng đều theo fps (thời gian ảo, không phải đồng hồ thật) để
// test tất định.
class SyntheticFrameSource : public IFrameSource {
 public:
  SyntheticFrameSource(int n_frames, int fps, int width = 640, int height = 480);
  bool Open() override;
  bool NextFrame(Frame* out) override;
  void Close() override;

 private:
  void Paint();

  int n_frames_, fps_, width_, height_;
  int index_ = 0;
  bool open_ = false;
  std::vector<uint8_t> y_, u_, v_;
};

}  // namespace dms
