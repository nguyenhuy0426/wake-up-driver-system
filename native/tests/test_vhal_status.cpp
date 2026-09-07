// native/tests/test_vhal_status.cpp
// DMS-08: hai property DDAW chuẩn chỉ mang KSS + cảnh báo. Ứng dụng còn cần
// biết SỨC KHOẺ (camera, suy luận, CAN, hiệu chuẩn) và cần phân biệt được
// "dmsd đang nói OK" với "dmsd đã chết từ lâu, giá trị này là đồ cũ".
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "dms/vehicle_aidl_sink.h"
#include "fake_vhal.h"

using dms::DmsStatus;
using dms::DriverState;
using dms_test::FakeVhal;

namespace {

constexpr int64_t kSec = 1'000'000;

DmsStatus Healthy() {
  DmsStatus s;
  s.camera_ok = true;
  s.inference_ok = true;
  s.can_ok = true;
  s.calibrated = true;
  s.perclos = 0.12f;
  s.fps = 14.6f;
  s.frames = 500;
  return s;
}

}  // namespace

// ---- EncodeDmsStatus -----------------------------------------------------

TEST(DmsStatusEncoding, PacksExactlySixFields) {
  int32_t out[dms::kDmsStatusFields] = {};
  dms::EncodeDmsStatus(Healthy(), out);
  EXPECT_EQ(dms::kDmsStatusFields, 6u);
}

TEST(DmsStatusEncoding, FlagsAreABitmaskOfTheFourHealthSignals) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[0], dms::kFlagCameraOk | dms::kFlagInferenceOk |
                        dms::kFlagCanOk | dms::kFlagCalibrated);

  s.can_ok = false;
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[0] & dms::kFlagCanOk, 0);
  EXPECT_NE(out[0] & dms::kFlagCameraOk, 0);
}

TEST(DmsStatusEncoding, PerclosBecomesWholePercent) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  s.perclos = 0.345f;
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[1], 35);
}

// PERCLOS chưa đo được KHÔNG phải 0% — 0% là lời khẳng định "mắt mở suốt".
TEST(DmsStatusEncoding, UnknownPerclosIsNegativeOneNotZero) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  s.perclos = std::numeric_limits<float>::quiet_NaN();
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[1], -1);

  s.perclos = -1.0f;
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[1], -1);
}

TEST(DmsStatusEncoding, PerclosAboveOneIsClampedToOneHundred) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  s.perclos = 4.2f;
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[1], 100);
}

TEST(DmsStatusEncoding, FpsIsScaledByTen) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  s.fps = 14.64f;
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[2], 146);
}

TEST(DmsStatusEncoding, NonFiniteFpsIsZeroNotGarbage) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  s.fps = std::numeric_limits<float>::infinity();
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[2], 0);

  s.fps = std::numeric_limits<float>::quiet_NaN();
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[2], 0);
}

TEST(DmsStatusEncoding, CountersAreCopiedThrough) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  s.frames = 1234;
  s.send_failures = 7;
  s.vhal_failures = 3;
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[3], 1234);
  EXPECT_EQ(out[4], 7);
  EXPECT_EQ(out[5], 3);
}

// Bộ đếm là uint64 còn property là int32. Ép kiểu thẳng sẽ quấn thành số ÂM,
// và ứng dụng đọc "-2000000000 khung" thì tệ hơn hẳn "đã bão hoà".
TEST(DmsStatusEncoding, CountersSaturateInsteadOfWrappingNegative) {
  int32_t out[dms::kDmsStatusFields] = {};
  DmsStatus s = Healthy();
  s.frames = std::numeric_limits<uint64_t>::max();
  s.send_failures = 5'000'000'000ULL;
  dms::EncodeDmsStatus(s, out);
  EXPECT_EQ(out[3], std::numeric_limits<int32_t>::max());
  EXPECT_EQ(out[4], std::numeric_limits<int32_t>::max());
}

// ---- PublishStatus -------------------------------------------------------

TEST(VhalStatus, PublishesTheVendorStatusPropertyOnGlobalArea) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.PublishStatus(Healthy(), 0));
  ASSERT_EQ(v.vec_writes.size(), 1u);
  EXPECT_EQ(v.vec_writes[0].prop, dms::kPropDmsStatus);
  EXPECT_EQ(v.vec_writes[0].prop, 557911808);
  EXPECT_EQ(v.vec_writes[0].area, 0);
  EXPECT_EQ(v.vec_writes[0].values.size(), dms::kDmsStatusFields);
}

