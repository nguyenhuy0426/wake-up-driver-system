// native/tests/test_blazeface.cpp
//
// DMS-06: pipeline đòi detector trả đúng 5 float {score,x,y,w,h}, nhưng
// BlazeFace short-range CHÍNH THỨC của MediaPipe không trả thứ đó. Nó trả hai
// tensor thô — regressors 1x896x16 và classificators 1x896x1 (logit) — trên
// input 128x128 miền [-1,1]. Adapter là chỗ khoảng cách đó được đóng lại, và
// đây là bộ test giữ nó đúng hợp đồng thượng nguồn.
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "dms/blazeface.h"
#include "dms/app.h"
#include "dms/fake_engine.h"
#include "dms/memory_sink.h"
#include "dms/pipeline.h"
#include "dms/synthetic_source.h"

namespace {

constexpr int kIn = dms::kBlazeFaceInputSize;      // 128
constexpr size_t kBoxes = dms::kBlazeFaceNumBoxes; // 896
constexpr size_t kCoords = dms::kBlazeFaceNumCoords; // 16

// Logit đủ lớn để sigmoid ~1, nhưng chưa chạm ngưỡng kẹp 100.
constexpr float kHighLogit = 8.0f;
constexpr float kLowLogit = -8.0f;

// Engine giả nhiều tensor ra: ghi lại input đã nhận và trả lại bộ tensor
// do test dựng sẵn.
class FakeMultiEngine : public dms::IInferenceEngine {
 public:
  FakeMultiEngine()
      : regressors(kBoxes * kCoords, 0.0f), scores(kBoxes, kLowLogit) {}

  bool Load(const std::string&, int) override { return loads_ok; }

  bool Invoke(const float*, size_t, float*, size_t) override {
    return false;  // model này nhiều tensor ra; đường một tensor không dùng
  }

  bool InvokeMulti(const float* in, size_t in_len,
                   const dms::OutputTensor* outs, size_t n_outs) override {
    last_input.assign(in, in + in_len);
    ++invocations;
    if (!invoke_ok || n_outs != 2) return false;
    if (outs[0].len != regressors.size() || outs[1].len != scores.size())
      return false;
    std::memcpy(outs[0].data, regressors.data(),
                regressors.size() * sizeof(float));
    std::memcpy(outs[1].data, scores.data(), scores.size() * sizeof(float));
    return true;
  }

  // Đặt một khuôn mặt tại anchor `idx`, lệch tâm (dx,dy) và kích thước (w,h)
  // tính theo PIXEL của ảnh 128x128 — đúng đơn vị mà model thật phát ra.
  void PlaceFace(size_t idx, float dx_px, float dy_px, float w_px, float h_px,
                 float logit = kHighLogit) {
    float* b = &regressors[idx * kCoords];
    b[0] = dx_px; b[1] = dy_px; b[2] = w_px; b[3] = h_px;
    scores[idx] = logit;
  }

  std::vector<float> regressors, scores, last_input;
  int invocations = 0;
  bool loads_ok = true, invoke_ok = true;
};

float Sigmoid(float x) { return 1.0f / (1.0f + std::exp(-x)); }

}  // namespace

// ---------------------------------------------------------------------------
// Anchors — phải khớp SsdAnchorsCalculator của graph short-range.
// ---------------------------------------------------------------------------

TEST(BlazeFaceAnchors, MatchesTheOfficialShortRangeLayout) {
  const auto a = dms::MakeShortRangeAnchors(kIn);
  // 16x16 x2 (stride 8) + 8x8 x6 (ba tầng stride 16) = 512 + 384.
  ASSERT_EQ(a.size(), kBoxes);
}

TEST(BlazeFaceAnchors, FirstLayerHasTwoAnchorsPerCellOnAnEightPixelStride) {
  const auto a = dms::MakeShortRangeAnchors(kIn);
  // Tầng đầu: feature map 128/8 = 16, tâm ô (0,0) là (0.5/16, 0.5/16).
  EXPECT_FLOAT_EQ(a[0].x_center, 0.5f / 16.0f);
  EXPECT_FLOAT_EQ(a[0].y_center, 0.5f / 16.0f);
  // Hai anchor cùng ô có cùng tâm (fixed_anchor_size + tỉ lệ nội suy).
  EXPECT_FLOAT_EQ(a[1].x_center, a[0].x_center);
  EXPECT_FLOAT_EQ(a[1].y_center, a[0].y_center);
  // Ô kế tiếp dịch đúng một bước feature map.
  EXPECT_FLOAT_EQ(a[2].x_center, 1.5f / 16.0f);
  EXPECT_FLOAT_EQ(a[2].y_center, 0.5f / 16.0f);
}

