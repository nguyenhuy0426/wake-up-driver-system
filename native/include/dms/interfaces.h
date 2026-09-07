// native/include/dms/interfaces.h
#pragma once
#include <string>
#include "dms/frame.h"
namespace dms {
class IFrameSource {
 public:
  virtual ~IFrameSource() = default;
  virtual bool Open() = 0;
  virtual bool NextFrame(Frame* out) = 0;   // drop-late: luôn trả frame MỚI NHẤT
  virtual void Close() = 0;
};
class ICanSink {
 public:
  virtual ~ICanSink() = default;
  virtual bool Open() = 0;
  virtual bool Send(uint32_t id, const uint8_t payload[8]) = 0;
  virtual void Close() = 0;
};
// DMS-06: một chỗ ghi cho MỘT tensor ra. BlazeFace phát hai tensor (hộp thô
// và điểm tin cậy) nên đường một-tensor bên dưới không diễn tả nổi nó.
struct OutputTensor {
  float* data = nullptr;
  size_t len = 0;
};

class IInferenceEngine {
 public:
  virtual ~IInferenceEngine() = default;
  virtual bool Load(const std::string& model_path, int num_threads) = 0;
  virtual bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) = 0;

  // Mặc định bắc cầu sang Invoke khi chỉ có một tensor ra, để mọi engine cũ
  // (và mọi fake trong test) không phải sửa gì. Engine nhiều tensor ghi đè.
  virtual bool InvokeMulti(const float* in, size_t in_len,
                           const OutputTensor* outs, size_t n_outs) {
    if (n_outs != 1 || outs == nullptr) return false;
    return Invoke(in, in_len, outs[0].data, outs[0].len);
  }
};
}  // namespace dms