// 15 khung/giây × 6 số qua binder là lãng phí; trạng thái sức khoẻ 1 Hz là đủ.
TEST(VhalStatus, RateLimitsToOnePerSecond) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.PublishStatus(Healthy(), 0));
  for (int64_t t = 66'000; t < kSec; t += 66'000) p.PublishStatus(Healthy(), t);
  EXPECT_EQ(v.vec_writes.size(), 1u);

  ASSERT_TRUE(p.PublishStatus(Healthy(), kSec));
  EXPECT_EQ(v.vec_writes.size(), 2u);
}

TEST(VhalStatus, FailedStatusWriteIsRetriedOnTheNextTickNotAfterAFullPeriod) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  v.fail = true;
  EXPECT_FALSE(p.PublishStatus(Healthy(), 0));
  v.fail = false;
  EXPECT_TRUE(p.PublishStatus(Healthy(), 66'000));
  EXPECT_EQ(v.vec_writes.size(), 1u);
}

TEST(VhalStatus, NullSinkIsNotACrash) {
  dms::VhalPublisher p(nullptr);
  EXPECT_FALSE(p.PublishStatus(Healthy(), 0));
  EXPECT_FALSE(p.PublishUnknown(0));
}

// ---- Nhịp tim trên hai property chuẩn ------------------------------------

// VehiclePropertyStore.writeValue đóng dấu thời gian mới cho MỌI lần ghi, kể
// cả khi giá trị không đổi. Ứng dụng poll getProperty nhờ đó phân biệt được
// "OK và còn sống" với "OK từ 10 phút trước rồi dmsd chết".
TEST(VhalHeartbeat, RepublishesUnchangedValueAfterHeartbeatInterval) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f, 0));
  const size_t after_first = v.writes.size();

  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f, 2 * kSec));
  EXPECT_EQ(v.writes.size(), after_first) << "chưa tới hạn nhịp tim";

  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f, 3 * kSec));
  EXPECT_EQ(v.writes.size(), after_first + 2) << "cả hai property phải đập lại";
}

TEST(VhalHeartbeat, HeartbeatClockRestartsAfterEachWrite) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f, 0));
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f, 3 * kSec));
  const size_t n = v.writes.size();
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f, 4 * kSec));
  EXPECT_EQ(v.writes.size(), n) << "mới 1s kể từ nhịp trước";
}

// ---- Tắt máy -------------------------------------------------------------

// dmsd thoát mà để lại KSS=2 trong property store thì cụm đồng hồ vẫn hiển
// thị "tài xế tỉnh táo" mãi mãi. Phải tự khai là không biết trước khi chết.
TEST(VhalShutdown, PublishUnknownForcesBothStandardPropertiesToErrorState) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  ASSERT_TRUE(p.Publish(DriverState::kOk, 0.02f, 0));
  v.writes.clear();

  ASSERT_TRUE(p.PublishUnknown(kSec));
  ASSERT_EQ(v.writes.size(), 2u);
  EXPECT_EQ(v.writes[0].prop, dms::kPropDrowsinessState);
  EXPECT_EQ(v.writes[0].value, dms::kErrOther);
  EXPECT_EQ(v.writes[1].prop, dms::kPropDrowsinessWarning);
  EXPECT_EQ(v.writes[1].value, dms::kErrOther);
}

// Dedupe không được nuốt lời khai "không biết" lúc tắt máy.
TEST(VhalShutdown, PublishUnknownIgnoresTheDedupeCache) {
  FakeVhal v;
  dms::VhalPublisher p(&v);
  // kCalibrating ánh xạ sang kErrOther ở CẢ HAI property, nên nếu
  // PublishUnknown còn tra dedupe thì nó sẽ im lặng.
  ASSERT_TRUE(p.Publish(DriverState::kCalibrating, 0.0f, 0));
  v.writes.clear();
  ASSERT_TRUE(p.PublishUnknown(kSec));
  EXPECT_EQ(v.writes.size(), 2u);
}

// ---- Cài đặt thật, nhìn từ host -----------------------------------------

// Trên host không có binder nên VehicleAidlSink phải TỰ KHAI là không nối
// được. Một bản stub trả true rồi nuốt mọi lần ghi sẽ làm dmsd trên host báo
// "đã công bố VHAL" trong khi chẳng có gì được công bố.
TEST(VehicleAidlSink, RefusesToConnectWhereThereIsNoVhal) {
  dms::VehicleAidlSink sink;
#if defined(DMS_WITH_VHAL)
  GTEST_SKIP() << "cần thiết bị có dịch vụ VHAL";
#else
  EXPECT_FALSE(sink.Connect());
  EXPECT_FALSE(sink.SetInt32(dms::kPropDrowsinessState, 0, 5));
  int32_t v[dms::kDmsStatusFields] = {};
  EXPECT_FALSE(sink.SetInt32Vec(dms::kPropDmsStatus, 0, v,
                                dms::kDmsStatusFields));
#endif
}
