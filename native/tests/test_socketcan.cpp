// native/tests/test_socketcan.cpp
#include <gtest/gtest.h>
#include <net/if.h>
#include <string>
#include "dms/can_codec.h"
#include "dms/socketcan_sink.h"

namespace {
// vcan0 phải do người vận hành dựng (cần root). Máy CI/dev không có sudo
// không mật khẩu thì test phải SKIP sạch sẽ, không được FAIL.
bool HasVcan() { return if_nametoindex("vcan0") != 0; }
constexpr uint32_t kDmsCanId = 0x18FFD010;
}  // namespace

TEST(SocketCanSink, OpenFailsOnMissingInterface) {
  dms::SocketCanSink sink("definitely_not_an_iface");
  EXPECT_FALSE(sink.Open());
}

// Tên dài hơn IFNAMSIZ mà cứ strncpy thì bị cắt cụt và có thể trúng NHẦM một
// interface khác đang tồn tại. Từ chối thẳng còn hơn gửi frame sai chỗ.
TEST(SocketCanSink, OpenRejectsOverlongInterfaceName) {
  dms::SocketCanSink sink(std::string(IFNAMSIZ + 4, 'a'));
  EXPECT_FALSE(sink.Open());
}

// `lo` tồn tại nhưng không phải thiết bị CAN: ioctl qua được, bind mới hỏng.
// Nhánh này khác nhánh trên và phải được kiểm riêng.
TEST(SocketCanSink, OpenFailsOnNonCanInterface) {
  dms::SocketCanSink sink("lo");
  EXPECT_FALSE(sink.Open());
}

TEST(SocketCanSink, SendFailsBeforeOpen) {
  dms::SocketCanSink sink("vcan0");
  uint8_t buf[8] = {0};
  EXPECT_FALSE(sink.Send(kDmsCanId, buf));
}

TEST(SocketCanSink, CloseIsIdempotent) {
  dms::SocketCanSink sink("definitely_not_an_iface");
  sink.Close();
  sink.Close();
  uint8_t buf[8] = {0};
  EXPECT_FALSE(sink.Send(kDmsCanId, buf));
}

TEST(SocketCanSink, SendsExtendedFrameOnVcan) {
  if (!HasVcan()) GTEST_SKIP() << "vcan0 chưa có: sudo modprobe vcan && "
                                  "sudo ip link add dev vcan0 type vcan && "
                                  "sudo ip link set up vcan0";
  dms::SocketCanSink sink("vcan0");
  ASSERT_TRUE(sink.Open());
  dms::DmsPayload p{dms::DriverState::kWarning, 20, 60, 1, 0b1000, 0, 0};
  uint8_t buf[8];
  dms::Encode(p, kDmsCanId, buf);
  EXPECT_TRUE(sink.Send(kDmsCanId, buf));
  sink.Close();
}

TEST(SocketCanSink, SendFailsAfterClose) {
  if (!HasVcan()) GTEST_SKIP() << "vcan0 chưa có";
  dms::SocketCanSink sink("vcan0");
  ASSERT_TRUE(sink.Open());
  sink.Close();
  uint8_t buf[8] = {0};
  EXPECT_FALSE(sink.Send(kDmsCanId, buf));
}

// Frame đi ra phải quay về đúng như lúc gửi: EFF flag bật, ID 29 bit nguyên
// vẹn, 8 byte payload không xô lệch. Đây là chỗ duy nhất chứng minh layout
// byte của Task 2.7 sống sót qua kernel.
TEST(SocketCanSink, RoundTripsThroughVcanLoopback) {
  if (!HasVcan()) GTEST_SKIP() << "vcan0 chưa có";
  dms::SocketCanSink sink("vcan0");
  ASSERT_TRUE(sink.Open());
  dms::DmsPayload p{dms::DriverState::kCritical, 42, 48, 7, 0b1001, -12, 25};
  uint8_t buf[8];
  dms::Encode(p, kDmsCanId, buf);

  dms::SocketCanReader reader("vcan0");
  ASSERT_TRUE(reader.Open());
  ASSERT_TRUE(sink.Send(kDmsCanId, buf));

  uint32_t got_id = 0;
  uint8_t got[8] = {0};
  ASSERT_TRUE(reader.Receive(&got_id, got, 500));
  EXPECT_EQ(got_id, kDmsCanId);
  dms::DmsPayload back;
  ASSERT_TRUE(dms::Decode(got, kDmsCanId, &back));
  EXPECT_EQ(back.state, dms::DriverState::kCritical);
  EXPECT_EQ(back.perclos_pct, 42);
  EXPECT_EQ(back.pitch_deg, -12);
  EXPECT_EQ(back.yaw_deg, 25);
}
