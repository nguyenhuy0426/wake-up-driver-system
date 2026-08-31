// native/tests/test_perclos.cpp
#include <gtest/gtest.h>
#include "dms/perclos.h"

constexpr int64_t kWindowUs = 30'000'000;
constexpr float kThr = 0.24f;

TEST(Perclos, ZeroWhenEyesAlwaysOpen) {
  dms::Perclos p(kWindowUs);
  for (int i = 0; i < 900; ++i) p.Update(0.30f, kThr, i * 33'333);
  EXPECT_NEAR(p.Value(), 0.0f, 1e-3);
}

TEST(Perclos, WeightsByElapsedTimeNotFrameCount) {
  // Hồi quy cho H6: 10 frame nhắm mắt cách nhau 200ms = 2s nhắm.
  // 100 frame mở mắt cách nhau 10ms = 1s mở. Đếm frame cho 9%; đúng phải ~67%.
  dms::Perclos p(kWindowUs);
  int64_t t = 0;
  for (int i = 0; i < 100; ++i) { p.Update(0.30f, kThr, t); t += 10'000; }
  for (int i = 0; i < 10;  ++i) { p.Update(0.10f, kThr, t); t += 200'000; }
  EXPECT_GT(p.Value(), 0.60f) << "đếm theo frame sẽ ra ~0.09";
}

TEST(Perclos, EvictsSamplesOlderThanWindow) {
  dms::Perclos p(kWindowUs);
  int64_t t = 0;
  for (int i = 0; i < 300; ++i) { p.Update(0.10f, kThr, t); t += 100'000; }  // 30s nhắm
  for (int i = 0; i < 300; ++i) { p.Update(0.30f, kThr, t); t += 100'000; }  // 30s mở
  EXPECT_NEAR(p.Value(), 0.0f, 0.05f) << "đoạn nhắm 30s phải đã trôi khỏi cửa sổ";
}

TEST(Perclos, TracksLongestSingleClosureSeparately) {
  // H7: PERCLOS cửa sổ 30s cần >=4.5s nhắm mới đạt 15%, nên KHÔNG THỂ
  // đáp ứng SLA <=5s. Phải có SLA thứ hai theo thời gian nhắm liên tục.
  dms::Perclos p(kWindowUs);
  int64_t t = 0;
  for (int i = 0; i < 60; ++i) { p.Update(0.10f, kThr, t); t += 50'000; }   // nhắm 3s
  for (int i = 0; i < 60; ++i) { p.Update(0.30f, kThr, t); t += 50'000; }
  EXPECT_NEAR(p.LongestClosureSec(), 3.0f, 0.2f);
}

TEST(Perclos, ReportsIncompleteWindowBeforeThirtySeconds) {
  dms::Perclos p(kWindowUs);
  for (int i = 0; i < 30; ++i) p.Update(0.30f, kThr, i * 33'333);
  EXPECT_FALSE(p.HasFullWindow()) << "chưa đủ 30s thì không được công bố PERCLOS";
}
