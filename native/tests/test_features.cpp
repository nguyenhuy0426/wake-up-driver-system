// native/tests/test_features.cpp
#include <gtest/gtest.h>
#include <vector>
#include "dms/features.h"

// Dựng landmark giả: chỉ 6 điểm mắt cần thiết, phần còn lại là 0.
static std::vector<float> MakeEyeLandmarks(float openness) {
  std::vector<float> pts(468 * 3, 0.0f);
  // chỉ số mắt trái theo quy ước MediaPipe Face Mesh
  const int idx[6] = {33, 160, 158, 133, 153, 144};
  const float w = 0.06f, h = 0.02f * openness;
  const float cx = 0.35f, cy = 0.40f;
  const float coords[6][2] = {{cx - w, cy}, {cx - w/3, cy - h}, {cx + w/3, cy - h},
                              {cx + w, cy}, {cx + w/3, cy + h}, {cx - w/3, cy + h}};
  for (int i = 0; i < 6; ++i) {
    pts[idx[i] * 3 + 0] = coords[i][0];
    pts[idx[i] * 3 + 1] = coords[i][1];
  }
  return pts;
}

TEST(EAR, OpenEyeScoresHigherThanClosedEye) {
  auto open = MakeEyeLandmarks(1.0f);
  auto closed = MakeEyeLandmarks(0.05f);
  EXPECT_GT(dms::ComputeEAR(open.data(), /*left=*/true),
            dms::ComputeEAR(closed.data(), /*left=*/true));
}

TEST(EAR, ScalesInvariantToFaceSize) {
  // EAR là TỈ SỐ nên phải bất biến với khoảng cách camera.
  auto a = MakeEyeLandmarks(1.0f);
  std::vector<float> b = a;
  for (auto& v : b) v *= 2.0f;              // mặt to gấp đôi
  EXPECT_NEAR(dms::ComputeEAR(a.data(), true), dms::ComputeEAR(b.data(), true), 1e-4);
}

TEST(EAR, ReturnsSentinelOnDegenerateLandmarks) {
  std::vector<float> zeros(468 * 3, 0.0f);
  EXPECT_LT(dms::ComputeEAR(zeros.data(), true), 0.0f) << "phải trả giá trị âm báo lỗi";
}

// Dựng landmark giả cho miệng: 4 điểm (13, 14, 61, 291), phần còn lại là 0.
static std::vector<float> MakeMouthLandmarks(float openness) {
  std::vector<float> pts(468 * 3, 0.0f);
  const float w = 0.10f, h = 0.03f * openness;
  const float cx = 0.50f, cy = 0.65f;
  const float coords[4][2] = {{cx, cy - h / 2},  // 13: môi trên
                              {cx, cy + h / 2},  // 14: môi dưới
                              {cx - w, cy},      // 61: khoé trái
                              {cx + w, cy}};     // 291: khoé phải
  const int idx[4] = {13, 14, 61, 291};
  for (int i = 0; i < 4; ++i) {
    pts[idx[i] * 3 + 0] = coords[i][0];
    pts[idx[i] * 3 + 1] = coords[i][1];
  }
  return pts;
}

TEST(MAR, OpenMouthScoresHigherThanClosedMouth) {
  auto open = MakeMouthLandmarks(1.0f);
  auto closed = MakeMouthLandmarks(0.05f);
  EXPECT_GT(dms::ComputeMAR(open.data()), dms::ComputeMAR(closed.data()));
}

TEST(MAR, ReturnsSentinelOnDegenerateLandmarks) {
  std::vector<float> zeros(468 * 3, 0.0f);
  EXPECT_LT(dms::ComputeMAR(zeros.data()), 0.0f) << "phải trả giá trị âm báo lỗi";
}
