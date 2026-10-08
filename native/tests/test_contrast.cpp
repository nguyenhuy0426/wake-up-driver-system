// native/tests/test_contrast.cpp
//
// Chuẩn hoá tương phản cho ROI mặt trước mesh. Đo trên 286 khung tối ở RPi4:
// không chuẩn hoá, cổng presence của mesh chỉ qua 72%; có chuẩn hoá, 100%.
// Ban ngày khoảng tách EAR mở/nhắm không xấu đi (+0.085 -> +0.096).
#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

#include "dms/preprocess.h"

namespace {

// ROI tối: độ sáng trải từ 0.01 tới 0.05 theo vị trí pixel, xám (R=G=B).
std::vector<float> DarkRamp(size_t n) {
  std::vector<float> v(n * 3);
  for (size_t i = 0; i < n; ++i)
    for (int c = 0; c < 3; ++c) v[i * 3 + c] = 0.01f + 0.04f * i / (n - 1);
  return v;
}

}  // namespace

TEST(NormalizeRoiContrast, StretchesADarkRoiToTheFullRange) {
  auto v = DarkRamp(1000);
  dms::NormalizeRoiContrast(v.data(), 1000, 1.0f);
  EXPECT_LE(*std::min_element(v.begin(), v.end()), 0.02f);
  EXPECT_GE(*std::max_element(v.begin(), v.end()), 0.98f);
}

TEST(NormalizeRoiContrast, PreservesIntensityOrder) {
  auto v = DarkRamp(500);
  dms::NormalizeRoiContrast(v.data(), 500, 0.8f);
  for (size_t i = 1; i < 500; ++i) ASSERT_GE(v[i * 3], v[(i - 1) * 3]);
}

TEST(NormalizeRoiContrast, GammaBelowOneLiftsMidtones) {
  auto lin = DarkRamp(1001), gam = DarkRamp(1001);
  dms::NormalizeRoiContrast(lin.data(), 1001, 1.0f);
  dms::NormalizeRoiContrast(gam.data(), 1001, 0.8f);
  EXPECT_GT(gam[500 * 3], lin[500 * 3] + 0.03f);
}

TEST(NormalizeRoiContrast, LeavesAFlatRoiAlone) {
  // Không có tương phản thì không có gì để kéo — kéo dải 0 là khuếch đại nhiễu
  // lượng tử hoá thành một khuôn mặt ma.
  std::vector<float> v(300 * 3, 0.3f);
  dms::NormalizeRoiContrast(v.data(), 300, 0.8f);
  for (float x : v) ASSERT_FLOAT_EQ(x, 0.3f);
}

TEST(NormalizeRoiContrast, OutputStaysInsideTheModelInputRange) {
  auto v = DarkRamp(200);
  v[0] = v[1] = v[2] = 0.0f;   // ngoại lai dưới p1
  v[3] = v[4] = v[5] = 1.0f;   // ngoại lai trên p99
  dms::NormalizeRoiContrast(v.data(), 200, 0.8f);
  for (float x : v) {
    ASSERT_GE(x, 0.0f);
    ASSERT_LE(x, 1.0f);
  }
}

// ---------------------------------------------------------------------------
// Nối dây: mesh trong Pipeline phải thật sự nhận ROI đã chuẩn hoá.
// ---------------------------------------------------------------------------

#include "dms/fake_engine.h"
#include "dms/memory_sink.h"
#include "dms/pipeline.h"

namespace {

// Phòng tối: Y chỉ trải 16..40 (đen theo BT.601 tới xám rất tối).
class DarkSource : public dms::IFrameSource {
 public:
  DarkSource() : y_(kW * kH), u_(kW * kH / 4, 128), v_(kW * kH / 4, 128) {
    for (int j = 0; j < kH; ++j)
      for (int i = 0; i < kW; ++i) y_[j * kW + i] = static_cast<uint8_t>(16 + 24 * i / kW);
  }
  bool Open() override { return true; }
  bool NextFrame(dms::Frame* f) override {
    f->ts_us = (n_++) * 66'000;
    f->width = kW; f->height = kH;
    f->y = y_.data(); f->u = u_.data(); f->v = v_.data();
    f->y_stride = kW; f->uv_stride = kW / 2;
    return true;
  }
  void Close() override {}

 private:
  static constexpr int kW = 320, kH = 240;
  std::vector<uint8_t> y_, u_, v_;
  int n_ = 0;
};

class RecordingMesh : public dms::FakeEngine {
 public:
  RecordingMesh() : FakeEngine(std::vector<float>(468 * 3, 0.3f)) {}
  bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) override {
    seen.assign(in, in + in_len);
    return FakeEngine::Invoke(in, in_len, out, out_len);
  }
  std::vector<float> seen;
};

}  // namespace

TEST(NormalizeRoiContrast, PipelineFeedsTheMeshANormalizedRoi) {
  DarkSource src;
  dms::FakeEngine det(std::vector<float>{0.9f, 0.25f, 0.25f, 0.5f, 0.5f});
  RecordingMesh mesh;
  dms::MemoryCanSink sink;
  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  p.Tick();
  ASSERT_FALSE(mesh.seen.empty()) << "mesh phải được gọi khi detector thấy mặt";
  EXPECT_GE(*std::max_element(mesh.seen.begin(), mesh.seen.end()), 0.95f)
      << "ROI tối phải được kéo dải trước khi tới mesh";
}
