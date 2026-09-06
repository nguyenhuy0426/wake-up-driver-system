// native/include/dms/preprocess.h
#pragma once
#include "dms/frame.h"
#include "dms/geometry.h"

namespace dms {

// YUV420 planar -> RGB float [0,1], bố cục HWC, dài dst*dst*3.
// Lấy mẫu láng giềng gần nhất: rẻ và không nhân/chia trên A72, và một bộ lọc
// song tuyến làm nhoè chính các cạnh mí mắt mà EAR dựa vào.

// Letterbox toàn khung về dst x dst, giữ tỉ lệ, viền đệm màu đen.
// Dùng cho DETECTOR (BlazeFace) vì nó cần thấy cả khung.
void LetterboxToRgb(const Frame& f, int dst, float* out);

// Crop theo rect chuẩn hoá TRÊN FRAME GỐC rồi resize về dst x dst.
// Dùng cho MESH. Phải crop từ full-res, không phải từ ảnh đã letterbox: ở
// 192x192 vùng mắt chỉ còn ~10 px và EAR mất hết ý nghĩa (H9).
// Rect tràn biên bị kẹp; rect suy biến trả false và KHÔNG ghi vào out.
bool CropToRgb(const Frame& f, const Rect& r, int dst, float* out);

}  // namespace dms
