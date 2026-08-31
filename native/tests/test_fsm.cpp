#include <gtest/gtest.h>
#include "dms/fsm.h"
using dms::DriverState;
using dms::Signals;

static Signals Calm() {
  return Signals{0.0f, 0.0f, 0.2f, 0.0f, 0.0f, /*face_found=*/true, /*calibrated=*/true};
}

TEST(Fsm, StaysCalibratingUntilCalibratorReady) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  s.calibrated = false;
  EXPECT_EQ(fsm.Step(s, 0), DriverState::kCalibrating);
  EXPECT_EQ(fsm.Step(s, 5'000'000), DriverState::kCalibrating);
}

TEST(Fsm, EscalatesThroughAttentionWarningCritical) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.perclos = 0.12f; EXPECT_EQ(fsm.Step(s, 1'000'000), DriverState::kAttention);
  s.perclos = 0.20f; EXPECT_EQ(fsm.Step(s, 2'000'000), DriverState::kWarning);
  s.perclos = 0.35f; EXPECT_EQ(fsm.Step(s, 3'000'000), DriverState::kCritical);
}

TEST(Fsm, LongClosureReachesCriticalFasterThanPerclosCan) {
  // H7: nhắm mắt 2.5s phải ra CRITICAL ngay, không cần đợi PERCLOS
  // tích đủ 9s nhắm trong cửa sổ 30s.
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.longest_closure_s = 2.6f;
  EXPECT_EQ(fsm.Step(s, 2'600'000), DriverState::kCritical);
}

TEST(Fsm, DoesNotDeescalateImmediatelyWhenSignalDrops) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.perclos = 0.35f;
  ASSERT_EQ(fsm.Step(s, 1'000'000), DriverState::kCritical);
  s.perclos = 0.0f;
  EXPECT_EQ(fsm.Step(s, 1'500'000), DriverState::kCritical) << "cần giữ 3s mới hạ";
}

TEST(Fsm, DeescalatesAfterHoldPeriod) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.perclos = 0.35f;
  ASSERT_EQ(fsm.Step(s, 1'000'000), DriverState::kCritical);
  s.perclos = 0.0f;
  fsm.Step(s, 1'500'000);
  EXPECT_NE(fsm.Step(s, 5'000'000), DriverState::kCritical) << "sau 3.5s phải hạ cấp";
}

TEST(Fsm, BriefYawnDoesNotTriggerOnSpeech) {
  // H8: MAR>0.6 trong 0.4s là nói chuyện, không phải ngáp.
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.mar = 0.7f;
  EXPECT_EQ(fsm.Step(s, 400'000), DriverState::kOk);
}

TEST(Fsm, SustainedYawnRaisesAttention) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.mar = 0.7f;
  fsm.Step(s, 500'000);
  EXPECT_EQ(fsm.Step(s, 1'500'000), DriverState::kAttention);
}

TEST(Fsm, EntersFaultWhenFaceLostTooLong) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.face_found = false;
  EXPECT_EQ(fsm.Step(s, 1'000'000), DriverState::kOk) << "mất mặt ngắn: giữ nguyên";
  EXPECT_EQ(fsm.Step(s, 2'500'000), DriverState::kFault);
}

TEST(Fsm, RecoversFromFaultWhenFaceReturns) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.face_found = false;
  ASSERT_EQ(fsm.Step(s, 3'000'000), DriverState::kFault);
  s.face_found = true;
  EXPECT_NE(fsm.Step(s, 4'000'000), DriverState::kFault);
}
