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
  // ear <= 0 nghĩa là frame không đo được (mất mặt, landmark hỏng). Nó vẫn
  // được ghi lại — nhưng như một khoảng KHÔNG BIẾT, không phải mắt mở.
  void Update(float ear, float threshold, int64_t ts_us);
  float Value() const;                  // tỉ lệ thời gian nhắm trong cửa sổ
  float LongestClosureSec() const;      // SLA thứ hai, tách khỏi PERCLOS (H7)
  bool HasFullWindow() const;           // đủ 30s ĐO ĐƯỢC, không phải 30s trôi qua
  void Reset();
 private:
  struct S { int64_t ts_us; bool closed; bool measured; };
  // closed_us / total_us chỉ cộng những khoảng thực sự quan sát được.
  struct Sum { int64_t closed_us = 0; int64_t total_us = 0; };
  Sum Accumulate() const;
  int64_t window_us_;
  std::deque<S> samples_;
};
}  // namespace dms
