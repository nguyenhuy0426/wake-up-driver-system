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
  // DMS-06: khoảng cách BYTE giữa hai mẫu sắc độ liền kề trong cùng một hàng.
  // I420 rời mặt phẳng cho 1; NV12/NV21 xen kẽ UVUV cho 2, và đó là thứ
  // AImage_getPlanePixelStride trả về trên phần lớn thiết bị Android. Mặc
  // định 1 để mọi nguồn cũ (synthetic, test) giữ nguyên hành vi.
  int uv_pixel_stride = 1;
};
}  // namespace dms