TEST(BlazeFaceAnchors, SecondLayerStartsAt512WithASixteenPixelStride) {
  const auto a = dms::MakeShortRangeAnchors(kIn);
  // Ba tầng stride 16 gộp lại: 6 anchor mỗi ô trên feature map 8x8.
  EXPECT_FLOAT_EQ(a[512].x_center, 0.5f / 8.0f);
  EXPECT_FLOAT_EQ(a[512].y_center, 0.5f / 8.0f);
  for (size_t k = 512; k < 518; ++k) {
    EXPECT_FLOAT_EQ(a[k].x_center, a[512].x_center) << "anchor " << k;
    EXPECT_FLOAT_EQ(a[k].y_center, a[512].y_center) << "anchor " << k;
  }
  EXPECT_FLOAT_EQ(a[518].x_center, 1.5f / 8.0f);
}

// ---------------------------------------------------------------------------
// Decode — quy ước reverse_output_order và chia cho x_scale = input_size.
// ---------------------------------------------------------------------------

TEST(BlazeFaceDecode, PlacesTheBoxRelativeToItsAnchorInNormalizedCoords) {
  const auto anchors = dms::MakeShortRangeAnchors(kIn);
  std::vector<float> reg(kBoxes * kCoords, 0.0f);
  std::vector<float> sc(kBoxes, kLowLogit);
  // Anchor 0 ở (0.03125, 0.03125). Lệch +16 px = +0.125 chuẩn hoá, khung
  // 32x32 px = 0.25x0.25 chuẩn hoá.
  reg[0] = 16.0f; reg[1] = 16.0f; reg[2] = 32.0f; reg[3] = 32.0f;
  sc[0] = kHighLogit;

  const auto d = dms::DecodeBlazeFace(reg.data(), sc.data(), anchors, kIn, 0.5f);
  ASSERT_EQ(d.size(), 1u);
  const float cx = 0.5f / 16.0f + 0.125f, cy = cx;
  EXPECT_NEAR(d[0].box.w, 0.25f, 1e-5f);
  EXPECT_NEAR(d[0].box.h, 0.25f, 1e-5f);
  EXPECT_NEAR(d[0].box.x, cx - 0.125f, 1e-5f);
  EXPECT_NEAR(d[0].box.y, cy - 0.125f, 1e-5f);
  EXPECT_NEAR(d[0].score, Sigmoid(kHighLogit), 1e-5f);
}

TEST(BlazeFaceDecode, ReadsRawBoxesAsXYWHNotYXHW) {
  // reverse_output_order = true trong graph chính thức. Đọc nhầm thứ tự làm
  // khung xoay 90 độ mà điểm tin cậy vẫn cao — hỏng im lặng đúng nghĩa.
  const auto anchors = dms::MakeShortRangeAnchors(kIn);
  std::vector<float> reg(kBoxes * kCoords, 0.0f);
  std::vector<float> sc(kBoxes, kLowLogit);
  reg[0] = 0.0f; reg[1] = 0.0f;
  reg[2] = 64.0f;   // w = 0.5
  reg[3] = 16.0f;   // h = 0.125
  sc[0] = kHighLogit;

  const auto d = dms::DecodeBlazeFace(reg.data(), sc.data(), anchors, kIn, 0.5f);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_NEAR(d[0].box.w, 0.5f, 1e-5f);
  EXPECT_NEAR(d[0].box.h, 0.125f, 1e-5f);
}

TEST(BlazeFaceDecode, DropsBoxesUnderTheScoreThreshold) {
  const auto anchors = dms::MakeShortRangeAnchors(kIn);
  std::vector<float> reg(kBoxes * kCoords, 0.0f);
  std::vector<float> sc(kBoxes, kLowLogit);
  reg[2] = 32.0f; reg[3] = 32.0f;
  sc[0] = 0.0f;   // sigmoid(0) = 0.5, đúng bằng ngưỡng chứ không vượt

  EXPECT_TRUE(dms::DecodeBlazeFace(reg.data(), sc.data(), anchors, kIn, 0.6f).empty());
  EXPECT_EQ(dms::DecodeBlazeFace(reg.data(), sc.data(), anchors, kIn, 0.4f).size(), 1u);
}

