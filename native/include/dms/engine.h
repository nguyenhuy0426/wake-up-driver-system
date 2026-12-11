// native/include/dms/engine.h
#pragma once
#include <cstddef>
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
//
// Delegate chỉ được dựng khi DMS_WITH_XNNPACK=1. libtflite trong cây AOSP
// không chứa delegate XNNPack (xem engine.cpp), nên trên thiết bị ta chạy
// bằng kernel dựng sẵn; delegate_ khi đó luôn là nullptr.
class TfliteEngine : public IInferenceEngine {
 public:
  // DMS-05: constructor và destructor PHẢI nằm ngoài dòng, trong engine.cpp
  // — nơi tflite::FlatBufferModel và tflite::Interpreter là kiểu đầy đủ.
  // Đặt `= default` ở đây buộc mọi TU gọi make_unique<TfliteEngine>() phải
  // sinh đường dọn dẹp cho unique_ptr trỏ tới kiểu mới chỉ khai báo trước,
  // và tất cả đều vỡ ngay khi DMS_WITH_TFLITE=1 (tức là trong AOSP).
  // Chốt biên dịch: tests/compile/engine_ctor_compile.cpp.
  TfliteEngine();
  ~TfliteEngine() override;
  TfliteEngine(const TfliteEngine&) = delete;
  TfliteEngine& operator=(const TfliteEngine&) = delete;
  bool Load(const std::string& model_path, int num_threads) override;
  bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) override;
  // DMS-06: BlazeFace có HAI tensor ra (hộp thô + logit). Đường một-tensor
  // ở trên chỉ đọc output_tensor(0) nên nó lặng lẽ bỏ mất điểm tin cậy.
  bool InvokeMulti(const float* in, size_t in_len, const OutputTensor* outs,
                   size_t n_outs) override;
  // Float element counts of input tensor 0 and output tensor 0, known after
  // a successful Load() (0 before). Lets tools size buffers from the model
  // instead of guessing (native/tools/bench_engine.cpp).
  size_t input_elems() const { return in_elems_; }
  size_t output_elems() const { return out_elems_; }
 private:
  // Huỷ interpreter rồi mới tới delegate, và đưa object về trạng thái chưa load.
  void Release();
  std::unique_ptr<tflite::FlatBufferModel> model_;
  std::unique_ptr<tflite::Interpreter> interpreter_;
  TfLiteDelegate* delegate_ = nullptr;
  // Số phần tử float của tensor vào/ra, đọc từ model lúc Load.
  size_t in_elems_ = 0;
  size_t out_elems_ = 0;
};
}  // namespace dms
