// native/tests/test_calibration.cpp
#include <gtest/gtest.h>
#include "dms/calibration.h"

TEST(Calibrator, NotReadyBeforeMinimumWindow) {
  dms::Calibrator c(/*window_us=*/10'000'000, /*min_samples=*/100);
  for (int i = 0; i < 50; ++i) c.Update(0.30f, i * 33'000);
  EXPECT_FALSE(c.IsReady());
}

TEST(Calibrator, BaselineTracksHighPercentileNotMean) {
  // Nếu lấy trung bình, mấy cái chớp mắt sẽ kéo baseline xuống.
  // Baseline phải là mức mắt-MỞ, tức phân vị cao.
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) {
    const bool blink = (i % 20 == 0);                 // 5% frame là chớp mắt
    c.Update(blink ? 0.08f : 0.32f, i * 33'000);
  }
  ASSERT_TRUE(c.IsReady());
  EXPECT_NEAR(c.OpenBaseline(), 0.32f, 0.02f);
}

TEST(Calibrator, P80ThresholdIsEightyPercentOfOpenBaseline) {
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) c.Update(0.30f, i * 33'000);
  ASSERT_TRUE(c.IsReady());
  EXPECT_NEAR(c.P80Threshold(), 0.30f * 0.8f, 1e-3);
}

TEST(Calibrator, AdaptsToDriverWithNaturallyNarrowEyes) {
  // Hồi quy cho H5: ngưỡng CỨNG 0.2 phân loại sai người mắt hẹp thành đang nhắm.
  dms::Calibrator narrow(10'000'000, 100);
  for (int i = 0; i < 300; ++i) narrow.Update(0.19f, i * 33'000);
  ASSERT_TRUE(narrow.IsReady());
  EXPECT_LT(narrow.P80Threshold(), 0.19f)
      << "ngưỡng phải nằm dưới baseline của chính người này";
  EXPECT_GT(narrow.P80Threshold(), 0.10f)
      << "và không được thấp tới mức không bao giờ kích hoạt";
}

TEST(Calibrator, RejectsSentinelEarValues) {
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) c.Update(-1.0f, i * 33'000);
  EXPECT_FALSE(c.IsReady()) << "EAR lỗi không được tính vào hiệu chuẩn";
}
