#pragma once
#include <cmath>
#include <memory>
#include "dms/interfaces.h"

namespace dms {
// MediaPipe's 192x192 / 468-landmark model has TWO outputs. Its second
// output is a face-presence logit; plausible landmark coordinates alone do
// not prove that the ROI contains a face. Match FaceLandmarkCpu's sigmoid
// score > 0.5 gate, equivalently logit > 0.
class FaceMeshEstimator : public IInferenceEngine {
 public:
  explicit FaceMeshEstimator(std::unique_ptr<IInferenceEngine> raw)
      : raw_(std::move(raw)) {}
  bool Load(const std::string& path, int threads) override {
    return raw_ && raw_->Load(path, threads);
  }
  bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) override {
    if (!raw_ || !in || !out || in_len != 192*192*3 || out_len != 468*3) return false;
    float logit = 0;
    const OutputTensor outputs[] = {{out, out_len}, {&logit, 1}};
    if (!raw_->InvokeMulti(in, in_len, outputs, 2) || !std::isfinite(logit) || logit <= 0)
      return false;
    for (size_t i = 0; i < out_len; ++i) if (!std::isfinite(out[i])) return false;
    return true;
  }
 private:
  std::unique_ptr<IInferenceEngine> raw_;
};
}
