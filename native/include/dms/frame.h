// native/include/dms/frame.h
#pragma once
#include <cstdint>
namespace dms {
// YUV420 planar. Con trỏ do nguồn sở hữu; chỉ hợp lệ tới lần NextFrame kế tiếp.
struct Frame {
  int64_t ts_us = 0;          // dấu thời gian đơn điệu, micro giây
  int width = 0, height = 0;
  const uint8_t* y = nullptr;
  const uint8_t* u = nullptr;
  const uint8_t* v = nullptr;
  int y_stride = 0, uv_stride = 0;
};
}  // namespace dms
