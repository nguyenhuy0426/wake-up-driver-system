// native/tests/test_kss_mapping.cpp
#include <gtest/gtest.h>
#include <vector>
#include "dms/vhal_publisher.h"

using dms::DriverState;

// ---- Ánh xạ sang thang Karolinska (1-9) ----------------------------------

TEST(KssMapping, OkStateMapsToAlertEndOfScale) {
  EXPECT_LE(dms::KssFromState(DriverState::kOk, 0.0f), 3);
}

TEST(KssMapping, CriticalMapsToSevereEndOfScale) {
  EXPECT_GE(dms::KssFromState(DriverState::kCritical, 0.40f), 8);
}

TEST(KssMapping, IsMonotonicInSeverity) {
  EXPECT_LT(dms::KssFromState(DriverState::kOk, 0.0f),
            dms::KssFromState(DriverState::kAttention, 0.12f));
  EXPECT_LT(dms::KssFromState(DriverState::kAttention, 0.12f),
            dms::KssFromState(DriverState::kWarning, 0.20f));
  EXPECT_LT(dms::KssFromState(DriverState::kWarning, 0.20f),
            dms::KssFromState(DriverState::kCritical, 0.35f));
}

TEST(KssMapping, StaysWithinStandardRange) {
  for (auto s : {DriverState::kOk, DriverState::kAttention,
                 DriverState::kWarning, DriverState::kCritical}) {
    const int k = dms::KssFromState(s, 0.5f);
    EXPECT_GE(k, 1);
    EXPECT_LE(k, 9);
  }
}

// KSS 1 nghĩa là "cực kỳ tỉnh táo" — đó là một KHẲNG ĐỊNH, không phải
// "không biết". Trả 1 khi đang hiệu chuẩn hoặc đang hỏng là nói dối xe.
// AIDL cho phép property mang giá trị ErrorState (âm) đúng cho việc này.
TEST(KssMapping, CalibratingIsAnErrorStateNotAClaimOfAlertness) {
  EXPECT_LT(dms::KssFromState(DriverState::kCalibrating, 0.0f), 0);
}

TEST(KssMapping, FaultIsAnErrorStateNotAClaimOfAlertness) {
  EXPECT_LT(dms::KssFromState(DriverState::kFault, 0.0f), 0);
}

TEST(KssMapping, ErrorStatesUseValuesDefinedByTheAidlEnum) {
  // ErrorState.aidl chỉ định nghĩa -1..-6.
  for (auto s : {DriverState::kCalibrating, DriverState::kFault}) {
    const int k = dms::KssFromState(s, 0.0f);
    EXPECT_LE(k, -1);
    EXPECT_GE(k, -6);
  }
}

// Mất mặt và chưa hiệu chuẩn là hai chuyện khác nhau; xe cần phân biệt được.
TEST(KssMapping, FaultAndCalibratingAreDistinguishable) {
  EXPECT_NE(dms::KssFromState(DriverState::kFault, 0.0f),
            dms::KssFromState(DriverState::kCalibrating, 0.0f));
}

// ---- Property cảnh báo (DRIVER_DROWSINESS_ATTENTION_WARNING) -------------

TEST(WarningMapping, NoWarningBelowWarningState) {
  EXPECT_EQ(dms::WarningFromState(DriverState::kOk), dms::kWarningNo);
  EXPECT_EQ(dms::WarningFromState(DriverState::kAttention), dms::kWarningNo);
}

TEST(WarningMapping, WarningRaisedFromWarningStateUp) {
  EXPECT_EQ(dms::WarningFromState(DriverState::kWarning), dms::kWarningYes);
  EXPECT_EQ(dms::WarningFromState(DriverState::kCritical), dms::kWarningYes);
}

TEST(WarningMapping, ErrorStatesPropagateAsErrorNotAsNoWarning) {
  // NO_WARNING nghĩa là "đã đo và không có gì đáng lo" — sai khi đang mù.
  EXPECT_LT(dms::WarningFromState(DriverState::kFault), 0);
  EXPECT_LT(dms::WarningFromState(DriverState::kCalibrating), 0);
}

// ---- VhalPublisher -------------------------------------------------------

namespace {
struct Write { int32_t prop; int32_t area; int32_t value; };

class FakeVhal : public dms::IVhalSink {
 public:
  bool SetInt32(int32_t prop, int32_t area, int32_t value) override {
    if (fail) return false;
    writes.push_back({prop, area, value});
    return true;
  }
  std::vector<Write> writes;
  bool fail = false;
};
}  // namespace

TEST(VhalPublisher, PublishesBothStandardPropertiesOnGlobalArea) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.Publish(DriverState::kWarning, 0.20f));
  ASSERT_EQ(v.writes.size(), 2u);
  EXPECT_EQ(v.writes[0].prop, 289411098);
  EXPECT_EQ(v.writes[0].area, 0);
  EXPECT_EQ(v.writes[0].value, dms::KssFromState(DriverState::kWarning, 0.20f));
  EXPECT_EQ(v.writes[1].prop, 289411100);
  EXPECT_EQ(v.writes[1].area, 0);
  EXPECT_EQ(v.writes[1].value, dms::kWarningYes);
}

// Property là ON_CHANGE: bắn lại mỗi frame 30 lần/giây làm ngập binder.
TEST(VhalPublisher, DoesNotRewriteUnchangedValues) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f));
  const size_t after_first = v.writes.size();
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.03f));
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.04f));
  EXPECT_EQ(v.writes.size(), after_first);
}

TEST(VhalPublisher, WritesAgainWhenStateChanges) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f));
  const size_t after_first = v.writes.size();
  ASSERT_TRUE(p.Publish(DriverState::kCritical, 0.42f));
  EXPECT_GT(v.writes.size(), after_first);
}

// Chỉ property cảnh báo đổi thì chỉ ghi một property, không ghi cả hai.
TEST(VhalPublisher, WritesOnlyThePropertyThatActuallyChanged) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.Publish(DriverState::kWarning, 0.20f));
  v.writes.clear();
  ASSERT_TRUE(p.Publish(DriverState::kCritical, 0.42f));
  // KSS đổi (7 -> 8/9) nhưng cảnh báo vẫn WARNING: đúng một lần ghi.
  ASSERT_EQ(v.writes.size(), 1u);
  EXPECT_EQ(v.writes[0].prop, 289411098);
}

// Ghi hỏng mà vẫn nhớ "đã gửi" thì giá trị đó mất vĩnh viễn — lần sau
// dedupe sẽ nuốt luôn. Phải thử lại ở nhịp kế tiếp.
TEST(VhalPublisher, RetriesAfterAFailedWrite) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  v.fail = true;
  EXPECT_FALSE(p.Publish(DriverState::kCritical, 0.42f));
  v.fail = false;
  EXPECT_TRUE(p.Publish(DriverState::kCritical, 0.42f));
  ASSERT_EQ(v.writes.size(), 2u);
  EXPECT_EQ(v.writes[0].value, dms::KssFromState(DriverState::kCritical, 0.42f));
}

TEST(VhalPublisher, NullSinkIsNotACrash) {
  dms::VhalPublisher p(nullptr);
  EXPECT_FALSE(p.Publish(DriverState::kOk, 0.0f));
}
