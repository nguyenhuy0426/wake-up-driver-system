// native/src/infer/engine.cpp
// Guard khớp option CMake DMS_WITH_TFLITE: khi OFF, CMake đã loại file này
// khỏi dms_core (list(REMOVE_ITEM ...)) — guard giữ an toàn nếu file bị
// đưa trở lại build ngoài ý muốn. Host không có libtensorflowlite và
// <android/log.h> nên file này KHÔNG biên dịch được ngoài AOSP/prebuilt.
#if defined(DMS_WITH_TFLITE)
#include "dms/engine.h"
#include <cstring>
#include <tensorflow/lite/interpreter_builder.h>
#include <tensorflow/lite/kernels/register.h>
#include <tensorflow/lite/model_builder.h>
#include <tensorflow/lite/delegates/xnnpack/xnnpack_delegate.h>
#include <android/log.h>

namespace dms {

TfliteEngine::~TfliteEngine() {
  interpreter_.reset();                       // interpreter phải chết TRƯỚC delegate
  if (delegate_) TfLiteXNNPackDelegateDelete(delegate_);
}

bool TfliteEngine::Load(const std::string& path, int num_threads) {
  model_ = tflite::FlatBufferModel::BuildFromFile(path.c_str());   // mmap, zero-copy
  if (!model_) return false;
  tflite::ops::builtin::BuiltinOpResolver resolver;
  if (tflite::InterpreterBuilder(*model_, resolver)(&interpreter_) != kTfLiteOk)
    return false;
  auto opts = TfLiteXNNPackDelegateOptionsDefault();
  opts.num_threads = num_threads;
  delegate_ = TfLiteXNNPackDelegateCreate(&opts);
  if (!delegate_ || interpreter_->ModifyGraphWithDelegate(delegate_) != kTfLiteOk)
    return false;
  return interpreter_->AllocateTensors() == kTfLiteOk;
}

bool TfliteEngine::Invoke(const float* in, size_t in_len, float* out, size_t out_len) {
  float* dst = interpreter_->typed_input_tensor<float>(0);
  if (!dst) return false;
  std::memcpy(dst, in, in_len * sizeof(float));      // dst trước, src sau (M8)
  if (interpreter_->Invoke() != kTfLiteOk) return false;
  const float* src = interpreter_->typed_output_tensor<float>(0);
  if (!src) return false;
  std::memcpy(out, src, out_len * sizeof(float));
  return true;
}
}  // namespace dms
#endif  // DMS_WITH_TFLITE
