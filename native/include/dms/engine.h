// native/include/dms/engine.h
#pragma once
#include <memory>
#include <string>
#include "dms/interfaces.h"

namespace tflite {
class FlatBufferModel;
class Interpreter;
}  // namespace tflite
struct TfLiteDelegate;

namespace dms {
// Wrapper TFLite với vòng đời XNNPACK delegate đúng (M8): interpreter
// phải bị huỷ TRƯỚC delegate, delegate huỷ bằng TfLiteXNNPackDelegateDelete.
// Chỉ biên dịch khi DMS_WITH_TFLITE=1 (AOSP / prebuilt TFLite).
class TfliteEngine : public IInferenceEngine {
 public:
  TfliteEngine() = default;
  ~TfliteEngine() override;
  TfliteEngine(const TfliteEngine&) = delete;
  TfliteEngine& operator=(const TfliteEngine&) = delete;
  bool Load(const std::string& model_path, int num_threads) override;
  bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) override;
 private:
  std::unique_ptr<tflite::FlatBufferModel> model_;
  std::unique_ptr<tflite::Interpreter> interpreter_;
  TfLiteDelegate* delegate_ = nullptr;
};
}  // namespace dms
