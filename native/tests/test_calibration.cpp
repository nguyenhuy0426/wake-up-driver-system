// native/tests/test_calibration.cpp
#include <gtest/gtest.h>
#include <limits>
#include "dms/calibration.h"

TEST(Calibrator, NotReadyBeforeMinimumWindow) {
  dms::Calibrator c(/*window_us=*/10'000'000, /*min_samples=*/100);
  for (int i = 0; i < 50; ++i) c.Feed(0.30f, /*learning_allowed=*/true, i * 33'000);
  EXPECT_FALSE(c.IsReady());
}

TEST(Calibrator, BaselineTracksHighPercentileNotMean) {
  // Nếu lấy trung bình, mấy cái chớp mắt sẽ kéo baseline xuống.
  // Baseline phải là mức mắt-MỞ, tức phân vị cao.
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) {
    const bool blink = (i % 20 == 0);                 // 5% frame là chớp mắt
    c.Feed(blink ? 0.08f : 0.32f, /*learning_allowed=*/true, i * 33'000);
  }
  ASSERT_TRUE(c.IsReady());
  EXPECT_NEAR(c.OpenBaseline(), 0.32f, 0.02f);
}

TEST(Calibrator, ClosedThresholdIsClosedRatioOfOpenBaseline) {
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) c.Feed(0.30f, /*learning_allowed=*/true, i * 33'000);
  ASSERT_TRUE(c.IsReady());
  EXPECT_NEAR(c.P80Threshold(), 0.30f * dms::Calibrator::kClosedEarRatio, 1e-3);
}

// Regression from real RPi4 camera frames (tools/eval, 147 labelled frames,
// one driver, two sessions). With threshold = 0.8 x baseline, open eyes that
// look down at the dashboard (EAR 0.218 against a 0.288 baseline) counted as
// CLOSED: 17 of 141 open frames, which drove PERCLOS to CRITICAL with the
// eyes open. Closed eyes on the same session peaked at 0.164.
TEST(Calibrator, DownwardGlanceIsNotAClosedEye) {
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) c.Feed(0.288f, /*learning_allowed=*/true, i * 33'000);
  ASSERT_TRUE(c.IsReady());
  EXPECT_GT(0.218f, c.P80Threshold()) << "open eye looking down must stay open";
  EXPECT_LT(0.164f, c.P80Threshold()) << "a real closed eye must still count as closed";
}

TEST(Calibrator, AdaptsToDriverWithNaturallyNarrowEyes) {
  // Hồi quy cho H5: ngưỡng CỨNG 0.2 phân loại sai người mắt hẹp thành đang nhắm.
  dms::Calibrator narrow(10'000'000, 100);
  for (int i = 0; i < 300; ++i) narrow.Feed(0.19f, /*learning_allowed=*/true, i * 33'000);
  ASSERT_TRUE(narrow.IsReady());
  EXPECT_LT(narrow.P80Threshold(), 0.19f)
      << "ngưỡng phải nằm dưới baseline của chính người này";
  EXPECT_GT(narrow.P80Threshold(), 0.10f)
      << "và không được thấp tới mức không bao giờ kích hoạt";
}

TEST(Calibrator, RejectsSentinelEarValues) {
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) c.Feed(-1.0f, /*learning_allowed=*/true, i * 33'000);
  EXPECT_FALSE(c.IsReady()) << "EAR lỗi không được tính vào hiệu chuẩn";
}

// ---------------------------------------------------------------------------
// DMS-01: readiness cũ không được sống mãi khi phép đo đã ngừng.
// ---------------------------------------------------------------------------

TEST(Calibrator, ReadinessExpiresWhenMeasurementsStop) {
  dms::Calibrator c(10'000'000, 100, /*stale_us=*/2'000'000);
  for (int i = 0; i < 300; ++i) c.Feed(0.30f, true, i * 33'000);
  ASSERT_TRUE(c.IsReady());

  // Camera mù: frame vẫn tới nhưng không frame nào đo được. Trước đây
  // Calibrator không hề được gọi nên IsReady() giữ nguyên true vĩnh viễn,
  // và pipeline tiếp tục phát OK trên một phép đo không còn tồn tại.
  const int64_t t0 = 300 * 33'000;
  c.Feed(-1.0f, true, t0 + 1'000'000);
  EXPECT_TRUE(c.IsReady()) << "mù ngắn hơn stale_us chưa phải mất hiệu chuẩn";
  c.Feed(-1.0f, true, t0 + 2'500'000);
  EXPECT_FALSE(c.IsReady()) << "mù quá stale_us thì hiệu chuẩn phải hết hạn";
}

TEST(Calibrator, RejectsNonFiniteEar) {
  dms::Calibrator c(10'000'000, 100);
  const float nan_v = std::numeric_limits<float>::quiet_NaN();
  const float inf_v = std::numeric_limits<float>::infinity();
  for (int i = 0; i < 300; ++i) c.Feed(i % 2 ? nan_v : inf_v, true, i * 33'000);
  EXPECT_FALSE(c.IsReady()) << "NaN/Inf là phép đo hỏng, không phải mẫu";
}

// ---------------------------------------------------------------------------
// DMS-02: mắt nhắm không bao giờ được trở thành mức mắt-mở.
// ---------------------------------------------------------------------------

TEST(Calibrator, SustainedClosureDoesNotBecomeTheNewBaseline) {
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) c.Feed(0.30f, true, i * 33'000);
  ASSERT_TRUE(c.IsReady());
  const float baseline = c.OpenBaseline();

  // Tài xế nhắm mắt liên tục lâu hơn CẢ cửa sổ hiệu chuẩn. Mọi mẫu mắt-mở
  // cũ hết hạn. Nếu vẫn học, baseline tụt xuống mức mắt nhắm và trạng thái
  // nguy hiểm tự trở về OK — đúng kịch bản audit tái hiện được.
  int64_t t = 300 * 33'000;
  for (int i = 0; i < 900; ++i, t += 33'000) c.Feed(0.05f, true, t);

  EXPECT_FALSE(c.IsReady() && c.OpenBaseline() < baseline * 0.5f)
      << "EAR mắt nhắm không được hạ baseline";
}

TEST(Calibrator, DoesNotLearnWhileTheSystemIsAlarming) {
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 300; ++i) c.Feed(0.30f, true, i * 33'000);
  ASSERT_TRUE(c.IsReady());
  const float baseline = c.OpenBaseline();

  // Mắt mở NỬA VỜI ngay dưới ngưỡng trong khi FSM đang WARNING/CRITICAL:
  // đó là bằng chứng buồn ngủ, không phải bằng chứng "đây là mắt mở".
  int64_t t = 300 * 33'000;
  for (int i = 0; i < 300; ++i, t += 33'000)
    c.Feed(0.23f, /*learning_allowed=*/false, t);
  EXPECT_NEAR(c.OpenBaseline(), baseline, 1e-3)
      << "đang cảnh báo thì hiệu chuẩn phải đứng yên";
}

TEST(Calibrator, NeverBootstrapsFromImplausiblyClosedEyes) {
  // Lỗ hổng còn lại của DMS-02: nếu tài xế đã nhắm mắt NGAY TỪ ĐẦU, không có
  // baseline cũ nào để so. Mức EAR mắt nhắm (~0.05) nằm dưới giải phẫu người
  // nên không bao giờ được coi là mắt mở; hệ quả đúng là không hiệu chuẩn
  // được -> FSM báo FAULT, chứ không phải hiệu chuẩn vào mức nhắm.
  dms::Calibrator c(10'000'000, 100);
  for (int i = 0; i < 600; ++i) c.Feed(0.05f, true, i * 33'000);
  EXPECT_FALSE(c.IsReady());
}

// ---------------------------------------------------------------------------
// Khoá chết đo được trên RPi4 ngày 8/10: baseline 0.325 học lúc đầu quay 38°,
// tài xế nhìn thẳng lại thì EAR mắt MỞ còn 0.15-0.29, dưới ngưỡng 0.26. PERCLOS
// 87% -> CRITICAL -> việc học bị khoá -> baseline sai không bao giờ được sửa.
// Báo động đứng yên hơn 10 phút với mắt mở. Đóng băng phải có hạn.
// ---------------------------------------------------------------------------

namespace {
constexpr int64_t kFrameUs = 66'000;            // ~15 fps như trên thiết bị
constexpr int64_t kMaxFreezeUs = 60'000'000;

dms::Calibrator CalibratedAt(float ear, int64_t* t) {
  dms::Calibrator c(10'000'000, 100, 2'000'000, kMaxFreezeUs);
  for (int i = 0; i < 300; ++i, *t += kFrameUs) c.Feed(ear, true, *t);
  return c;
}

void FeedFor(dms::Calibrator* c, float ear, bool learn, int64_t dur_us, int64_t* t) {
  for (const int64_t end = *t + dur_us; *t < end; *t += kFrameUs) c->Feed(ear, learn, *t);
}
}  // namespace

TEST(Calibrator, AlarmFreezeLongerThanTheBoundDropsTheCalibration) {
  int64_t t = 0;
  dms::Calibrator c = CalibratedAt(0.325f, &t);
  ASSERT_TRUE(c.IsReady());
  FeedFor(&c, 0.23f, /*learn=*/false, kMaxFreezeUs + kFrameUs, &t);
  EXPECT_FALSE(c.IsReady())
      << "baseline bị khoá quá hạn là baseline không còn đáng tin: phải bỏ";
}

TEST(Calibrator, AlarmFreezeShorterThanTheBoundKeepsTheBaseline) {
  int64_t t = 0;
  dms::Calibrator c = CalibratedAt(0.325f, &t);
  const float baseline = c.OpenBaseline();
  FeedFor(&c, 0.23f, /*learn=*/false, kMaxFreezeUs / 2, &t);
  ASSERT_TRUE(c.IsReady()) << "DMS-02 vẫn giữ cho một cơn báo động bình thường";
  EXPECT_NEAR(c.OpenBaseline(), baseline, 1e-3);
}

TEST(Calibrator, LearningAgainRestartsTheFreezeClock) {
  int64_t t = 0;
  dms::Calibrator c = CalibratedAt(0.325f, &t);
  FeedFor(&c, 0.23f, false, kMaxFreezeUs * 2 / 3, &t);
  FeedFor(&c, 0.325f, true, kFrameUs, &t);
  FeedFor(&c, 0.23f, false, kMaxFreezeUs * 2 / 3, &t);
  EXPECT_TRUE(c.IsReady()) << "hai cơn báo động rời nhau không được cộng dồn";
}
