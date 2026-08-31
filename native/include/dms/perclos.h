// native/include/dms/perclos.h
#pragma once
#include <cstdint>
#include <deque>
namespace dms {
// PERCLOS cân theo THỜI GIAN. Đếm frame là sai vì pipeline drop-late làm
// khoảng cách frame không đều, và lệch nhiều nhất đúng lúc hệ thống quá tải (H6).
class Perclos {
 public:
  explicit Perclos(int64_t window_us) : window_us_(window_us) {}
  void Update(float ear, float threshold, int64_t ts_us);
  float Value() const;                  // tỉ lệ thời gian nhắm trong cửa sổ
  float LongestClosureSec() const;      // SLA thứ hai, tách khỏi PERCLOS (H7)
  bool HasFullWindow() const { return span_us_ >= window_us_; }
  void Reset();
 private:
  struct S { int64_t ts_us; bool closed; };
  int64_t window_us_;
  int64_t span_us_ = 0;
  std::deque<S> samples_;
};
}  // namespace dms
