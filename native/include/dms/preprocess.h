// native/include/dms/preprocess.h
#pragma once
#include <cstddef>

#include "dms/frame.h"
#include "dms/geometry.h"

namespace dms {

// YUV420 planar -> RGB float [0,1], bố cục HWC, dài dst*dst*3.
// Thu nhỏ bằng TRUNG BÌNH VÙNG, không phải láng giềng gần nhất. Lý do cũ ("lọc
// làm nhoè cạnh mí mắt") bị dữ liệu bác bỏ: trên 317 khung ban ngày có nhãn,
// trung bình vùng tách EAR mở/nhắm +0.085 so với +0.069; trên khung tối, láng
// giềng gần nhất cho BlazeFace thấy mặt 3%, trung bình vùng 100%.

// Letterbox toàn khung về dst x dst, giữ tỉ lệ, viền đệm màu đen.
// Dùng cho DETECTOR (BlazeFace) vì nó cần thấy cả khung.
void LetterboxToRgb(const Frame& f, int dst, float* out);

// Crop theo rect chuẩn hoá TRÊN FRAME GỐC rồi resize về dst x dst.
// Dùng cho MESH. Phải crop từ full-res, không phải từ ảnh đã letterbox: ở
// 192x192 vùng mắt chỉ còn ~10 px và EAR mất hết ý nghĩa (H9).
// Rect tràn biên bị kẹp; rect suy biến trả false và KHÔNG ghi vào out.
bool CropToRgb(const Frame& f, const Rect& r, int dst, float* out);

// Kéo dải độ sáng của ROI mặt (RGB [0,1], HWC, `pixels` điểm) theo phân vị
// 1/99 của chính nó, rồi gamma. Gọi trước mesh.
void NormalizeRoiContrast(float* rgb, size_t pixels, float gamma);

}  // namespace dms
