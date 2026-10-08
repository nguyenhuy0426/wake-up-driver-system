// native/tests/test_preprocess.cpp
#include <gtest/gtest.h>
#include <cstdint>
#include <vector>
#include "dms/frame.h"
#include "dms/geometry.h"
#include "dms/preprocess.h"

namespace {

constexpr uint8_t kDark = 16;    // Y đen theo dải giới hạn BT.601
constexpr uint8_t kBright = 235; // Y trắng theo dải giới hạn BT.601

// Khung YUV420 planar do test sở hữu. `paint` quyết định giá trị Y theo pixel.
struct TestFrame {
  std::vector<uint8_t> y, u, v;
  dms::Frame f;
};

template <typename Paint>
TestFrame MakeFrame(int w, int h, Paint paint) {
  TestFrame t;
  t.y.resize(static_cast<size_t>(w) * h);
  t.u.assign(static_cast<size_t>(w / 2) * (h / 2), 128);  // U=V=128 => xám
  t.v.assign(static_cast<size_t>(w / 2) * (h / 2), 128);
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i) t.y[static_cast<size_t>(j) * w + i] = paint(i, j);
  t.f.width = w;
  t.f.height = h;
  t.f.y = t.y.data();
  t.f.u = t.u.data();
  t.f.v = t.v.data();
  t.f.y_stride = w;
  t.f.uv_stride = w / 2;
  return t;
}

// Ô vuông sáng chiếm đúng vùng chuẩn hoá [0.25,0.5) x [0.25,0.5).
TestFrame SquareFrame(int w, int h) {
  return MakeFrame(w, h, [w, h](int i, int j) {
    const bool in = i >= w / 4 && i < w / 2 && j >= h / 4 && j < h / 2;
    return in ? kBright : kDark;
  });
}

float Luma(const float* rgb, int dst, int x, int y) {
  const float* p = rgb + (static_cast<size_t>(y) * dst + x) * 3;
  return (p[0] + p[1] + p[2]) / 3.0f;
}

}  // namespace

TEST(LetterboxToRgb, PadsTopAndBottomForWideFrame) {
  auto t = SquareFrame(640, 480);
  const int dst = 192;
  std::vector<float> out(static_cast<size_t>(dst) * dst * 3);
  dms::LetterboxToRgb(t.f, dst, out.data());

  const auto p = dms::ComputeLetterbox(640, 480, dst);
  ASSERT_GT(p.pad_y, 0);
  // Hàng đầu tiên nằm trong dải đệm: phải là màu đệm, không phải nội dung.
  for (int x = 0; x < dst; ++x) EXPECT_NEAR(Luma(out.data(), dst, x, 0), 0.0f, 1e-5);
  // Hàng giữa nằm trong nội dung: phải có pixel sáng của ô vuông.
  float max_mid = 0.0f;
  for (int x = 0; x < dst; ++x)
    max_mid = std::max(max_mid, Luma(out.data(), dst, x, dst / 2 - 20));
  EXPECT_GT(max_mid, 0.5f);
}

TEST(LetterboxToRgb, KeepsSquareContentSquare) {
  // Ô vuông 160x120 px trên ảnh gốc là hình chữ nhật 4:3. Letterbox giữ tỉ lệ
  // nên nó phải ra 4:3 trong ảnh 192x192, KHÔNG bị kéo thành vuông.
  auto t = SquareFrame(640, 480);
  const int dst = 192;
  std::vector<float> out(static_cast<size_t>(dst) * dst * 3);
  dms::LetterboxToRgb(t.f, dst, out.data());

  int w_px = 0, h_px = 0;
  for (int x = 0; x < dst; ++x)
    if (Luma(out.data(), dst, x, dst / 2 - 20) > 0.5f) ++w_px;
  for (int y = 0; y < dst; ++y)
    if (Luma(out.data(), dst, dst / 4 + 8, y) > 0.5f) ++h_px;
  ASSERT_GT(w_px, 0);
  ASSERT_GT(h_px, 0);
  EXPECT_NEAR(static_cast<float>(w_px) / h_px, 4.0f / 3.0f, 0.15f);
}

TEST(LetterboxToRgb, ProducesValuesInsideUnitRange) {
  auto t = SquareFrame(640, 480);
  const int dst = 64;
  std::vector<float> out(static_cast<size_t>(dst) * dst * 3, -99.0f);
  dms::LetterboxToRgb(t.f, dst, out.data());
  for (float v : out) {
    EXPECT_GE(v, 0.0f);
    EXPECT_LE(v, 1.0f);
  }
}

TEST(CropToRgb, ExtractsExactlyTheRequestedRegion) {
  auto t = SquareFrame(640, 480);
  const int dst = 64;
  std::vector<float> out(static_cast<size_t>(dst) * dst * 3);
  dms::CropToRgb(t.f, dms::Rect{0.25f, 0.25f, 0.25f, 0.25f}, dst, out.data());
  for (int y = 0; y < dst; ++y)
    for (int x = 0; x < dst; ++x)
      ASSERT_GT(Luma(out.data(), dst, x, y), 0.8f) << "x=" << x << " y=" << y;
}

