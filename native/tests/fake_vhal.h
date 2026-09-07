// native/tests/fake_vhal.h
// Bản giả IVhalSink dùng chung cho các test VHAL. Để trong tests/ nên
// GLOB "test_*.cpp" không nhặt nó thành một translation unit riêng.
#pragma once
#include <cstdint>
#include <vector>

#include "dms/vhal_publisher.h"

namespace dms_test {

struct Write {
  int32_t prop;
  int32_t area;
  int32_t value;
};

struct VecWrite {
  int32_t prop;
  int32_t area;
  std::vector<int32_t> values;
};

class FakeVhal : public dms::IVhalSink {
 public:
  bool SetInt32(int32_t prop, int32_t area, int32_t value) override {
    if (fail) return false;
    writes.push_back({prop, area, value});
    return true;
  }
  bool SetInt32Vec(int32_t prop, int32_t area, const int32_t* v,
                   size_t n) override {
    if (fail) return false;
    vec_writes.push_back({prop, area, std::vector<int32_t>(v, v + n)});
    return true;
  }
  std::vector<Write> writes;
  std::vector<VecWrite> vec_writes;
  bool fail = false;
};

}  // namespace dms_test
