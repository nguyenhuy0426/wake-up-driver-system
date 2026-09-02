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

TEST(Perclos, BlindGapIsNotCountedAsContinuedClosure) {
  // Mắt đang nhắm rồi mất landmark 10s. 10s mù đó KHÔNG phải là nhắm mắt;
  // quy nó cho mẫu hợp lệ cuối cùng sẽ đẻ ra CRITICAL giả.
  dms::Perclos p(kWindowUs);
  int64_t t = 0;
  for (int i = 0; i < 10; ++i) { p.Update(0.10f, kThr, t); t += 50'000; }  // nhắm 0.5s
  p.Update(-1.0f, kThr, t);
  t += 10'000'000;                       // mù 10s
  p.Update(0.30f, kThr, t);              // mặt quay lại, mắt mở
  EXPECT_LT(p.LongestClosureSec(), 1.0f);
}

TEST(Perclos, BlindGapIsNotCountedAsOpenEyesEither) {
  // Chiều ngược lại và nguy hiểm hơn: mắt mở rồi mù 20s. Nếu 20s đó bị tính
  // là "mở", PERCLOS bị pha loãng và cơn buồn ngủ thật bị giấu đi.
  dms::Perclos p(kWindowUs);
  int64_t t = 0;
  p.Update(0.30f, kThr, t); t += 50'000;
  p.Update(-1.0f, kThr, t); t += 20'000'000;
  for (int i = 0; i < 40; ++i) { p.Update(0.10f, kThr, t); t += 50'000; }  // nhắm ~2s
  EXPECT_GT(p.Value(), 0.90f) << "chỉ ~2s đo được, gần như toàn bộ là nhắm";
}

TEST(Perclos, FullWindowRequiresThirtySecondsOfMeasuredData) {
  // 30s đồng hồ trôi qua nhưng gần như toàn bộ là mù thì chưa đủ dữ liệu
  // để công bố PERCLOS.
  dms::Perclos p(kWindowUs);
  p.Update(0.30f, kThr, 0);
  p.Update(-1.0f, kThr, 100'000);
  p.Update(0.30f, kThr, 30'000'000);
  EXPECT_FALSE(p.HasFullWindow());
}