TEST(CropToRgb, ClampsRectRunningPastTheFrameEdge) {
  // ExpandRect kẹp trong 0..1, nhưng một detector lỗi vẫn có thể trả rect
  // tràn biên. Đọc ngoài mảng Y là lỗi bộ nhớ, không phải kết quả xấu.
  auto t = SquareFrame(640, 480);
  const int dst = 32;
  std::vector<float> out(static_cast<size_t>(dst) * dst * 3, -99.0f);
  dms::CropToRgb(t.f, dms::Rect{0.9f, 0.9f, 0.5f, 0.5f}, dst, out.data());
  for (float v : out) {
    EXPECT_GE(v, 0.0f);
    EXPECT_LE(v, 1.0f);
  }
}

TEST(CropToRgb, RejectsDegenerateRectWithoutWriting) {
  auto t = SquareFrame(640, 480);
  const int dst = 8;
  std::vector<float> out(static_cast<size_t>(dst) * dst * 3, 0.5f);
  EXPECT_FALSE(dms::CropToRgb(t.f, dms::Rect{0.5f, 0.5f, 0.0f, 0.0f}, dst, out.data()));
}

TEST(CropToRgb, FullResCropKeepsDetailThatLetterboxFirstDestroys) {
  // Hồi quy H9. Sọc dọc 1 px xen kẽ bên trong vùng mặt. Crop từ frame GỐC
  // lấy 192 px nguồn cho 192 px đích (1:1) nên giữ nguyên sọc. Letterbox
  // trước rồi mới crop chỉ còn ~57 px nguồn, sọc bị nghiền mất.
  auto t = MakeFrame(640, 480, [](int i, int j) {
    const bool in_face = i >= 224 && i < 416 && j >= 144 && j < 336;
    return (in_face && (i % 2 == 0)) ? kBright : kDark;
  });
  const dms::Rect face{224.0f / 640, 144.0f / 480, 192.0f / 640, 192.0f / 480};
  const int dst = 192;

  std::vector<float> direct(static_cast<size_t>(dst) * dst * 3);
  ASSERT_TRUE(dms::CropToRgb(t.f, face, dst, direct.data()));

  // Đường đi sai: letterbox toàn khung về 192 rồi crop trên ảnh đã thu nhỏ.
  std::vector<float> boxed(static_cast<size_t>(dst) * dst * 3);
  dms::LetterboxToRgb(t.f, dst, boxed.data());

  auto Transitions = [dst](const float* img, int row) {
    int n = 0;
    for (int x = 1; x < dst; ++x)
      if ((Luma(img, dst, x, row) > 0.5f) != (Luma(img, dst, x - 1, row) > 0.5f)) ++n;
    return n;
  };
  const int detail_direct = Transitions(direct.data(), dst / 2);
  const int detail_boxed = Transitions(boxed.data(), dst / 2);
  EXPECT_GT(detail_direct, 3 * detail_boxed)
      << "crop sau letterbox làm mất chi tiết mắt (direct=" << detail_direct
      << " boxed=" << detail_boxed << ")";
}

// ---------------------------------------------------------------------------
// DMS-06: hợp đồng plane/stride. AImage_getPlanePixelStride của Camera2 NDK
// trả 2 cho phần lớn thiết bị: U và V nằm XEN KẼ trong một buffer (NV12/NV21),
// không phải hai mặt phẳng rời. Bỏ qua pixel stride nghĩa là đọc nửa mẫu V
// như thể là U — sắc độ sai hoàn toàn, ảnh vẫn "có hình" nên không ai thấy.
// ---------------------------------------------------------------------------
namespace {

// Khung sắc độ hằng số, dựng theo hai bố cục để đối chiếu bit-for-bit.
struct ChromaFrame {
  std::vector<uint8_t> y, plane_a, plane_b;
  dms::Frame f;
};

// Planar (I420): U và V là hai buffer riêng, pixel stride 1.
ChromaFrame PlanarChroma(int w, int h, uint8_t u, uint8_t v) {
  ChromaFrame t;
  t.y.assign(static_cast<size_t>(w) * h, 128);
  t.plane_a.assign(static_cast<size_t>(w / 2) * (h / 2), u);
  t.plane_b.assign(static_cast<size_t>(w / 2) * (h / 2), v);
  t.f.width = w; t.f.height = h;
  t.f.y = t.y.data(); t.f.u = t.plane_a.data(); t.f.v = t.plane_b.data();
  t.f.y_stride = w; t.f.uv_stride = w / 2; t.f.uv_pixel_stride = 1;
  return t;
}

// Semi-planar (NV12): một buffer UVUVUV..., pixel stride 2, v = u + 1.
ChromaFrame SemiPlanarChroma(int w, int h, uint8_t u, uint8_t v) {
  ChromaFrame t;
  t.y.assign(static_cast<size_t>(w) * h, 128);
  t.plane_a.resize(static_cast<size_t>(w) * (h / 2));   // w = (w/2) * 2
  for (size_t k = 0; k + 1 < t.plane_a.size(); k += 2) {
    t.plane_a[k] = u;
    t.plane_a[k + 1] = v;
  }
  t.f.width = w; t.f.height = h;
  t.f.y = t.y.data();
  t.f.u = t.plane_a.data();
  t.f.v = t.plane_a.data() + 1;
  t.f.y_stride = w; t.f.uv_stride = w;   // hàng UV dài w byte cho w/2 mẫu
  t.f.uv_pixel_stride = 2;
  return t;
}

}  // namespace

