#include <gtest/gtest.h>
#include "dms/fsm.h"
using dms::DriverState;
using dms::Signals;

// Gán theo TÊN, không theo vị trí: Signals còn lớn lên, và khởi tạo theo vị
// trí sẽ âm thầm trượt cờ này sang cờ khác khi có trường mới.
static Signals Calm() {
  Signals s;
  s.mar = 0.2f;
  s.face_found = true;
  s.measurement_valid = true;
  s.calibrated = true;
  return s;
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

TEST(Fsm, DoesNotDeescalateWhileSignalHoversInsideHysteresisBand) {
  // deescalate_ratio = 0.70 nghĩa là: rời WARNING chỉ khi PERCLOS nguội
  // xuống dưới 70% ngưỡng vào (0.15 * 0.7 = 0.105). Ở 0.12 tín hiệu vẫn
  // nóng, nên dù đã quá 3s vẫn KHÔNG được hạ cấp — nếu không trạng thái sẽ
  // nhấp nháy quanh ngưỡng.
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.perclos = 0.20f;
  ASSERT_EQ(fsm.Step(s, 1'000'000), DriverState::kWarning);
  s.perclos = 0.12f;  // < 0.15 nhưng vẫn > 0.105
  fsm.Step(s, 1'500'000);
  EXPECT_EQ(fsm.Step(s, 10'000'000), DriverState::kWarning);
}

TEST(Fsm, DeescalatesOnceSignalCoolsBelowHysteresisBand) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.perclos = 0.20f;
  ASSERT_EQ(fsm.Step(s, 1'000'000), DriverState::kWarning);
  s.perclos = 0.10f;  // dưới dải 0.105
  fsm.Step(s, 1'500'000);
  EXPECT_EQ(fsm.Step(s, 5'000'000), DriverState::kAttention);
}

TEST(Fsm, LosingCalibrationMidDriveIsAFaultNotASilentReset) {
  // Warm-up im lặng chỉ hợp lệ TRƯỚC khi hệ thống từng chạy được. Mất
  // calibration giữa đường là hỏng giám sát, phải báo FAULT — không được
  // tắt còi đang kêu rồi im lặng.
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.perclos = 0.35f;
  ASSERT_EQ(fsm.Step(s, 1'000'000), DriverState::kCritical);
  s.calibrated = false;
  EXPECT_EQ(fsm.Step(s, 2'000'000), DriverState::kFault);
}

TEST(Fsm, YawnTimerRestartsAfterFaceLoss) {
  // Mốc onset ngáp phải bị xoá khi mất mặt; nếu không, khuôn mặt quay lại
  // với miệng đang mở sẽ bị tính là ngáp dài dựa trên mốc onset cũ.
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  fsm.Step(s, 0);
  s.mar = 0.7f;
  fsm.Step(s, 100'000);  // onset ngáp ghi tại t=0
  s.face_found = false;
  fsm.Step(s, 200'000);  // mất mặt ngắn, chưa FAULT
  s.face_found = true;
  EXPECT_EQ(fsm.Step(s, 1'300'000), DriverState::kOk)
      << "1.3s kể từ onset cũ, nhưng chỉ 1.1s kể từ khi mặt quay lại";
}

TEST(Fsm, CooldownDoesNotAccrueWhileTheFaceIsMissing) {
  // Thời gian không quan sát được không phải bằng chứng tài xế đã tỉnh,
  // nên không được tính vào 3s "nguội".
  dms::Thresholds t;
  t.face_lost_fault_s = 60.0f;  // tách biến này ra khỏi phép thử
  dms::DrowsinessFsm fsm(t);
  Signals s = Calm();
  fsm.Step(s, 0);
  s.perclos = 0.35f;
  ASSERT_EQ(fsm.Step(s, 1'000'000), DriverState::kCritical);
  s.perclos = 0.0f;
  fsm.Step(s, 1'100'000);  // bắt đầu đếm nguội
  s.face_found = false;
  fsm.Step(s, 1'200'000);
  s.face_found = true;
  EXPECT_EQ(fsm.Step(s, 5'000'000), DriverState::kCritical)
      << "0s quan sát được kể từ khi mặt quay lại, chưa đủ 3s";
}

TEST(Fsm, BlindCameraDuringWarmUpIsAFaultNotEndlessCalibrating) {
  // Camera không bao giờ thấy mặt => calibrator không bao giờ sẵn sàng. Nhánh
  // warm-up cũ trả kCalibrating VĨNH VIỄN, mà kCalibrating là một heartbeat
  // hợp lệ: ESP32 thấy dmsd còn sống và không bao giờ báo động. Mù 2 s là
  // hỏng giám sát, bất kể đã hiệu chuẩn xong hay chưa.
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  s.calibrated = false;
  s.face_found = false;
  EXPECT_EQ(fsm.Step(s, 0), DriverState::kCalibrating);
  EXPECT_EQ(fsm.Step(s, 1'000'000), DriverState::kCalibrating);
  EXPECT_EQ(fsm.Step(s, 2'500'000), DriverState::kFault);
}

TEST(Fsm, WarmUpStaysSilentWhileFaceIsPresent) {
  // Ngược lại: thấy mặt và đo được mà chưa đủ mẫu baseline thì vẫn là warm-up,
  // im lặng. Đây là đường sống của test trên. Nhưng "im lặng" chỉ đúng TRONG
  // hạn chót warmup_fault_s — xem WarmUpHasAFiniteDeadline cho phía bên kia.
  dms::Thresholds t;
  dms::DrowsinessFsm fsm(t);
  Signals s = Calm();
  s.calibrated = false;
  EXPECT_EQ(fsm.Step(s, 0), DriverState::kCalibrating);
  EXPECT_EQ(fsm.Step(s, static_cast<int64_t>(t.warmup_fault_s * 1e6f) - 1),
            DriverState::kCalibrating);
}

// ---------------------------------------------------------------------------
// DMS-01: sức khoẻ PHÉP ĐO tách khỏi việc detector tìm được bbox.
// ---------------------------------------------------------------------------

TEST(Fsm, BboxWithoutUsableMeasurementIsBlindness) {
  dms::DrowsinessFsm fsm;
  Signals s = Calm();
  int64_t t = 0;
  fsm.Step(s, t);

  // Detector vẫn trả bbox mỗi frame, nhưng mesh hỏng nên không có EAR nào.
  // Trước đây face_found=true là đủ để FSM coi là "đang quan sát được".
  s.measurement_valid = false;
  for (int i = 0; i < 200; ++i) { t += 33'000; fsm.Step(s, t); }
  EXPECT_EQ(fsm.state(), DriverState::kFault)
      << "có bbox nhưng không đo được gì vẫn là mất quan sát";
}

TEST(Fsm, WarmUpHasAFiniteDeadline) {
  dms::Thresholds t;
  dms::DrowsinessFsm fsm(t);
  Signals s = Calm();
  s.calibrated = false;          // hiệu chuẩn không bao giờ xong
  s.face_found = true;           // và camera vẫn trả bbox, nên không có
  s.measurement_valid = true;    // bộ đếm mất-mặt nào chạy

  int64_t ts = 0;
  fsm.Step(s, ts);
  EXPECT_EQ(fsm.state(), DriverState::kCalibrating);

  const int64_t deadline_us = static_cast<int64_t>(t.warmup_fault_s * 1e6f);
  ts = deadline_us + 1'000'000;
  fsm.Step(s, ts);
  EXPECT_EQ(fsm.state(), DriverState::kFault)
      << "kCalibrating là heartbeat hợp lệ; nó không được kéo dài vô hạn";
}
