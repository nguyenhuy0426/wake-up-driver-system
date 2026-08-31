// native/tests/test_can_codec.cpp
#include <gtest/gtest.h>
#include "dms/can_codec.h"
using dms::DmsPayload;
using dms::DriverState;

TEST(CanCodec, RoundTripsAllFields) {
  DmsPayload in{DriverState::kWarning, 42, 60, 7, 0b1011, -15, 20};
  uint8_t buf[8];
  dms::Encode(in, 0x18FFD010, buf);
  DmsPayload out{};
  ASSERT_TRUE(dms::Decode(buf, 0x18FFD010, &out));
  EXPECT_EQ(out.state, DriverState::kWarning);
  EXPECT_EQ(out.perclos_pct, 42);
  EXPECT_EQ(out.fps_x4, 60);
  EXPECT_EQ(out.seq, 7);
  EXPECT_EQ(out.flags, 0b1011);
  EXPECT_EQ(out.pitch_deg, -15);
  EXPECT_EQ(out.yaw_deg, 20);
}

TEST(CanCodec, FpsScaleReachesSixtyWithoutSaturating) {
  // M12: bản gốc dùng fps*10 nên bão hoà ở 25.5 fps. fps*4 tới 63.75.
  EXPECT_EQ(dms::EncodeFps(25.0f), 100);
  EXPECT_EQ(dms::EncodeFps(60.0f), 240);
  EXPECT_NEAR(dms::DecodeFps(dms::EncodeFps(30.0f)), 30.0f, 0.25f);
}

TEST(CanCodec, CrcCoversAllSevenPayloadBytes) {
  // Bản gốc không phủ byte 7. Sửa byte 6 phải làm CRC sai.
  DmsPayload in{DriverState::kOk, 0, 0, 0, 0, 0, 0};
  uint8_t buf[8];
  dms::Encode(in, 0x18FFD010, buf);
  buf[6] ^= 0xFF;
  DmsPayload out{};
  EXPECT_FALSE(dms::Decode(buf, 0x18FFD010, &out));
}

TEST(CanCodec, CrcCoversCanIdSoSpoofedIdIsRejected) {
  DmsPayload in{DriverState::kCritical, 90, 40, 1, 0, 0, 0};
  uint8_t buf[8];
  dms::Encode(in, 0x18FFD010, buf);
  DmsPayload out{};
  EXPECT_FALSE(dms::Decode(buf, 0x18FFD011, &out)) << "CRC phải phủ cả CAN ID";
}

TEST(CanCodec, PerclosClampsAtHundred) {
  EXPECT_EQ(dms::EncodePerclos(1.5f), 100);
  EXPECT_EQ(dms::EncodePerclos(-0.1f), 0);
}

TEST(CanCodec, SequenceWrapsAtByteBoundary) {
  uint8_t seq = 255;
  EXPECT_EQ(static_cast<uint8_t>(seq + 1), 0);
}