TEST(LetterboxToRgb, SemiPlanarChromaDecodesLikePlanar) {
  constexpr int kW = 64, kH = 64, kDst = 32;
  // Sắc độ lệch rõ khỏi 128 để U và V không thể hoán đổi mà không bị phát hiện.
  constexpr uint8_t kU = 200, kV = 60;
  auto planar = PlanarChroma(kW, kH, kU, kV);
  auto semi = SemiPlanarChroma(kW, kH, kU, kV);

  std::vector<float> a(static_cast<size_t>(kDst) * kDst * 3);
  std::vector<float> b(a.size());
  dms::LetterboxToRgb(planar.f, kDst, a.data());
  dms::LetterboxToRgb(semi.f, kDst, b.data());

  ASSERT_EQ(a.size(), b.size());
  for (size_t i = 0; i < a.size(); ++i)
    ASSERT_FLOAT_EQ(a[i], b[i]) << "lệch tại phần tử " << i;
  // Và phép giải mã phải thực sự đổi màu, nếu không phép so trên là vô nghĩa.
  EXPECT_GT(a[2], a[0]) << "U=200 phải cho ảnh ngả xanh dương";
}

TEST(CropToRgb, SemiPlanarChromaDecodesLikePlanar) {
  constexpr int kW = 64, kH = 64, kDst = 16;
  constexpr uint8_t kU = 60, kV = 200;
  auto planar = PlanarChroma(kW, kH, kU, kV);
  auto semi = SemiPlanarChroma(kW, kH, kU, kV);
  const dms::Rect roi{0.25f, 0.25f, 0.5f, 0.5f};

  std::vector<float> a(static_cast<size_t>(kDst) * kDst * 3);
  std::vector<float> b(a.size());
  ASSERT_TRUE(dms::CropToRgb(planar.f, roi, kDst, a.data()));
  ASSERT_TRUE(dms::CropToRgb(semi.f, roi, kDst, b.data()));

  for (size_t i = 0; i < a.size(); ++i)
    ASSERT_FLOAT_EQ(a[i], b[i]) << "lệch tại phần tử " << i;
  EXPECT_GT(a[0], a[2]) << "V=200 phải cho ảnh ngả đỏ";
}

// ---------------------------------------------------------------------------
// Ảnh thiếu sáng: mỗi pixel đơn lẻ gần như là nhiễu. Lấy mẫu láng giềng gần
// nhất nhặt ĐÚNG một pixel nhiễu cho mỗi pixel đầu vào model, nên BlazeFace
// chỉ thấy mặt 3% số khung tối đo trên RPi4; trung bình vùng thấy 100%.
// Bàn cờ 16/235 xen kẽ từng pixel là trường hợp cực đoan của nhiễu đó.
// ---------------------------------------------------------------------------

namespace {

TestFrame NoiseFrame(int w, int h) {
  return MakeFrame(w, h, [](int i, int j) { return ((i + j) % 2) ? kBright : kDark; });
}

}  // namespace

TEST(CropToRgb, AveragesSensorNoiseInsteadOfPickingOnePixel) {
  auto t = NoiseFrame(640, 480);
  constexpr int kDst = 64;
  std::vector<float> out(static_cast<size_t>(kDst) * kDst * 3);
  ASSERT_TRUE(dms::CropToRgb(t.f, {0.0f, 0.0f, 1.0f, 1.0f}, kDst, out.data()));
  for (int y = 0; y < kDst; ++y)
    for (int x = 0; x < kDst; ++x)
      ASSERT_NEAR(Luma(out.data(), kDst, x, y), 0.5f, 0.06f) << "tại " << x << "," << y;
}

TEST(LetterboxToRgb, AveragesSensorNoiseInsteadOfPickingOnePixel) {
  auto t = NoiseFrame(640, 480);
  constexpr int kDst = 64;
  std::vector<float> out(static_cast<size_t>(kDst) * kDst * 3);
  dms::LetterboxToRgb(t.f, kDst, out.data());
  const auto p = dms::ComputeLetterbox(640, 480, kDst);
  for (int y = p.pad_y + 1; y < kDst - p.pad_y - 1; ++y)
    for (int x = 1; x < kDst - 1; ++x)
      ASSERT_NEAR(Luma(out.data(), kDst, x, y), 0.5f, 0.06f) << "tại " << x << "," << y;
}
