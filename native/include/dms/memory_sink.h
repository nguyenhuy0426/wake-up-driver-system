// native/include/dms/memory_sink.h
#pragma once
#include <cstring>
#include <vector>
#include "dms/interfaces.h"
namespace dms {
struct RecordedFrame { uint32_t id; uint8_t payload[8]; };
class MemoryCanSink : public ICanSink {
 public:
  bool Open() override { open_ = true; return true; }
  bool Send(uint32_t id, const uint8_t payload[8]) override {
    if (!open_) return false;
    RecordedFrame f{id, {}};
    std::memcpy(f.payload, payload, 8);
    sent_.push_back(f);
    return true;
  }
  void Close() override { open_ = false; }
  const std::vector<RecordedFrame>& sent() const { return sent_; }
  void Clear() { sent_.clear(); }
 private:
  bool open_ = false;
  std::vector<RecordedFrame> sent_;
};
}  // namespace dms
