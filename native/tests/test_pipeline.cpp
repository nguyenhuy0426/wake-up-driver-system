// native/tests/test_pipeline.cpp
#include <gtest/gtest.h>
#include <limits>
#include <vector>
#include "dms/can_codec.h"
#include "dms/fake_engine.h"
#include "dms/memory_sink.h"
#include "dms/pipeline.h"
#include "dms/synthetic_source.h"
#include "fake_vhal.h"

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

using dms_test::FakeVhal;

TEST(Pipeline, PublishesStateToVhalWhenASinkIsAttached) {
  dms::SyntheticFrameSource src(5, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  FakeVhal vhal;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  p.SetVhalSink(&vhal);
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 5; ++i) p.Tick();
  ASSERT_FALSE(vhal.writes.empty());
  EXPECT_EQ(vhal.writes[0].prop, dms::kPropDrowsinessState);
  // Chưa hiệu chuẩn xong trong 5 khung: phải là ErrorState, không phải KSS.
  EXPECT_LT(vhal.writes[0].value, 0);
}

// DMS-08: ứng dụng phải đọc được sức khoẻ camera/suy luận/CAN/hiệu chuẩn,
// mà hai property DDAW chuẩn không có chỗ chứa những thứ đó.
TEST(Pipeline, PublishesHealthStatusToTheVendorProperty) {
  dms::SyntheticFrameSource src(5, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  FakeVhal vhal;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  p.SetVhalSink(&vhal);
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 5; ++i) p.Tick();

  ASSERT_FALSE(vhal.vec_writes.empty());
  EXPECT_EQ(vhal.vec_writes[0].prop, dms::kPropDmsStatus);
  ASSERT_EQ(vhal.vec_writes[0].values.size(), dms::kDmsStatusFields);
  const int32_t flags = vhal.vec_writes[0].values[0];
  EXPECT_NE(flags & dms::kFlagCameraOk, 0) << "khung đang về thì camera là OK";
  EXPECT_NE(flags & dms::kFlagCanOk, 0) << "MemoryCanSink không bao giờ hỏng";
  EXPECT_EQ(flags & dms::kFlagCalibrated, 0) << "5 khung chưa đủ hiệu chuẩn";
  EXPECT_EQ(vhal.vec_writes[0].values[1], dms::kPerclosUnknown);
}

