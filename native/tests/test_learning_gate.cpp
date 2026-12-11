// native/tests/test_learning_gate.cpp
//
// Khoá chết hiệu chuẩn đo trên RPi4 ngày 8/10/2026: baseline sai -> báo động
// -> việc học bị khoá -> baseline sai không bao giờ được sửa. Hai đường dẫn
// tới đó: (1) báo động do TƯ THẾ ĐẦU (yaw 38°, camera đặt lệch) khoá việc học
// EAR dù mắt chẳng liên quan; (2) báo động do mắt nhưng baseline đã sai.
#include <gtest/gtest.h>

#include <vector>

#include "dms/fake_engine.h"
#include "dms/fsm.h"
#include "dms/memory_sink.h"
#include "dms/pipeline.h"
#include "dms/synthetic_source.h"

namespace {

dms::Signals Observed() {
  dms::Signals s;
  s.face_found = true;
  s.measurement_valid = true;
  s.calibrated = true;
  return s;
}

}  // namespace

TEST(LearningGate, HeadPoseAloneIsNotEyeEvidence) {
  dms::Signals s = Observed();
  s.yaw_deg = 38.0f;
  s.pitch_deg = -25.0f;
  EXPECT_FALSE(dms::EyeEvidenceAlarming(s, {}))
      << "quay đầu nhìn màn hình không nói gì về mí mắt";
}

TEST(LearningGate, HighPerclosIsEyeEvidence) {
  dms::Signals s = Observed();
  s.perclos = 0.30f;
  EXPECT_TRUE(dms::EyeEvidenceAlarming(s, {}));
}

TEST(LearningGate, SustainedClosureIsEyeEvidence) {
  dms::Signals s = Observed();
  s.longest_closure_s = 2.6f;
  EXPECT_TRUE(dms::EyeEvidenceAlarming(s, {}));
}

TEST(LearningGate, PerclosInsideTheHysteresisBandStillCounts) {
  // Đang hạ cấp, PERCLOS 0.08 dưới mốc vào 0.10 nhưng trên dải giữ 0.07:
  // FSM vẫn coi nó là nóng, nên cổng học cũng phải coi vậy.
  dms::Signals s = Observed();
  s.perclos = 0.08f;
  EXPECT_TRUE(dms::EyeEvidenceAlarming(s, {}));
}

TEST(LearningGate, MeshRoiUsesTheMediaPipeScale) {
  // Đo offline trên 317 khung có nhãn: ROI x1.25 cho khoảng tách mở/nhắm
  // +0.034, x1.5 cho +0.085. face_landmark được huấn luyện với ROI x1.5.
  EXPECT_FLOAT_EQ(dms::PipelineConfig{}.face_expand, 1.5f);
}

// ---------------------------------------------------------------------------
// End-to-end qua Pipeline với mesh giả có EAR điều khiển được.
// ---------------------------------------------------------------------------

namespace {

constexpr int kFps = 15;
constexpr int kLeft[6] = {33, 160, 158, 133, 153, 144};
constexpr int kRight[6] = {362, 385, 387, 263, 373, 380};

void PlaceEye(std::vector<float>* m, const int* e, float x0, float ear) {
  const float w = 0.1f, y = 0.4f, h = ear * w / 2.0f;   // EAR = 2h/w
  const float xs[6] = {x0, x0 + w / 3, x0 + 2 * w / 3, x0 + w, x0 + 2 * w / 3, x0 + w / 3};
  const float ys[6] = {y, y - h, y - h, y, y + h, y + h};
  for (int k = 0; k < 6; ++k) {
    (*m)[e[k] * 3] = xs[k];
    (*m)[e[k] * 3 + 1] = ys[k];
  }
}

std::vector<float> MeshWithEar(float ear) {
  std::vector<float> m(468 * 3, 0.3f);
  PlaceEye(&m, kLeft, 0.2f, ear);
  PlaceEye(&m, kRight, 0.6f, ear);
  return m;
}

struct Rig {
  explicit Rig(int seconds)
      : src(seconds * kFps, kFps),
        det(std::vector<float>{0.9f, 0.35f, 0.30f, 0.30f, 0.40f}),
        mesh(MeshWithEar(0.325f)),
        p(&src, &det, &mesh, &sink, {}) {}
  dms::DriverState RunFor(int seconds) {
    for (int i = 0; i < seconds * kFps; ++i) p.Tick();
    return p.stats().state;
  }
  dms::SyntheticFrameSource src;
  dms::FakeEngine det;
  dms::FakeEngine mesh;
  dms::MemoryCanSink sink;
  dms::Pipeline p;
};

}  // namespace

TEST(LearningGate, WrongBaselineDeadlockRecoversAfterTheFreezeBound) {
  Rig r(200);
  ASSERT_TRUE(r.p.Start());
  ASSERT_EQ(r.RunFor(20), dms::DriverState::kOk) << "hiệu chuẩn ở mức 0.325";

  // EAR mắt mở thật tụt xuống 0.19 (đổi tư thế): dưới ngưỡng
  // 0.325 x kClosedEarRatio = 0.211 ở mọi khung.
  r.mesh.SetOutput(MeshWithEar(0.19f));
  EXPECT_EQ(r.RunFor(30), dms::DriverState::kCritical)
      << "cơn báo động ngắn: DMS-02 vẫn khoá baseline như cũ";

  // Hết hạn đóng băng -> bỏ hiệu chuẩn -> FAULT -> học lại ở 0.19. PERCLOS
  // cũ chấm theo baseline đã bỏ cũng phải bị xoá, nếu không nó kéo hệ thống
  // vào CRITICAL ngay sau khi học lại và khoá chết lặp lại.
  EXPECT_EQ(r.RunFor(60), dms::DriverState::kOk);
}