// dms/features.h — Facial feature metrics (EAR/MAR) trên landmark MediaPipe Face Mesh.
#pragma once

namespace dms {

// Eye Aspect Ratio: (|p2-p6| + |p3-p5|) / (2*|p1-p4|) trên 6 điểm mắt
// theo quy ước MediaPipe Face Mesh. Trả về -1.0f nếu landmark suy biến.
// left=true dùng mắt trái, false dùng mắt phải.
float ComputeEAR(const float* pts, bool left);

// Mouth Aspect Ratio: khoảng cách môi trên-dưới chia chiều rộng miệng,
// theo quy ước MediaPipe Face Mesh. Trả về -1.0f nếu landmark suy biến.
float ComputeMAR(const float* pts);

}  // namespace dms