TEST(Pipeline, StatusReportsCanAsDownWhenTheBusIsDown) {
  dms::SyntheticFrameSource src(5, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  FakeVhal vhal;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  p.SetVhalSink(&vhal);
  ASSERT_TRUE(p.Start());
  sink.Close();  // bus rớt trước khung đầu tiên
  for (int i = 0; i < 5; ++i) p.Tick();
  ASSERT_FALSE(vhal.vec_writes.empty());
  EXPECT_EQ(vhal.vec_writes[0].values[0] & dms::kFlagCanOk, 0);
}

// dmsd thoát mà để lại KSS cuối cùng trong property store thì cụm đồng hồ sẽ
// hiển thị số đó mãi mãi, không cách nào biết nguồn đã chết.
TEST(Pipeline, StopAnnouncesUnknownSoStaleStateCannotLookHealthy) {
  dms::SyntheticFrameSource src(5, 30);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(FlatMesh());
  dms::MemoryCanSink sink;
  FakeVhal vhal;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  p.SetVhalSink(&vhal);
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 5; ++i) p.Tick();
  vhal.writes.clear();
  p.Stop();

  ASSERT_EQ(vhal.writes.size(), 2u);
  EXPECT_EQ(vhal.writes[0].prop, dms::kPropDrowsinessState);
  EXPECT_EQ(vhal.writes[0].value, dms::kErrOther);
  EXPECT_EQ(vhal.writes[1].prop, dms::kPropDrowsinessWarning);
  EXPECT_EQ(vhal.writes[1].value, dms::kErrOther);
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

// ===========================================================================
// DMS-01 / DMS-02 — tái hiện đúng hai kịch bản audit trên pipeline thật với
// engine kịch bản hoá. Đây là hồi quy đầu-cuối, không phải test đơn vị.
// ===========================================================================

namespace {

// Mesh có mắt mở đúng mức EAR yêu cầu và miệng đóng. EAR = (2*d)/(2*w) với
// d là khe mí và w = 0.10 là bề ngang mắt, nên d = ear * 0.10.
std::vector<float> MeshWithEar(float ear) {
  std::vector<float> p(468 * 3, 0.0f);
  auto set = [&p](int i, float x, float y) { p[i * 3] = x; p[i * 3 + 1] = y; };
  const float d = ear * 0.10f * 0.5f;            // nửa khe mí
  set(10, 0.50f, 0.15f); set(152, 0.50f, 0.85f); set(1, 0.50f, 0.55f);
  set(33, 0.30f, 0.400f); set(133, 0.40f, 0.400f);              // mắt trái
  set(160, 0.33f, 0.400f - d); set(144, 0.33f, 0.400f + d);
  set(158, 0.37f, 0.400f - d); set(153, 0.37f, 0.400f + d);
  set(362, 0.60f, 0.400f); set(263, 0.70f, 0.400f);             // mắt phải
  set(385, 0.63f, 0.400f - d); set(380, 0.63f, 0.400f + d);
  set(387, 0.67f, 0.400f - d); set(373, 0.67f, 0.400f + d);
  set(61, 0.42f, 0.720f); set(291, 0.58f, 0.720f);              // miệng đóng
  set(13, 0.50f, 0.712f); set(14, 0.50f, 0.728f);
  return p;
}

// Mesh trả toàn NaN: Invoke "thành công" nhưng không có phép đo nào dùng được.
std::vector<float> NanMesh() {
  return std::vector<float>(468 * 3, std::numeric_limits<float>::quiet_NaN());
}

// Engine mesh hỏng giữa đường: chạy tốt tới `fail_from` rồi thất bại hẳn.
class FlakyMesh : public dms::IInferenceEngine {
 public:
  FlakyMesh(std::vector<float> good, int fail_from)
      : good_(std::move(good)), fail_from_(fail_from) {}
  bool Load(const std::string&, int) override { return true; }
  bool Invoke(const float*, size_t, float* out, size_t out_len) override {
    if (++calls_ >= fail_from_ || out_len != good_.size()) return false;
    std::copy(good_.begin(), good_.end(), out);
    return true;
  }

 private:
  std::vector<float> good_;
  int fail_from_;
  int calls_ = 0;
};

dms::DriverState RunFrames(dms::Pipeline* p, int n) {
  for (int i = 0; i < n; ++i) p->Tick();
  return p->stats().state;
}

}  // namespace

TEST(Pipeline, DegenerateMeshAtBootFaultsInsteadOfCalibratingForever) {
  // Audit DMS-01: mesh suy biến ngay lúc boot -> state=kCalibrating sau 80 s.
  // kCalibrating là heartbeat HỢP LỆ, nên ESP32 im lặng suốt 80 giây đó.
  dms::SyntheticFrameSource src(4000, 15);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(NanMesh());
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  EXPECT_EQ(RunFrames(&p, 15 * 80), dms::DriverState::kFault)
      << "mesh vô nghĩa suốt 80 giây phải là FAULT, không phải kCalibrating";
}

TEST(Pipeline, MeshFailingMidDriveFaultsInsteadOfReportingOk) {
  // Audit DMS-01: mesh Invoke thất bại từ frame 100 -> state=kOk sau 80 s,
  // vì face_found lấy từ bbox của detector chứ không từ phép đo.
  dms::SyntheticFrameSource src(4000, 15);
  dms::FakeEngine det(FaceFound());
  FlakyMesh mesh(MeshWithEar(0.30f), /*fail_from=*/100);
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  EXPECT_EQ(RunFrames(&p, 15 * 80), dms::DriverState::kFault)
      << "mất phép đo giữa đường phải báo FAULT, không được phát kOk";
}

TEST(Pipeline, ProlongedClosureNeverRelaxesBackToOk) {
  // Audit DMS-02: CRITICAL ở frame 200 trở về OK ở frame 2999 dù mắt vẫn
  // nhắm, vì calibrator học chính EAR mắt nhắm thành baseline mới.
  dms::SyntheticFrameSource src(4000, 15);
  dms::FakeEngine det(FaceFound());
  dms::FakeEngine mesh(MeshWithEar(0.30f));
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());

  ASSERT_EQ(RunFrames(&p, 200), dms::DriverState::kOk);   // hiệu chuẩn mắt mở

  mesh.SetOutput(MeshWithEar(0.05f));                     // rồi nhắm và giữ
  ASSERT_EQ(RunFrames(&p, 100), dms::DriverState::kCritical);

  EXPECT_NE(RunFrames(&p, 2700), dms::DriverState::kOk)
      << "mắt vẫn nhắm mà quay về OK nghĩa là baseline đã học nhầm mắt nhắm";
}
