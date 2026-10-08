// FaceMeshEstimator: toạ độ landmark hợp lệ chưa chứng minh ROI có mặt người;
// phải đòi logit hiện diện > 0 từ tensor ra thứ hai.
#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include "dms/face_mesh.h"

namespace {

constexpr size_t kIn = 192 * 192 * 3;
constexpr size_t kOut = 468 * 3;

class TwoOutputEngine : public dms::IInferenceEngine {
 public:
  bool Load(const std::string&, int) override { return load_ok; }
  bool Invoke(const float*, size_t, float*, size_t) override { return false; }
  bool InvokeMulti(const float*, size_t, const dms::OutputTensor* outs,
                   size_t n) override {
    if (n != 2 || !invoke_ok) return false;
    for (size_t i = 0; i < outs[0].len; ++i) outs[0].data[i] = landmark;
    outs[1].data[0] = logit;
    return true;
  }
  bool load_ok = true;
  bool invoke_ok = true;
  float landmark = 0.5f;
  float logit = 3.0f;
};

struct Fixture {
  Fixture() {
    auto e = std::make_unique<TwoOutputEngine>();
    raw = e.get();
    est = std::make_unique<dms::FaceMeshEstimator>(std::move(e));
  }
  bool Run() { return est->Invoke(in.data(), in.size(), out.data(), out.size()); }
  TwoOutputEngine* raw = nullptr;
  std::unique_ptr<dms::FaceMeshEstimator> est;
  std::vector<float> in = std::vector<float>(kIn, 0.0f);
  std::vector<float> out = std::vector<float>(kOut, 0.0f);
};

}  // namespace

TEST(FaceMesh, AcceptsConfidentFace) {
  Fixture f;
  EXPECT_TRUE(f.Run());
  EXPECT_FLOAT_EQ(f.out[0], 0.5f);
}

TEST(FaceMesh, RejectsRoiWithNoFaceEvenIfLandmarksLookValid) {
  Fixture f;
  f.raw->logit = -2.0f;
  EXPECT_FALSE(f.Run());
}

TEST(FaceMesh, ZeroLogitIsNotAFace) {
  Fixture f;
  f.raw->logit = 0.0f;
  EXPECT_FALSE(f.Run()) << "sigmoid(0)=0,5 không vượt cổng > 0,5";
}

TEST(FaceMesh, RejectsNonFiniteLogit) {
  Fixture f;
  f.raw->logit = std::numeric_limits<float>::quiet_NaN();
  EXPECT_FALSE(f.Run());
}

TEST(FaceMesh, RejectsNonFiniteLandmark) {
  Fixture f;
  f.raw->landmark = std::numeric_limits<float>::infinity();
  EXPECT_FALSE(f.Run());
}

TEST(FaceMesh, RejectsWrongBufferSizes) {
  Fixture f;
  std::vector<float> short_in(kIn - 1), short_out(kOut - 1);
  EXPECT_FALSE(f.est->Invoke(short_in.data(), short_in.size(), f.out.data(), f.out.size()));
  EXPECT_FALSE(f.est->Invoke(f.in.data(), f.in.size(), short_out.data(), short_out.size()));
  EXPECT_FALSE(f.est->Invoke(nullptr, kIn, f.out.data(), f.out.size()));
}

TEST(FaceMesh, PropagatesLoadAndInvokeFailure) {
  Fixture f;
  f.raw->load_ok = false;
  EXPECT_FALSE(f.est->Load("x", 1));
  f.raw->invoke_ok = false;
  EXPECT_FALSE(f.Run());
}

TEST(FaceMesh, NullInnerEngineFailsClosed) {
  dms::FaceMeshEstimator est(nullptr);
  std::vector<float> in(kIn), out(kOut);
  EXPECT_FALSE(est.Load("x", 1));
  EXPECT_FALSE(est.Invoke(in.data(), in.size(), out.data(), out.size()));
}
