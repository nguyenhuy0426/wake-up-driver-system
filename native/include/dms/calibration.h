// dms/calibration.h
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
namespace dms {

// Học mức EAR mắt-mở của TỪNG tài xế. PERCLOS P80 chỉ có nghĩa khi so với
// baseline riêng của người đó — ngưỡng cứng 0.2 phân loại sai người mắt hẹp (H5).
//
// Hai bất biến an toàn (DMS-01, DMS-02):
//  1. Chỉ học từ bằng chứng MẮT MỞ ĐÁNG TIN. Mắt nhắm kéo dài không bao giờ
//     được trở thành baseline mới, nếu không ngưỡng tụt theo và hệ thống tự
//     tuyên bố tài xế đang ngủ là "bình thường".
//  2. Hiệu chuẩn CÓ HẠN SỬ DỤNG. Khi phép đo ngừng tới (mesh hỏng, camera mù),
//     mẫu cũ không tự hết hạn nên IsReady() sẽ nói dối mãi mãi.
// Và khoá học trong lúc báo động (bất biến 1) cũng CÓ HẠN: baseline sai sinh
// báo động, báo động lại che chở baseline sai. Quá max_freeze_us thì bỏ hiệu
// chuẩn — FSM chuyển FAULT rồi học lại, không bao giờ im lặng về OK.
class Calibrator {
 public:
  // Dưới mức này thì không phải mắt mở của ai cả — người mắt hẹp nhất trong
  // bộ hồi quy vẫn ở ~0.19. Đây là chốt chặn bootstrap: nhắm mắt ngay từ khung
  // đầu tiên phải làm hệ thống KHÔNG hiệu chuẩn được, chứ không phải chốt
  // baseline vào mức mắt nhắm.
  static constexpr float kMinPlausibleOpenEar = 0.10f;
  // An eye counts as CLOSED below kClosedEarRatio x open baseline. PERCLOS-P80
  // means the lid covers >= 80% of the eye; 0.8 x baseline (the old value)
  // flagged an eye that is only ~20% closed, so a glance down at the
  // dashboard read as a closure. Measured on real RPi4 frames (tools/eval):
  // closed eyes sit at <= 0.57 x baseline, open eyes looking down at
  // >= 0.72 x baseline; 0.65 is the middle of that error-free band.
  static constexpr float kClosedEarRatio = 0.65f;
  static constexpr int64_t kDefaultStaleUs = 2'000'000;
  static constexpr int64_t kDefaultMaxFreezeUs = 60'000'000;

  Calibrator(int64_t window_us, size_t min_samples,
             int64_t stale_us = kDefaultStaleUs,
             int64_t max_freeze_us = kDefaultMaxFreezeUs)
      : window_us_(window_us), min_samples_(min_samples), stale_us_(stale_us),
        max_freeze_us_(max_freeze_us) {}

  // Gọi MỖI KHUNG, kể cả khi không đo được. `ear <= 0` hoặc không hữu hạn
  // nghĩa là khung này không có phép đo — đó là thông tin, không phải im lặng.
  // `learning_allowed` tắt việc học khi hệ thống đang báo động hoặc chất lượng
  // ảnh không đủ tin.
  void Feed(float ear, bool learning_allowed, int64_t ts_us);

  bool IsReady() const { return ready_; }
  float OpenBaseline() const;      // phân vị 85 của EAR mắt mở đã chốt
  float P80Threshold() const { return OpenBaseline() * kClosedEarRatio; }
  void Reset();

 private:
  float Percentile85() const;

  int64_t window_us_;
  size_t min_samples_;
  int64_t stale_us_;
  int64_t max_freeze_us_;
  std::deque<std::pair<int64_t, float>> samples_;
  // Baseline đã chốt: sống sót qua việc mẫu hết hạn, nên một cơn nhắm mắt dài
  // không kéo ngưỡng xuống mà cũng không làm mất luôn hiệu chuẩn.
  float latched_ = 0.0f;
  bool ready_ = false;
  int64_t last_obs_us_ = -1;       // lần cuối CÓ phép đo dùng được
  int64_t frozen_since_us_ = -1;   // đầu chuỗi khung liên tục bị cấm học
};
}  // namespace dms
