// native/tests/test_pipeline.cpp
#include <gtest/gtest.h>
#include <vector>
#include "dms/can_codec.h"
#include "dms/fake_engine.h"
#include "dms/memory_sink.h"
#include "dms/pipeline.h"
#include "dms/synthetic_source.h"

namespace {

// Detector giả: điểm tin cậy cao + bbox mặt ở giữa khung, theo bố cục
// {score, x, y, w, h} chuẩn hoá trong ảnh đã letterbox.
std::vector<float> FaceFound() { return {0.9f, 0.35f, 0.30f, 0.30f, 0.40f}; }
std::vector<float> NoFace() { return {0.05f, 0.0f, 0.0f, 0.0f, 0.0f}; }
std::vector<float> FlatMesh() { return std::vector<float>(468 * 3, 0.3f); }

}  // namespace

TEST(Pipeline, EmitsCanFrameEveryTick) {
  dms::SyntheticFrameSource src(/*n_frames=*/10, /*fps=*/30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 10; ++i) EXPECT_TRUE(p.Tick());
  EXPECT_EQ(sink.sent().size(), 10u);
}

TEST(Pipeline, StopsWhenTheSourceIsExhausted) {
  dms::SyntheticFrameSource src(3, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 3; ++i) ASSERT_TRUE(p.Tick());
  EXPECT_FALSE(p.Tick());
  EXPECT_EQ(sink.sent().size(), 3u);
}

TEST(Pipeline, SequenceCounterIncrementsMonotonically) {
  dms::SyntheticFrameSource src(5, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 5; ++i) p.Tick();
  ASSERT_EQ(sink.sent().size(), 5u);
  for (size_t i = 1; i < sink.sent().size(); ++i)
    EXPECT_EQ(static_cast<uint8_t>(sink.sent()[i - 1].payload[3] + 1),
              sink.sent()[i].payload[3]);
}

TEST(Pipeline, RunsDetectorOnlyEveryNthFrame) {
  // Tối ưu lớn nhất: detector mỗi 5 frame, mesh mỗi frame.
  dms::SyntheticFrameSource src(20, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 20; ++i) p.Tick();
  EXPECT_LE(det.invoke_count(), 5) << "detector chạy quá thường xuyên";
  EXPECT_EQ(mesh.invoke_count(), 20);
}

TEST(Pipeline, RedetectsEveryFrameWhileTheTrackIsLost) {
  // Mặt trong khung 5 frame/lần chỉ đúng khi ĐANG bám được. Mất bám mà vẫn
  // đợi tới nhịp thứ 5 nghĩa là mù thêm 4 frame mỗi lần tài xế quay lại.
  dms::SyntheticFrameSource src(10, 30);
  dms::FakeEngine det(NoFace());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 10; ++i) p.Tick();
  EXPECT_EQ(det.invoke_count(), 10);
  EXPECT_EQ(mesh.invoke_count(), 0) << "không có mặt thì không được chạy mesh";
}

TEST(Pipeline, PublishesCalibratingStateBeforeCalibratorReady) {
  dms::SyntheticFrameSource src(3, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  p.Tick();
  ASSERT_FALSE(sink.sent().empty());
  EXPECT_EQ(sink.sent()[0].payload[0],
            static_cast<uint8_t>(dms::DriverState::kCalibrating));
  EXPECT_EQ(sink.sent()[0].payload[4] & 0x08, 0) << "cờ calibrated phải còn tắt";
}

TEST(Pipeline, ReportsFaultWhenDetectorFindsNoFace) {
  dms::SyntheticFrameSource src(100, 30);
  dms::FakeEngine det(NoFace());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 100; ++i) p.Tick();
  ASSERT_FALSE(sink.sent().empty());
  EXPECT_EQ(sink.sent().back().payload[0],
            static_cast<uint8_t>(dms::DriverState::kFault));
}

TEST(Pipeline, EveryPublishedFrameCarriesAValidCrc) {
  dms::SyntheticFrameSource src(8, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 8; ++i) p.Tick();
  ASSERT_EQ(sink.sent().size(), 8u);
  for (const auto& f : sink.sent()) {
    dms::DmsPayload out;
    EXPECT_TRUE(dms::Decode(f.payload, f.id, &out));
  }
}

