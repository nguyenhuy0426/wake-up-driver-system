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
class IInferenceEngine {
 public:
  virtual ~IInferenceEngine() = default;
  virtual bool Load(const std::string& model_path, int num_threads) = 0;
  virtual bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) = 0;
};
}  // namespace dms
