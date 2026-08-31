// native/src/features/mar.cpp
#include "dms/features.h"
#include <cmath>
namespace dms {
namespace {
// Quy ước chỉ số MediaPipe Face Mesh cho miệng:
//   13  = điểm giữa môi trên (upper inner lip)
//   14  = điểm giữa môi dưới (lower inner lip)
//   61  = khoé miệng trái (left mouth corner)
//   291 = khoé miệng phải (right mouth corner)
// MAR = dist(13, 14) / dist(61, 291). Là tỉ số nên bất biến với
// khoảng cách camera; sentinel -1.0f khi landmark suy biến.
constexpr int kUpperLip = 13;
constexpr int kLowerLip = 14;
constexpr int kMouthLeft = 61;
constexpr int kMouthRight = 291;
inline float Dist(const float* p, int a, int b) {
  const float dx = p[a*3] - p[b*3], dy = p[a*3+1] - p[b*3+1];
  return std::sqrt(dx*dx + dy*dy);
}
}  // namespace

float ComputeMAR(const float* pts) {
  const float width = Dist(pts, kMouthLeft, kMouthRight);
  if (width < 1e-6f) return -1.0f;                  // landmark suy biến
  return Dist(pts, kUpperLip, kLowerLip) / width;
}
}  // namespace dms
