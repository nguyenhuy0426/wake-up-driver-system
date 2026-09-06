// native/src/features/head_pose.cpp
#include "dms/head_pose.h"

#include <algorithm>
#include <cmath>

namespace dms {
namespace {

// Chỉ số MediaPipe Face Mesh.
constexpr int kForehead = 10;
constexpr int kEyeL = 33;    // đuôi mắt trái
constexpr int kEyeR = 263;   // đuôi mắt phải
constexpr int kNose = 1;
constexpr int kChin = 152;

// Tỉ lệ (trán–mắt)/(mắt–cằm) của khuôn mặt nhìn thẳng. Xấp xỉ quy tắc chia
// ba của khuôn mặt: hairline–chân mày ~1 phần, mắt–cằm ~2 phần.
constexpr float kNeutralRatio = 5.0f / 9.0f;
constexpr float kPitchGainDeg = 90.0f;
constexpr float kRadToDeg = 57.29578f;

inline float X(const float* p, int i) { return p[i * 3]; }
inline float Y(const float* p, int i) { return p[i * 3 + 1]; }

}  // namespace

HeadPose EstimateHeadPose(const float* pts) {
  HeadPose hp;
  if (!pts) return hp;

  const float eye_span = X(pts, kEyeR) - X(pts, kEyeL);
  if (std::fabs(eye_span) < 1e-4f) return hp;          // mesh hỏng

  const float eye_mid_x = 0.5f * (X(pts, kEyeL) + X(pts, kEyeR));
  const float eye_y = 0.5f * (Y(pts, kEyeL) + Y(pts, kEyeR));
  const float upper = eye_y - Y(pts, kForehead);
  const float lower = Y(pts, kChin) - eye_y;
  if (upper <= 1e-4f || lower <= 1e-4f) return hp;     // trán/cằm suy biến

  // Kẹp trước asin: landmark rác cho |sin| > 1 và asin trả NaN, mà NaN làm
  // mọi so sánh ngưỡng trong FSM trả false — im lặng đúng lúc cần báo.
  const float s = std::clamp(2.0f * (X(pts, kNose) - eye_mid_x) / eye_span, -1.0f, 1.0f);
  hp.yaw_deg = std::asin(s) * kRadToDeg;

  const float r = upper / lower;
  hp.pitch_deg = kPitchGainDeg * (r - kNeutralRatio) / (r + kNeutralRatio);
  hp.valid = true;
  return hp;
}

}  // namespace dms
