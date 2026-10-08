#pragma once

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <vector>

#include "dms/interfaces.h"
#include "dms/session_close_signal.h"

namespace dms {

// Camera2 NDK source for the RPi CSI camera exposed by the AOSP camera HAL.
// The daemon consumes a bounded 1280x720 YUV stream; a 5MP sensor is not
// required to run inference at its full still-capture resolution.
class CameraFrameSource final : public IFrameSource {
 public:
  CameraFrameSource(int width = 1280, int height = 720, int fps = 15);
  ~CameraFrameSource() override;

  bool Open() override;
  bool NextFrame(Frame* out) override;
  void Close() override;

 private:
  static void OnCameraDisconnected(void* context, void* device);
  static void OnCameraError(void* context, void* device, int error);
  static void OnSessionClosed(void* context, void* session);
  static void OnImage(void* context, void* reader);
  void OnImageAvailable();
  bool CopyImageLocked(void* image);

  int requested_width_;
  int requested_height_;
  int fps_;
  bool open_ = false;
  bool stopping_ = false;
  uint64_t generation_ = 0;
  uint64_t delivered_generation_ = 0;

  std::mutex mutex_;
  std::condition_variable frame_cv_;
  std::condition_variable open_cv_;
  // Handshake chờ onClosed của session khi teardown — xem session_close_signal.h.
  SessionCloseSignal session_signal_;
  std::vector<uint8_t> pending_y_, pending_u_, pending_v_;
  std::vector<uint8_t> active_y_, active_u_, active_v_;
  int active_width_ = 0;
  int active_height_ = 0;
  int64_t active_timestamp_us_ = 0;
  bool pending_ready_ = false;
  bool device_opened_ = false;
  bool camera_callback_error_ = false;

  // Opaque so host tests do not need Android NDK headers.
  void* manager_ = nullptr;
  void* device_ = nullptr;
  void* session_ = nullptr;
  void* reader_ = nullptr;
  void* output_ = nullptr;
  void* outputs_ = nullptr;
  void* request_ = nullptr;
  void* target_ = nullptr;
};

}  // namespace dms
