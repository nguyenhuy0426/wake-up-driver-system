// ReconnectingCanSink: thiếu CAN không được làm chết daemon, và phải tự nối lại
// khi bus xuất hiện. Đồng hồ được tiêm vào nên test không sleep.
#include <gtest/gtest.h>

#include <memory>

#include "dms/reconnecting_sink.h"

namespace {

constexpr int64_t kRetryUs = 5'000'000;
const uint8_t kPayload[8] = {1, 2, 3, 4, 5, 6, 7, 8};

class ScriptedSink : public dms::ICanSink {
 public:
  bool Open() override { ++open_calls; return open_ok; }
  bool Send(uint32_t, const uint8_t*) override { ++send_calls; return send_ok; }
  void Close() override { ++close_calls; }

  bool open_ok = false;
  bool send_ok = true;
  int open_calls = 0;
  int send_calls = 0;
  int close_calls = 0;
};

struct Fixture {
  Fixture() {
    auto inner = std::make_unique<ScriptedSink>();
    raw = inner.get();
    sink = std::make_unique<dms::ReconnectingCanSink>(
        std::move(inner), kRetryUs, [this] { return now_us; });
  }
  ScriptedSink* raw = nullptr;
  int64_t now_us = 1'000'000;
  std::unique_ptr<dms::ReconnectingCanSink> sink;
};

}  // namespace

TEST(ReconnectingSink, OpenSucceedsEvenWhenBusIsMissing) {
  Fixture f;
  EXPECT_TRUE(f.sink->Open()) << "thiếu CAN không được là lỗi chết";
  EXPECT_FALSE(f.sink->connected());
}

TEST(ReconnectingSink, SendIsFalseBeforeRetryIsDue) {
  Fixture f;
  f.sink->Open();
  f.now_us += kRetryUs - 1;
  EXPECT_FALSE(f.sink->Send(0x100, kPayload));
  EXPECT_EQ(f.raw->open_calls, 1) << "chưa đến hạn thì không được dội thử";
  EXPECT_EQ(f.raw->send_calls, 0);
}

TEST(ReconnectingSink, ConnectsAndSendsTheSameFrameOnceBusAppears) {
  Fixture f;
  f.sink->Open();
  f.raw->open_ok = true;
  f.now_us += kRetryUs;
  EXPECT_TRUE(f.sink->Send(0x100, kPayload));
  EXPECT_TRUE(f.sink->connected());
  EXPECT_EQ(f.raw->send_calls, 1);
}

TEST(ReconnectingSink, FailedRetryBacksOffAgain) {
  Fixture f;
  f.sink->Open();
  f.now_us += kRetryUs;
  EXPECT_FALSE(f.sink->Send(0x100, kPayload));
  EXPECT_EQ(f.raw->open_calls, 2);
  f.now_us += kRetryUs - 1;
  EXPECT_FALSE(f.sink->Send(0x100, kPayload));
  EXPECT_EQ(f.raw->open_calls, 2) << "phải lùi thêm một chu kỳ sau lần thử hỏng";
}

TEST(ReconnectingSink, SendFailureDoesNotLoseTheConnection) {
  Fixture f;
  f.raw->open_ok = true;
  f.sink->Open();
  f.raw->send_ok = false;
  EXPECT_FALSE(f.sink->Send(0x100, kPayload));
  EXPECT_TRUE(f.sink->connected()) << "bus-off phục hồi ở tầng link, socket vẫn dùng được";
  f.raw->send_ok = true;
  EXPECT_TRUE(f.sink->Send(0x100, kPayload));
  EXPECT_EQ(f.raw->open_calls, 1) << "không được mở lại chỉ vì một lần Send hỏng";
}

TEST(ReconnectingSink, CloseThenSendRetriesImmediately) {
  Fixture f;
  f.raw->open_ok = true;
  f.sink->Open();
  f.sink->Close();
  EXPECT_FALSE(f.sink->connected());
  EXPECT_EQ(f.raw->close_calls, 1);
  EXPECT_TRUE(f.sink->Send(0x100, kPayload));
  EXPECT_EQ(f.raw->open_calls, 2);
}
