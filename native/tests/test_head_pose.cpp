// native/tests/test_head_pose.cpp
#include <gtest/gtest.h>
#include <cmath>
#include <vector>
#include "dms/head_pose.h"

namespace {

// Mặt chính diện chuẩn trong hệ toạ độ crop 0..1. Chỉ các chỉ số mà
// EstimateHeadPose dùng mới có nghĩa; phần còn lại để 0.
std::vector<float> FrontalFace() {
  std::vector<float> p(468 * 3, 0.0f);
  auto set = [&p](int i, float x, float y) { p[i * 3] = x; p[i * 3 + 1] = y; };
  set(10, 0.50f, 0.15f);   // trán
  set(33, 0.30f, 0.40f);   // đuôi mắt trái
  set(263, 0.70f, 0.40f);  // đuôi mắt phải
  set(1, 0.50f, 0.55f);    // chóp mũi
  set(152, 0.50f, 0.85f);  // cằm
  return p;
}

void MoveNoseX(std::vector<float>* p, float x) { (*p)[1 * 3] = x; }

}  // namespace

TEST(HeadPose, FrontalFaceIsNearZero) {
  const auto p = FrontalFace();
  const dms::HeadPose hp = dms::EstimateHeadPose(p.data());
  ASSERT_TRUE(hp.valid);
  EXPECT_NEAR(hp.yaw_deg, 0.0f, 5.0f);
  EXPECT_NEAR(hp.pitch_deg, 0.0f, 5.0f);
}

TEST(HeadPose, NoseTowardRightEyeGivesPositiveYawPastThreshold) {
  auto p = FrontalFace();
  MoveNoseX(&p, 0.60f);  // lệch 0.10 trên khoảng mắt 0.40 => asin(0.5) = 30°
  const dms::HeadPose hp = dms::EstimateHeadPose(p.data());
  ASSERT_TRUE(hp.valid);
  EXPECT_GT(hp.yaw_deg, 25.0f);
}

TEST(HeadPose, YawIsAntisymmetricAboutTheEyeMidpoint) {
  auto right = FrontalFace();
  MoveNoseX(&right, 0.60f);
  auto left = FrontalFace();
  MoveNoseX(&left, 0.40f);
  EXPECT_NEAR(dms::EstimateHeadPose(right.data()).yaw_deg,
              -dms::EstimateHeadPose(left.data()).yaw_deg, 1e-3);
}

TEST(HeadPose, MoreForeheadThanChinMeansLookingDown) {
  // Cúi xuống: camera thấy nhiều trán hơn, đoạn trán–mắt dài ra so với
  // đoạn mắt–cằm. Đây là tín hiệu head_down mà FSM dùng.
  auto p = FrontalFace();
  p[10 * 3 + 1] = 0.05f;   // trán xa mắt hơn  => upper = 0.35
  p[152 * 3 + 1] = 0.65f;  // cằm gần mắt hơn  => lower = 0.25
  const dms::HeadPose hp = dms::EstimateHeadPose(p.data());
  ASSERT_TRUE(hp.valid);
  EXPECT_GT(hp.pitch_deg, 20.0f);
}

TEST(HeadPose, MoreChinThanForeheadMeansLookingUp) {
  auto p = FrontalFace();
  p[10 * 3 + 1] = 0.25f;   // upper = 0.15
  p[152 * 3 + 1] = 0.95f;  // lower = 0.55
  const dms::HeadPose hp = dms::EstimateHeadPose(p.data());
  ASSERT_TRUE(hp.valid);
  EXPECT_LT(hp.pitch_deg, -20.0f);
}

TEST(HeadPose, DegenerateLandmarksAreInvalidNotZeroDegrees) {
  // Toàn 0 là mesh hỏng. Trả 0° "chính diện" sẽ nói dối FSM rằng đầu đang
  // thẳng, che mất trạng thái head_down thật.
  const std::vector<float> zeros(468 * 3, 0.0f);
  const dms::HeadPose hp = dms::EstimateHeadPose(zeros.data());
  EXPECT_FALSE(hp.valid);
}

TEST(HeadPose, ClampsInsteadOfReturningNanOnExtremeLandmarks) {
  auto p = FrontalFace();
  MoveNoseX(&p, 5.0f);  // vô lý, nhưng NaN sẽ đầu độc mọi so sánh trong FSM
  const dms::HeadPose hp = dms::EstimateHeadPose(p.data());
  ASSERT_TRUE(hp.valid);
  EXPECT_FALSE(std::isnan(hp.yaw_deg));
  EXPECT_LE(hp.yaw_deg, 90.0f);
}