TEST(BlazeFaceDecode, ClipsExtremeLogitsInsteadOfProducingNaN) {
  // score_clipping_thresh = 100 tồn tại vì exp(-(-1e9)) tràn. Không kẹp thì
  // điểm ra NaN, và NaN lọt qua mọi phép so sánh mà không kích hoạt nhánh nào.
  const auto anchors = dms::MakeShortRangeAnchors(kIn);
  std::vector<float> reg(kBoxes * kCoords, 0.0f);
  std::vector<float> sc(kBoxes, -1e9f);
  reg[2] = 32.0f; reg[3] = 32.0f;
  sc[0] = 1e9f;

  const auto d = dms::DecodeBlazeFace(reg.data(), sc.data(), anchors, kIn, 0.5f);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_TRUE(std::isfinite(d[0].score));
  EXPECT_NEAR(d[0].score, 1.0f, 1e-6f);
}

TEST(BlazeFaceDecode, RejectsDegenerateBoxesInsteadOfEmittingThem) {
  // Khung rộng/cao <= 0 làm CropToRgb trả false mãi mãi; loại ngay tại nguồn.
  const auto anchors = dms::MakeShortRangeAnchors(kIn);
  std::vector<float> reg(kBoxes * kCoords, 0.0f);
  std::vector<float> sc(kBoxes, kLowLogit);
  reg[2] = 0.0f; reg[3] = 32.0f;
  sc[0] = kHighLogit;
  EXPECT_TRUE(dms::DecodeBlazeFace(reg.data(), sc.data(), anchors, kIn, 0.5f).empty());
}

// ---------------------------------------------------------------------------
// NMS và chọn khuôn mặt tài xế.
// ---------------------------------------------------------------------------

TEST(BlazeFaceNms, SuppressesDuplicatesButKeepsASeparateFace) {
  std::vector<dms::Detection> d = {
      {0.9f, {0.10f, 0.10f, 0.20f, 0.20f}},
      {0.8f, {0.11f, 0.11f, 0.20f, 0.20f}},   // chồng gần hết lên khung trên
      {0.7f, {0.60f, 0.60f, 0.20f, 0.20f}},   // hành khách, không chồng
  };
  const auto kept = dms::NonMaxSuppression(d, 0.3f);
  ASSERT_EQ(kept.size(), 2u);
  EXPECT_FLOAT_EQ(kept[0].score, 0.9f) << "phải giữ khung điểm cao nhất";
  EXPECT_FLOAT_EQ(kept[1].score, 0.7f);
}

TEST(BlazeFaceNms, KeepsBoxesThatMerelyTouch) {
  std::vector<dms::Detection> d = {
      {0.9f, {0.0f, 0.0f, 0.2f, 0.2f}},
      {0.8f, {0.2f, 0.0f, 0.2f, 0.2f}},   // kề cạnh, IoU = 0
  };
  EXPECT_EQ(dms::NonMaxSuppression(d, 0.3f).size(), 2u);
}

TEST(BlazeFaceDriverSelection, PicksTheLargestFaceNotTheHighestScore) {
  // Tài xế ngồi gần camera nhất nên khuôn mặt lớn nhất. Chọn theo điểm tin cậy
  // sẽ nhảy sang hành khách ghế sau bất cứ lúc nào model tự tin hơn về họ.
  const std::vector<dms::Detection> d = {
      {0.99f, {0.70f, 0.10f, 0.10f, 0.10f}},   // hành khách, xa, điểm cao
      {0.70f, {0.20f, 0.20f, 0.30f, 0.30f}},   // tài xế, gần
  };
  const dms::Detection* pick = dms::SelectDriverFace(d);
  ASSERT_NE(pick, nullptr);
  EXPECT_FLOAT_EQ(pick->box.w, 0.30f);
}

TEST(BlazeFaceDriverSelection, ReturnsNullWhenNothingWasDetected) {
  EXPECT_EQ(dms::SelectDriverFace({}), nullptr);
}

// ---------------------------------------------------------------------------
// Adapter — đầu ra phải khớp hợp đồng 5 float mà Pipeline::MaybeDetect đọc.
// ---------------------------------------------------------------------------

