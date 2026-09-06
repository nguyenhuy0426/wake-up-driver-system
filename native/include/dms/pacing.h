// native/include/dms/pacing.h
#pragma once
#include <cstdint>

namespace dms {

// Pacing "drop-late": khi một tick chạy quá chu kỳ, KHÔNG ngủ bù và KHÔNG cố
// đuổi kịp các khe đã lỡ. Vòng lặp ngủ-bù cổ điển nợ dần khung hình mỗi lần
// suy luận chậm, rồi chạy hết công suất mãi mãi để trả nợ — đúng lúc máy
// đang quá tải. Ở đây khe lỡ bị bỏ hẳn và hạn kế tiếp neo lại từ hiện tại.
class DropLatePacer {
 public:
  explicit DropLatePacer(int target_fps)
      : period_us_(target_fps > 0 ? 1'000'000 / target_fps : 0) {}

  void BeginTick(int64_t now_us) { tick_start_us_ = now_us; }

  // Số micro giây cần ngủ trước tick kế tiếp; 0 nếu đã trễ hạn.
  int64_t NextSleepUs(int64_t now_us) {
    if (period_us_ <= 0) return 0;
    const int64_t elapsed = now_us - tick_start_us_;
    if (elapsed < 0) return 0;
    dropped_ += static_cast<uint64_t>(elapsed / period_us_);
    const int64_t deadline = tick_start_us_ + period_us_;
    return now_us < deadline ? deadline - now_us : 0;
  }

  uint64_t dropped() const { return dropped_; }
  int64_t period_us() const { return period_us_; }

 private:
  int64_t period_us_;
  int64_t tick_start_us_ = 0;
  uint64_t dropped_ = 0;
};

}  // namespace dms
