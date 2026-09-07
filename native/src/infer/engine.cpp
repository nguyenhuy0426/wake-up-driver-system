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
#if defined(DMS_WITH_XNNPACK)
#include <tensorflow/lite/delegates/xnnpack/xnnpack_delegate.h>
#endif
#include <tensorflow/lite/c/common.h>
#include <android/log.h>

namespace dms {

// Ngoài dòng có chủ đích — xem chú thích trong engine.h (DMS-05).
TfliteEngine::TfliteEngine() = default;
TfliteEngine::~TfliteEngine() { Release(); }

// Thứ tự bắt buộc (M8): interpreter phải chết TRƯỚC delegate, vì nó còn giữ
// con trỏ vào delegate. Đảo lại là use-after-free.
void TfliteEngine::Release() {
  interpreter_.reset();
#if defined(DMS_WITH_XNNPACK)
  if (delegate_) {
    TfLiteXNNPackDelegateDelete(delegate_);
    delegate_ = nullptr;
  }
#endif
  model_.reset();
  in_elems_ = 0;   // reload hỏng không được để lại kích thước cũ
  out_elems_ = 0;
}

bool TfliteEngine::Load(const std::string& path, int num_threads) {
  // Load lần hai phải dọn lần một, nếu không delegate cũ rò rỉ và interpreter
  // cũ bị thay thế trong khi vẫn trỏ vào nó.
  Release();
  model_ = tflite::FlatBufferModel::BuildFromFile(path.c_str());   // mmap, zero-copy
  if (!model_) return false;
  tflite::ops::builtin::BuiltinOpResolver resolver;
  if (tflite::InterpreterBuilder(*model_, resolver)(&interpreter_) != kTfLiteOk) {
    Release();
    return false;
  }
#if defined(DMS_WITH_XNNPACK)
  auto opts = TfLiteXNNPackDelegateOptionsDefault();
  opts.num_threads = num_threads;
  delegate_ = TfLiteXNNPackDelegateCreate(&opts);
  if (!delegate_ || interpreter_->ModifyGraphWithDelegate(delegate_) != kTfLiteOk) {
    Release();
    return false;
  }
#else
  // libtflite của AOSP KHÔNG có delegate XNNPack: tflite_with_xnnpack_optional.cc
  // được biên dịch mà không có TFLITE_BUILD_WITH_XNNPACK_DELEGATE, nên
  // TfLiteXNNPackDelegateCreate không tồn tại để link. Chạy bằng kernel
  // dựng sẵn (ruy cho INT8) là đường duy nhất build được trong cây này.
  //
  // Không có delegate thì num_threads PHẢI đặt thẳng lên interpreter: bỏ
  // qua dòng này là mọi thứ chạy một luồng mà không có lỗi nào — đúng kiểu
  // hỏng im lặng, và nó sẽ hiện ra dưới dạng "INT8 chẳng nhanh hơn FP32"
  // trong benchmark H2, làm chẩn đoán sai hoàn toàn.
  interpreter_->SetNumThreads(num_threads);
#endif
  if (interpreter_->AllocateTensors() != kTfLiteOk) {
    Release();
    return false;
  }
  // Hợp đồng của IInferenceEngine::Invoke là (const float*, ..., float*, ...),
  // nên model PHẢI có io float32 — trọng số INT8 thì không sao, chỉ tensor
  // vào/ra mới quan trọng. Model io INT8 (mặc định cũ của export_int8) vẫn
  // Load() trót lọt, rồi typed_input_tensor<float>() trả nullptr nên MỌI
  // Invoke() trả false: daemon chạy bình thường mà không có một suy luận nào,
  // và không có dòng log nào nói tại sao. Chặn ngay tại đây, kèm lý do.
  const TfLiteTensor* in_t = interpreter_->input_tensor(0);
  const TfLiteTensor* out_t = interpreter_->output_tensor(0);
  if (in_t == nullptr || out_t == nullptr) {
    Release();
    return false;
  }
  if (in_t->type != kTfLiteFloat32 || out_t->type != kTfLiteFloat32) {
    __android_log_print(ANDROID_LOG_ERROR, "dmsd",
                        "%s: io tensor phai la float32 (vao=%s, ra=%s). Xuat lai "
                        "bang export_int8(..., io_dtype=\"float32\") — trong so "
                        "van INT8, chi io la float.",
                        path.c_str(), TfLiteTypeGetName(in_t->type),
                        TfLiteTypeGetName(out_t->type));
    Release();
    return false;
  }
  // Kích thước tensor được chốt tại đây để Invoke() không phải tin lời gọi.
  // `bytes` là byte thật của tensor; chia cho sizeof(float) chỉ đúng vì hai
  // dòng trên đã bảo đảm tensor là float32.
  in_elems_ = in_t->bytes / sizeof(float);
  out_elems_ = out_t->bytes / sizeof(float);
  return true;
}

bool TfliteEngine::Invoke(const float* in, size_t in_len, float* out, size_t out_len) {
  // Load() có thể chưa chạy hoặc đã thất bại; không có interpreter thì mọi
  // thứ dưới đây là null deref.
  if (!interpreter_) return false;
  // Model bị thay bằng bản có shape khác là chuyện có thật (retrain, OTA).
  // Không kiểm thì memcpy ghi tràn ra ngoài tensor.
  if (in == nullptr || out == nullptr) return false;
  if (in_len != in_elems_ || out_len != out_elems_) return false;
  float* dst = interpreter_->typed_input_tensor<float>(0);
  if (!dst) return false;
  std::memcpy(dst, in, in_len * sizeof(float));      // dst trước, src sau (M8)
  if (interpreter_->Invoke() != kTfLiteOk) return false;
  const float* src = interpreter_->typed_output_tensor<float>(0);
  if (!src) return false;
  std::memcpy(out, src, out_len * sizeof(float));
  return true;
}

// Xem chú thích trong engine.h (DMS-06). Không dùng out_elems_ ở đây: đó là
// kích thước của RIÊNG tensor 0, còn ở đây mỗi tensor có kích thước riêng và
// phải được đối chiếu với chính nó.
bool TfliteEngine::InvokeMulti(const float* in, size_t in_len,
                               const OutputTensor* outs, size_t n_outs) {
  if (!interpreter_) return false;
  if (in == nullptr || outs == nullptr || n_outs == 0) return false;
  if (in_len != in_elems_) return false;
  // Nhiều/ít tensor hơn model thật nghĩa là adapter và model không cùng phiên
  // bản — chạy tiếp là đọc rác có cấu trúc, thứ trông hệt dữ liệu thật.
  if (n_outs != interpreter_->outputs().size()) return false;

  float* dst = interpreter_->typed_input_tensor<float>(0);
  if (!dst) return false;
  std::memcpy(dst, in, in_len * sizeof(float));

  // Kiểm TOÀN BỘ tensor ra TRƯỚC khi Invoke: hỏng sau khi đã chạy thì ta đã
  // đốt một khung hình vô ích, và tệ hơn là có thể đã ghi được một nửa.
  for (size_t i = 0; i < n_outs; ++i) {
    const TfLiteTensor* t = interpreter_->output_tensor(static_cast<int>(i));
    if (t == nullptr || t->type != kTfLiteFloat32) return false;
    if (outs[i].data == nullptr ||
        outs[i].len != t->bytes / sizeof(float)) return false;
  }
  if (interpreter_->Invoke() != kTfLiteOk) return false;

  for (size_t i = 0; i < n_outs; ++i) {
    const float* src =
        interpreter_->typed_output_tensor<float>(static_cast<int>(i));
    if (!src) return false;
    std::memcpy(outs[i].data, src, outs[i].len * sizeof(float));
  }
  return true;
}
}  // namespace dms
#endif  // DMS_WITH_TFLITE