TEST(BlazeFaceDetector, EmitsTheFiveFloatContractThePipelineReads) {
  FakeMultiEngine raw;
  raw.PlaceFace(/*idx=*/0, /*dx_px=*/16.0f, /*dy_px=*/16.0f,
                /*w_px=*/32.0f, /*h_px=*/32.0f);
  dms::BlazeFaceDetector det(&raw);
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));

  std::vector<float> in(static_cast<size_t>(kIn) * kIn * 3, 0.5f);
  float out[5] = {0, 0, 0, 0, 0};
  ASSERT_TRUE(det.Invoke(in.data(), in.size(), out, 5));

  EXPECT_NEAR(out[0], Sigmoid(kHighLogit), 1e-5f);
  EXPECT_NEAR(out[3], 0.25f, 1e-5f);
  EXPECT_NEAR(out[4], 0.25f, 1e-5f);
}

TEST(BlazeFaceDetector, RemapsPixelsFromZeroOneToMinusOneOne) {
  // Pipeline tiền xử lý ra [0,1]; graph chính thức được huấn luyện trên
  // [-1,1]. Bỏ bước này thì model chạy trên phân bố nó chưa từng thấy: điểm
  // tin cậy tụt, và triệu chứng ở phía người dùng chỉ là "hay mất mặt".
  FakeMultiEngine raw;
  dms::BlazeFaceDetector det(&raw);
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));

  std::vector<float> in(static_cast<size_t>(kIn) * kIn * 3, 0.0f);
  in[0] = 0.0f; in[1] = 0.5f; in[2] = 1.0f;
  float out[5];
  det.Invoke(in.data(), in.size(), out, 5);

  ASSERT_EQ(raw.last_input.size(), in.size());
  EXPECT_FLOAT_EQ(raw.last_input[0], -1.0f);
  EXPECT_FLOAT_EQ(raw.last_input[1], 0.0f);
  EXPECT_FLOAT_EQ(raw.last_input[2], 1.0f);
}

TEST(BlazeFaceDetector, RefusesInputOfTheWrongSizeInsteadOfReadingGarbage) {
  // PipelineConfig mặc định det_size = 192. Đưa 192x192 vào model 128x128 mà
  // không kiểm là đọc tràn/thiếu tensor — phải trả false để FSM thấy mất quan
  // sát (DMS-01) thay vì bịa ra một khuôn mặt.
  FakeMultiEngine raw;
  dms::BlazeFaceDetector det(&raw);
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));

  std::vector<float> wrong(192u * 192u * 3u, 0.5f);
  float out[5];
  EXPECT_FALSE(det.Invoke(wrong.data(), wrong.size(), out, 5));
  EXPECT_EQ(raw.invocations, 0) << "không được gọi model với input sai cỡ";
}

TEST(BlazeFaceDetector, RefusesAnOutputBufferThatIsNotFiveFloats) {
  FakeMultiEngine raw;
  dms::BlazeFaceDetector det(&raw);
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));
  std::vector<float> in(static_cast<size_t>(kIn) * kIn * 3, 0.5f);
  float out[4];
  EXPECT_FALSE(det.Invoke(in.data(), in.size(), out, 4));
}

TEST(BlazeFaceDetector, ReportsNoFaceWithZeroScoreRatherThanFailing) {
  // Không có mặt trong khung là chuyện bình thường, không phải lỗi engine.
  // Pipeline phân biệt hai thứ này: score < ngưỡng thì has_face_ = false.
  FakeMultiEngine raw;   // mọi logit đều thấp
  dms::BlazeFaceDetector det(&raw);
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));
  std::vector<float> in(static_cast<size_t>(kIn) * kIn * 3, 0.5f);
  float out[5] = {9, 9, 9, 9, 9};
  EXPECT_TRUE(det.Invoke(in.data(), in.size(), out, 5));
  EXPECT_FLOAT_EQ(out[0], 0.0f);
}

TEST(BlazeFaceDetector, PropagatesEngineFailure) {
  FakeMultiEngine raw;
  raw.invoke_ok = false;
  dms::BlazeFaceDetector det(&raw);
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));
  std::vector<float> in(static_cast<size_t>(kIn) * kIn * 3, 0.5f);
  float out[5];
  EXPECT_FALSE(det.Invoke(in.data(), in.size(), out, 5));
}

