// native/src/capture/camera_source_teardown.cpp
//
// TU riêng cho CameraFrameSource::Close() — lifecycle teardown của Camera2
// NDK. Tách khỏi camera_source.cpp vì quy ước dự án giới hạn 400 dòng/file
// và teardown đúng trình tự là phần dài nhất của lớp này.
//
// Thứ tự teardown bắt buộc (hợp đồng Camera2 NDK):
//   1. setImageListener(nullptr)  — chặn callback cầm reader cũ
//   2. stopRepeating              — dừng request lặp
//   3. close(session)             — BẤT ĐỒNG BỘ, chờ onClosed()
//   4. free output/container      — CHỈ SAU onClosed
//   5. close device
//   6. AImageReader_delete        — CUỐI CÙNG
// Free trước onClosed là đường use-after-free phía provider: 100 tombstone
// Scudo "invalid chunk state" trong ResultBatcher::freeReleaseFences.

#include <chrono>

#include "dms/camera_source.h"

#if defined(__ANDROID__)
#include <camera/NdkCameraCaptureSession.h>
#include <camera/NdkCameraDevice.h>
#include <camera/NdkCameraManager.h>
#include <camera/NdkCaptureRequest.h>
#include <media/NdkImageReader.h>
#include <android/log.h>
#define DMS_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "dms-camera", __VA_ARGS__)
#else
#define DMS_LOGE(...) ((void)0)
#endif

namespace dms {

// Chỉ có ý nghĩa trên Android: host không bao giờ tạo session thật.
#if defined(__ANDROID__)
void CameraFrameSource::OnSessionClosed(void* context, void* /*session*/) {
  auto* source = static_cast<CameraFrameSource*>(context);
  if (source == nullptr) return;
  source->session_signal_.Set();
}
#endif

void CameraFrameSource::Close() {
#if defined(__ANDROID__)
  // Mark the source stopped and detach ownership while holding the C++ lock.
  // Camera2 callbacks can arrive on a framework thread; never call an NDK
  // close function while holding this lock or a callback can deadlock us.
  ACameraCaptureSession* session = nullptr;
  ACameraOutputTarget* target = nullptr;
  ACameraDevice* device = nullptr;
  AImageReader* reader = nullptr;
  ACameraManager* manager = nullptr;
  ACaptureRequest* request = nullptr;
  ACaptureSessionOutput* output = nullptr;
  ACaptureSessionOutputContainer* outputs = nullptr;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
    frame_cv_.notify_all();
    session = reinterpret_cast<ACameraCaptureSession*>(session_);
    target = reinterpret_cast<ACameraOutputTarget*>(target_);
    device = reinterpret_cast<ACameraDevice*>(device_);
    reader = reinterpret_cast<AImageReader*>(reader_);
    manager = reinterpret_cast<ACameraManager*>(manager_);
    request = reinterpret_cast<ACaptureRequest*>(request_);
    output = reinterpret_cast<ACaptureSessionOutput*>(output_);
    outputs = reinterpret_cast<ACaptureSessionOutputContainer*>(outputs_);
    session_ = target_ = device_ = reader_ = manager_ = nullptr;
    request_ = output_ = outputs_ = nullptr;
    device_opened_ = false;
    camera_callback_error_ = false;
    open_ = false;
    pending_ready_ = false;
    generation_ = delivered_generation_ = 0;
    // Open() lại sau Close() phải chờ onClosed MỚI — reset cờ cũ ở đây.
    session_signal_.Reset();
  }

  // Removing the listener first prevents a deleted reader from being used by
  // a later callback. The NDK call also drains callbacks already dispatched.
  if (reader != nullptr) {
    AImageReader_setImageListener(reader, nullptr);
  }
  bool session_closed = true;
  if (session != nullptr) {
    ACameraCaptureSession_stopRepeating(session);
    ACameraCaptureSession_close(session);
    session_closed = session_signal_.WaitForClose(std::chrono::seconds(2));
    if (!session_closed) {
      DMS_LOGE("camera session onClosed timeout (2 s) — teardown suy hịu");
    }
  }
  if (target != nullptr) {
    if (request != nullptr) {
      ACaptureRequest_removeTarget(request, target);
    }
    ACameraOutputTarget_free(target);
  }
  if (request != nullptr) {
    ACaptureRequest_free(request);
  }
  if (session_closed) {
    if (output != nullptr) {
      ACaptureSessionOutput_free(output);
    }
    if (outputs != nullptr) {
      ACaptureSessionOutputContainer_free(outputs);
    }
    if (reader != nullptr) {
      AImageReader_delete(reader);
    }
  } else {
    // onClosed chưa bắn: provider có thể còn nắm buffer của output/container/
    // reader. Bỏ các free này — leak có kiểm soát an toàn hơn crash Scudo;
    // Open() lần sau tạo container/output/reader riêng của nó.
    DMS_LOGE("camera session onClosed quá hạn: giữ output/container/reader");
  }
  if (device != nullptr) {
    ACameraDevice_close(device);
  }
  if (manager != nullptr) {
    ACameraManager_delete(manager);
  }
  // KHÔNG reset stopping_ về false ở đây. Hợp đồng của Close(): sau khi gọi,
  // mọi NextFrame đang chờ phải THỨC DẬY và trả false ngay — giữ stopping_
  // là cách duy nhất đảm bảo điều đó khi waiter chen vào sau notify_all.
  // Việc trả về trạng thái "sẵn sàng mở lại" là việc của Open(): nó reset
  // stopping_ khi mở lại. Nếu reset ngay tại đây, một NextFrame chỉ mới
  // bắt đầu sau notify_all sẽ ngủ tiếp tới hết cửa sổ 5 s — đóng camera
  // thành treo lặp vô hình.
#else
  std::lock_guard<std::mutex> lock(mutex_);
  stopping_ = true;
  frame_cv_.notify_all();
  device_opened_ = false;
  open_ = false;
  pending_ready_ = false;
  generation_ = delivered_generation_ = 0;
#endif
}

}  // namespace dms
