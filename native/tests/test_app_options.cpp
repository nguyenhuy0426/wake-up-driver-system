// native/tests/test_app_options.cpp
// main.cpp không kiểm thử được: mọi thứ nằm trong anonymous namespace cùng
// đơn vị dịch với main(). Phần thuần logic (đọc tham số, mesh kịch bản,
// heartbeat khởi động) vì thế được tách sang dms/app.h — file này giữ nó
// đúng, để main.cpp chỉ còn phần nối dây với hệ điều hành.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "dms/app.h"
#include "dms/can_codec.h"
#include "dms/features.h"
#include "dms/memory_sink.h"

namespace {

// gtest chạy trong C++, còn ParseArgs nhận char** như main(): dựng mảng
// con trỏ không hằng để không phải const_cast rải rác trong test.
struct Argv {
  explicit Argv(std::vector<std::string> a) : store(std::move(a)) {
    for (auto& s : store) ptr.push_back(s.data());
  }
  int argc() const { return static_cast<int>(ptr.size()); }
  char** argv() { return ptr.data(); }
  std::vector<std::string> store;
  std::vector<char*> ptr;
};

}  // namespace

TEST(AppOptions, DefaultsMatchTheDeployedDaemon) {
  dms::Options o;
  EXPECT_EQ(o.iface, "can0");
  EXPECT_EQ(o.models, "/system/etc/dms/models");
  EXPECT_EQ(o.engine, "tflite");
  EXPECT_GT(o.fps, 0);
  EXPECT_GT(o.detect_every, 0);
  EXPECT_GT(o.threads, 0);
}

TEST(AppOptions, ParsesEveryOption) {
  Argv a({"dmsd", "--iface", "vcan0", "--models", "/tmp/m", "--engine", "fake",
          "--fps", "20", "--frames", "7", "--detect-every", "3", "--threads", "4"});
  dms::Options o;
  ASSERT_TRUE(dms::ParseArgs(a.argc(), a.argv(), &o));
  EXPECT_EQ(o.iface, "vcan0");
  EXPECT_EQ(o.models, "/tmp/m");
  EXPECT_EQ(o.engine, "fake");
  EXPECT_EQ(o.fps, 20);
  EXPECT_EQ(o.frames, 7);
  EXPECT_EQ(o.detect_every, 3);
  EXPECT_EQ(o.threads, 4);
}

TEST(AppOptions, NoArgumentsKeepsDefaults) {
  Argv a({"dmsd"});
  dms::Options o;
  EXPECT_TRUE(dms::ParseArgs(a.argc(), a.argv(), &o));
  EXPECT_EQ(o.iface, "can0");
}

TEST(AppOptions, RejectsAnOptionWithNoValue) {
  Argv a({"dmsd", "--iface"});
  dms::Options o;
  EXPECT_FALSE(dms::ParseArgs(a.argc(), a.argv(), &o));
}

TEST(AppOptions, RejectsUnknownOptions) {
  // Tuỳ chọn gõ sai mà bị bỏ qua nghĩa là dmsd chạy với cấu hình KHÁC cái
  // người vận hành nghĩ mình đã đặt — im lặng và sai.
  Argv a({"dmsd", "--ifce", "vcan0"});
  dms::Options o;
  EXPECT_FALSE(dms::ParseArgs(a.argc(), a.argv(), &o));
}

TEST(AppOptions, HelpIsNotAnError) {
  Argv a({"dmsd", "--help"});
  dms::Options o;
  EXPECT_FALSE(dms::ParseArgs(a.argc(), a.argv(), &o));
}

TEST(AppOptions, RejectsNonPositiveNumbers) {
  // fps = 0 làm DropLatePacer chia cho 0; detect_every = 0 làm chia dư cho 0.
  for (const char* flag : {"--fps", "--detect-every", "--threads"}) {
    Argv a({"dmsd", flag, "0"});
    dms::Options o;
    EXPECT_FALSE(dms::ParseArgs(a.argc(), a.argv(), &o)) << flag;
  }
}

TEST(AppOptions, UsageTextNamesTheBinaryAndEveryFlag) {
  const std::string u = dms::UsageText("/system/bin/dmsd");
  EXPECT_NE(u.find("/system/bin/dmsd"), std::string::npos);
  for (const char* flag : {"--iface", "--models", "--engine", "--fps",
                           "--frames", "--detect-every", "--threads"})
    EXPECT_NE(u.find(flag), std::string::npos) << flag;
}

TEST(ScriptedMesh, HasOpenEyesAndAClosedMouth) {
  // Mesh phẳng làm EAR suy biến → calibrator không bao giờ sẵn sàng → chạy khô
  // kẹt ở kCalibrating vĩnh viễn mà không có lỗi nào. Test này chốt rằng mesh
  // kịch bản hoá đi qua được đường thật.
  const std::vector<float> m = dms::ScriptedMesh();
  ASSERT_EQ(m.size(), 468u * 3u);
  EXPECT_GT(dms::ComputeEAR(m.data(), /*left=*/true), 0.2f);
  EXPECT_GT(dms::ComputeEAR(m.data(), /*left=*/false), 0.2f);
  EXPECT_LT(dms::ComputeMAR(m.data()), 0.3f);
}

TEST(BootHeartbeat, SendsOneDecodableCalibratingFrame) {
  // H14: ESP32 kêu 3 tiếng khi mất frame > 1 s, mà mở camera mất vài giây.
  dms::MemoryCanSink sink;
  ASSERT_TRUE(sink.Open());
  EXPECT_TRUE(dms::SendBootHeartbeat(&sink, 0x18FFD010));
  ASSERT_EQ(sink.sent().size(), 1u);
  dms::DmsPayload p;
  ASSERT_TRUE(dms::Decode(sink.sent()[0].payload, sink.sent()[0].id, &p));
  EXPECT_EQ(p.state, dms::DriverState::kCalibrating);
  EXPECT_EQ(p.seq, 0);
}

TEST(BootHeartbeat, ReportsFailureWhenTheBusIsDown) {
  // Trả về bool để main không nuốt lỗi: bus hỏng ngay lúc boot phải vào log.
  dms::MemoryCanSink sink;
  ASSERT_TRUE(sink.Open());
  sink.Close();
  EXPECT_FALSE(dms::SendBootHeartbeat(&sink, 0x18FFD010));
}