TEST(BlazeFaceDetector, LoadFailureIsNotSwallowed) {
  FakeMultiEngine raw;
  raw.loads_ok = false;
  dms::BlazeFaceDetector det(&raw);
  EXPECT_FALSE(det.Load("missing.tflite", 2));
}

TEST(BlazeFaceDetector, PicksTheDriverWhenTwoFacesAreInFrame) {
  FakeMultiEngine raw;
  // Anchor 0 quanh (0.031, 0.031): hành khách nhỏ, điểm rất cao.
  raw.PlaceFace(0, 0.0f, 0.0f, 12.0f, 12.0f, 9.0f);
  // Anchor 700 nằm ở tầng stride 16, xa hẳn — tài xế, khung lớn hơn nhiều.
  raw.PlaceFace(700, 0.0f, 0.0f, 48.0f, 48.0f, 2.0f);

  dms::BlazeFaceDetector det(&raw);
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));
  std::vector<float> in(static_cast<size_t>(kIn) * kIn * 3, 0.5f);
  float out[5];
  ASSERT_TRUE(det.Invoke(in.data(), in.size(), out, 5));
  EXPECT_NEAR(out[3], 48.0f / kIn, 1e-5f) << "phải là khung của tài xế";
}

// ---------------------------------------------------------------------------
// DMS-06: nối dây. Adapter đúng mà cấu hình sai thì detector không bao giờ
// chạy được một lần nào trên thiết bị.
// ---------------------------------------------------------------------------

TEST(BlazeFaceWiring, PipelineDefaultDetSizeMatchesTheModelInput) {
  // Tiền xử lý dựng đệm det_size x det_size x 3 rồi đưa thẳng cho detector.
  // Lệch cỡ là mọi Invoke đều trả false — trên host với FakeEngine không ai
  // thấy, vì FakeEngine bỏ qua in_len.
  const dms::PipelineConfig cfg;
  EXPECT_EQ(cfg.det_size, dms::kBlazeFaceInputSize);
}

TEST(BlazeFaceDetector, CanOwnTheRawEngineItWraps) {
  // main.cpp trả về một unique_ptr<IInferenceEngine> duy nhất cho pipeline.
  // Không có đường sở hữu thì TfliteEngine bị bọc sẽ chết trước adapter.
  auto raw = std::make_unique<FakeMultiEngine>();
  raw->PlaceFace(0, 0.0f, 0.0f, 32.0f, 32.0f);
  dms::BlazeFaceDetector det(std::move(raw));
  ASSERT_TRUE(det.Load("blazeface.tflite", 2));

  std::vector<float> in(static_cast<size_t>(kIn) * kIn * 3, 0.5f);
  float out[5];
  ASSERT_TRUE(det.Invoke(in.data(), in.size(), out, 5));
  EXPECT_NEAR(out[3], 0.25f, 1e-5f);
}

TEST(BlazeFaceWiring, RunsInsideTheRealPipelineAndFindsTheDriver) {
  // Chốt tích hợp: khung tổng hợp -> letterbox -> adapter -> hộp -> mesh.
  // Nếu det_size, miền [-1,1], anchor hay hợp đồng 5 float lệch ở bất kỳ đâu,
  // faces sẽ đứng ở 0 và test này đỏ.
  auto raw = std::make_unique<FakeMultiEngine>();
  raw->PlaceFace(/*idx=*/300, 0.0f, 0.0f, /*w_px=*/40.0f, /*h_px=*/40.0f);
  dms::BlazeFaceDetector det(std::move(raw));
  // Mesh kịch bản, không phải mesh phẳng: mesh phẳng cho EAR vô nghĩa nên
  // measurement_valid luôn false, và faces sẽ đứng ở 0 vì lý do chẳng liên
  // quan gì tới detector.
  dms::FakeEngine mesh(dms::ScriptedMesh());
  dms::SyntheticFrameSource src(/*n_frames=*/10, /*fps=*/30);
  dms::MemoryCanSink sink;

  dms::Pipeline p(&src, &det, &mesh, &sink, {});
  ASSERT_TRUE(p.Start());
  for (int i = 0; i < 10; ++i) ASSERT_TRUE(p.Tick());
  EXPECT_GT(p.stats().mesh_runs, 0u) << "hộp của adapter không qua nổi CropToRgb";
  EXPECT_GT(p.stats().faces, 0u) << "adapter không đưa nổi một khuôn mặt nào qua pipeline";
  EXPECT_EQ(sink.sent().size(), 10u);
}
