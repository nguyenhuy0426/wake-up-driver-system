// native/include/dms/fake_engine.h
#pragma once
#include <algorithm>
#include <vector>
#include "dms/interfaces.h"
namespace dms {
// Engine kịch bản hoá cho test tầng trên. Nhờ nó, features/FSM/CAN
// test được đầy đủ mà không cần .tflite thật và không cần phần cứng.
class FakeEngine : public IInferenceEngine {
 public:
  explicit FakeEngine(std::vector<float> scripted) : out_(std::move(scripted)) {}
  bool Load(const std::string&, int) override { loaded_ = true; return true; }
  bool Invoke(const float*, size_t, float* out, size_t out_len) override {
    if (!loaded_ || out_len != out_.size()) return false;
    std::copy(out_.begin(), out_.end(), out);
    ++invokes_;
    return true;
  }
  void SetOutput(std::vector<float> v) { out_ = std::move(v); }
  int invoke_count() const { return invokes_; }
 private:
  std::vector<float> out_;
  bool loaded_ = false;
  int invokes_ = 0;
};
}  // namespace dms
