// native/src/features/ear.cpp
#include "dms/features.h"
#include <cmath>
namespace dms {
namespace {
constexpr int kLeftEye[6]  = {33, 160, 158, 133, 153, 144};
constexpr int kRightEye[6] = {362, 385, 387, 263, 373, 380};
inline float Dist(const float* p, int a, int b) {
  const float dx = p[a*3] - p[b*3], dy = p[a*3+1] - p[b*3+1];
  return std::sqrt(dx*dx + dy*dy);
}
}  // namespace

// EAR = (|p2-p6| + |p3-p5|) / (2*|p1-p4|). Là tỉ số nên bất biến tỉ lệ.
float ComputeEAR(const float* pts, bool left) {
  const int* e = left ? kLeftEye : kRightEye;
  const float horiz = Dist(pts, e[0], e[3]);
  if (horiz < 1e-6f) return -1.0f;                  // landmark suy biến
  return (Dist(pts, e[1], e[5]) + Dist(pts, e[2], e[4])) / (2.0f * horiz);
}
}  // namespace dms
