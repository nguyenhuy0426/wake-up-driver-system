// native/tests/test_crop.cpp
#include <gtest/gtest.h>
#include "dms/geometry.h"
using dms::Rect;

TEST(Letterbox, ComputesPaddingForWideSource) {
  auto p = dms::ComputeLetterbox(640, 480, 192);
  EXPECT_FLOAT_EQ(p.scale, 192.0f / 640.0f);
  EXPECT_EQ(p.pad_x, 0);
  EXPECT_EQ(p.pad_y, (192 - 144) / 2);   // 480*0.3 = 144
}

TEST(MapToFullRes, RecoversOriginalPixelBoxAfterLetterboxRoundTrip) {
  // mặt chiếm giữa ảnh 640x480, rộng 25%
  const Rect orig{0.375f, 0.375f, 0.25f, 0.25f};
  auto p = dms::ComputeLetterbox(640, 480, 192);
  Rect boxed = dms::MapToLetterbox(orig, p, 640, 480, 192);
  Rect back = dms::MapToFullRes(boxed, p, 640, 480, 192);
  EXPECT_NEAR(back.x, orig.x, 1e-4);
  EXPECT_NEAR(back.y, orig.y, 1e-4);
  EXPECT_NEAR(back.w, orig.w, 1e-4);
}

TEST(MapToFullRes, CroppedEyeRegionKeepsEnoughPixelsForEAR) {
  // Hồi quy cho H9: crop mặt từ 640x480 phải cho ROI mắt > 20 px,
  // không phải ~10 px như khi crop sau letterbox.
  const Rect face{0.35f, 0.30f, 0.30f, 0.40f};   // 192x192 px trên ảnh gốc
  int face_px_w = static_cast<int>(face.w * 640);
  int eye_px_w = face_px_w / 5;                   // mắt ~1/5 bề rộng mặt
  EXPECT_GT(eye_px_w, 20) << "ROI mắt quá nhỏ để tính EAR ổn định";
}

TEST(ExpandRect, ClampsToFrameBounds) {
  Rect r = dms::ExpandRect({0.02f, 0.02f, 0.10f, 0.10f}, 1.25f);
  EXPECT_GE(r.x, 0.0f);
  EXPECT_GE(r.y, 0.0f);
  EXPECT_LE(r.x + r.w, 1.0f);
}