TEST(Pipeline, KeepsRunningAndCountsFailuresWhenTheSinkIsDown) {
  // Bus rớt không được làm dừng vòng lặp: mất CAN thì tài xế vẫn đang lái,
  // và dmsd phải còn sống để phát lại ngay khi bus lên.
  dms::SyntheticFrameSource src(6, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  p.Tick();
  sink.Close();                       // bus rớt giữa chừng
  for (int i = 0; i < 5; ++i) EXPECT_TRUE(p.Tick());
  EXPECT_EQ(p.stats().send_failures, 5u);
  EXPECT_EQ(p.stats().frames, 6u);
}

TEST(Pipeline, StartFailsWhenTheSinkCannotOpen) {
  // Sink hỏng lúc khởi động là lỗi cấu hình. Chạy tiếp và ghi log lặng lẽ sẽ
  // cho ra một dmsd "khoẻ mạnh" không hề nối với còi báo.
  class DeadSink : public dms::ICanSink {
   public:
    bool Open() override { return false; }
    bool Send(uint32_t, const uint8_t*) override { return false; }
    void Close() override {}
  };
  dms::SyntheticFrameSource src(1, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  DeadSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  EXPECT_FALSE(p.Start());
}

TEST(Pipeline, ReportsMeasuredFpsFromFrameTimestamps) {
  dms::SyntheticFrameSource src(40, 15);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 40; ++i) p.Tick();
  EXPECT_NEAR(p.stats().fps, 15.0f, 1.0f);
  EXPECT_NEAR(dms::DecodeFps(sink.sent().back().payload[2]), 15.0f, 0.5f);
}

TEST(SyntheticFrameSource, AdvancesTimestampsAtTheRequestedRate) {
  dms::SyntheticFrameSource src(3, 30);
  ASSERT_TRUE(src.Open());
  dms::Frame a{}, b{};
  ASSERT_TRUE(src.NextFrame(&a));
  ASSERT_TRUE(src.NextFrame(&b));
  EXPECT_EQ(b.ts_us - a.ts_us, 33'333);
  EXPECT_EQ(a.width, 640);
  EXPECT_EQ(a.height, 480);
  ASSERT_NE(a.y, nullptr);
}

TEST(SyntheticFrameSource, DrawsABrightFaceOnADarkBackground) {
  // Nếu khung sinh ra phẳng lì thì mọi test pipeline ở trên chỉ đang kiểm tra
  // engine giả, không kiểm tra đường đi của pixel.
  dms::SyntheticFrameSource src(1, 30);
  ASSERT_TRUE(src.Open());
  dms::Frame f{};
  ASSERT_TRUE(src.NextFrame(&f));
  const uint8_t center = f.y[static_cast<size_t>(f.height / 2) * f.y_stride + f.width / 2];
  const uint8_t corner = f.y[0];
  EXPECT_GT(center, corner + 100);
}

// ---- Công bố song song qua VHAL (Task 3.6) -------------------------------

namespace {
class CountingVhal : public dms::IVhalSink {
 public:
  bool SetInt32(int32_t prop, int32_t, int32_t value) override {
    if (prop == dms::kPropDrowsinessState) last_state = value;
    ++writes;
    return true;
  }
  int32_t last_state = 0;
  int writes = 0;
};
}  // namespace

TEST(Pipeline, PublishesStateToVhalWhenASinkIsAttached) {
  dms::SyntheticFrameSource src(5, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  CountingVhal vhal;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  p.SetVhalSink(&vhal);
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 5; ++i) p.Tick();
  EXPECT_GT(vhal.writes, 0);
  // Chưa hiệu chuẩn xong trong 5 khung: phải là ErrorState, không phải KSS.
  EXPECT_LT(vhal.last_state, 0);
}

// VHAL chỉ có trên thiết bị; trên host và trong bench thì không có. Thiếu nó
// không được làm vòng lặp chết.
TEST(Pipeline, RunsFineWithNoVhalSink) {
  dms::SyntheticFrameSource src(3, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 3; ++i) EXPECT_TRUE(p.Tick());
  EXPECT_EQ(sink.sent().size(), 3u);
}
