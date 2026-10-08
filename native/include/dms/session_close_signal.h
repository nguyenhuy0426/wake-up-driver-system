#pragma once

// Signal cho handshake bất đồng bộ của ACameraCaptureSession_close().
//
// NDK đóng session BẤT ĐỒNG BỘ: onClosed() bắn trên thread callback của
// camera service sau khi work in-flight đã xả hết. Free
// ACaptureSessionOutput/Container và AImageReader_delete TRƯỚC onClosed là
// đường gây use-after-free phía provider — 100 tombstone Scudo
// "invalid chunk state" trong ResultBatcher::freeReleaseFences.
//
// Lớp này không đụng symbol NDK nào nên host-testable (test_camera_source.cpp).

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace dms {

class SessionCloseSignal final {
 public:
  void Set() {
    std::lock_guard<std::mutex> lock(mutex_);
    closed_ = true;
    cv_.notify_all();
  }

  void Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    closed_ = false;
  }

  // Trả về false khi hết deadline: teardown bị hư nhưng vẫn tiếp tục (log
  // cảnh báo) thay vì treo daemon vĩnh viễn trên một camera service kẹt cứng.
  template <typename Rep, typename Period>
  bool WaitForClose(const std::chrono::duration<Rep, Period>& timeout) {
    std::unique_lock<std::mutex> lock(mutex_);
    return cv_.wait_for(lock, timeout, [this] { return closed_; });
  }

 private:
  std::mutex mutex_;
  std::condition_variable cv_;
  bool closed_ = false;
};

}  // namespace dms
