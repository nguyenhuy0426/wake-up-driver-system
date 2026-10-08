// Debounce leo thang: Attention/Warning phải giữ liên tục >= escalate_debounce_s,
// còn Critical phải tức thời. Khung cách nhau 100 ms để thấy cửa sổ 0,5 s.
#include <gtest/gtest.h>

#include "dms/fsm.h"

using dms::DriverState;
using dms::Signals;

namespace {

constexpr int64_t kFrameUs = 100'000;

Signals Calm() {
  Signals s;
  s.mar = 0.2f;
  s.face_found = true;
  s.measurement_valid = true;
  s.calibrated = true;
  return s;
}

// Chạy `n` khung liên tiếp với cùng tín hiệu; trả trạng thái sau khung cuối.
DriverState Feed(dms::DrowsinessFsm* fsm, const Signals& s, int64_t* t, int n) {
  DriverState st = DriverState::kOk;
  for (int i = 0; i < n; ++i) {
    st = fsm->Step(s, *t);
    *t += kFrameUs;
  }
  return st;
}

}  // namespace

TEST(FsmDebounce, SingleNoisyFrameDoesNotEscalate) {
  dms::DrowsinessFsm fsm;
  int64_t t = 0;
  Feed(&fsm, Calm(), &t, 3);
  Signals blip = Calm();
  blip.perclos = 0.12f;
  EXPECT_EQ(Feed(&fsm, blip, &t, 1), DriverState::kOk);
  EXPECT_EQ(Feed(&fsm, Calm(), &t, 3), DriverState::kOk);
}

TEST(FsmDebounce, SustainedSignalEscalatesAfterDebounceWindow) {
  dms::DrowsinessFsm fsm;
  int64_t t = 0;
  Feed(&fsm, Calm(), &t, 3);
  Signals bad = Calm();
  bad.perclos = 0.12f;
  EXPECT_EQ(Feed(&fsm, bad, &t, 3), DriverState::kOk) << "chưa đủ 0,5 s";
  EXPECT_EQ(Feed(&fsm, bad, &t, 5), DriverState::kAttention);
}

TEST(FsmDebounce, InterruptedSignalRestartsTheWindow) {
  dms::DrowsinessFsm fsm;
  int64_t t = 0;
  Feed(&fsm, Calm(), &t, 3);
  Signals bad = Calm();
  bad.perclos = 0.12f;
  Feed(&fsm, bad, &t, 4);              // 0,4 s: sắp đủ
  Feed(&fsm, Calm(), &t, 1);           // ngắt → đồng hồ phải về 0
  EXPECT_EQ(Feed(&fsm, bad, &t, 4), DriverState::kOk);
}

TEST(FsmDebounce, CriticalIsImmediateNotDebounced) {
  dms::DrowsinessFsm fsm;
  int64_t t = 0;
  Feed(&fsm, Calm(), &t, 3);
  Signals closed = Calm();
  closed.longest_closure_s = 2.6f;
  EXPECT_EQ(Feed(&fsm, closed, &t, 1), DriverState::kCritical);
}

TEST(FsmDebounce, LosingTheFaceClearsPendingEscalation) {
  dms::DrowsinessFsm fsm;
  int64_t t = 0;
  Feed(&fsm, Calm(), &t, 3);
  Signals bad = Calm();
  bad.perclos = 0.12f;
  Feed(&fsm, bad, &t, 4);
  Signals blind = Calm();
  blind.face_found = false;
  Feed(&fsm, blind, &t, 1);            // mù: thời gian mù không phải bằng chứng
  EXPECT_EQ(Feed(&fsm, bad, &t, 4), DriverState::kOk);
}
