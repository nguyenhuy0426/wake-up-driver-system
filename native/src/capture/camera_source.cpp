#include "dms/camera_source.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <string>

#if defined(__ANDROID__)
#include <camera/NdkCameraCaptureSession.h>
#include <camera/NdkCameraDevice.h>
#include <camera/NdkCameraManager.h>
#include <camera/NdkCameraMetadataTags.h>
#include <camera/NdkCaptureRequest.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>
#include <android/log.h>

#define DMS_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "dms-camera", __VA_ARGS__)
#define DMS_LOGI(...) __android_log_print(ANDROID_LOG_INFO, "dms-camera", __VA_ARGS__)
#else
#define DMS_LOGE(...) ((void)0)
#define DMS_LOGI(...) ((void)0)
#endif

namespace dms {

CameraFrameSource::CameraFrameSource(int width, int height, int fps)
    : requested_width_(std::max(width, 2)),
      requested_height_(std::max(height, 2)),
      fps_(std::max(fps, 1)) {}

CameraFrameSource::~CameraFrameSource() { Close(); }

#if defined(__ANDROID__)
void CameraFrameSource::OnCameraDisconnected(void* context, void* opaque_device) {
  auto* device = static_cast<ACameraDevice*>(opaque_device);
  auto* source = static_cast<CameraFrameSource*>(context);
  std::lock_guard<std::mutex> lock(source->mutex_);
  if (source->device_ == device) source->device_opened_ = false;
  source->frame_cv_.notify_all();
}

void CameraFrameSource::OnCameraError(void* context, void* opaque_device, int error) {
  auto* device = static_cast<ACameraDevice*>(opaque_device);
  auto* source = static_cast<CameraFrameSource*>(context);
  DMS_LOGE("camera error=%d id=%s", error,
           device == nullptr ? "?" : ACameraDevice_getId(device));
  std::lock_guard<std::mutex> lock(source->mutex_);
  source->device_opened_ = false;
  source->camera_callback_error_ = true;
  source->open_cv_.notify_all();
  source->frame_cv_.notify_all();
}

void CameraFrameSource::OnImage(void* context, void*) {
  static_cast<CameraFrameSource*>(context)->OnImageAvailable();
}

void OnSessionReady(void*, ACameraCaptureSession*) {}
void OnSessionActive(void*, ACameraCaptureSession*) {}

#endif

bool CameraFrameSource::Open() {
#if !defined(__ANDROID__)
  return false;
#else
  Close();
  {  // Close() để stopping_ = true theo hợp đồng; mở lại phải xoá nó trước.
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = false;
  }
  auto* manager = ACameraManager_create();
  if (manager == nullptr) {
    DMS_LOGE("ACameraManager_create failed");
    return false;
  }
  manager_ = manager;

  ACameraIdList* ids = nullptr;
  if (ACameraManager_getCameraIdList(manager, &ids) != ACAMERA_OK || ids == nullptr
      || ids->numCameras == 0) {
    DMS_LOGE("camera HAL returned no camera ids");
    if (ids != nullptr) ACameraManager_deleteCameraIdList(ids);
    Close();
    return false;
  }
  // Camera id 0 is normally the CSI sensor on the RPi product. If the HAL
  // enumerates a different order, use the first available id and record it in
  // logcat; the settings screen separately reports the camera inventory.
  // The id list is freed immediately after openCamera; retain the string for
  // diagnostics instead of logging a pointer into freed framework memory.
  const std::string camera_id_value = ids->cameraIds[0];
  ACameraDevice_StateCallbacks callbacks{};
  callbacks.context = this;
  callbacks.onDisconnected = [](void* c, ACameraDevice* d) {
    CameraFrameSource::OnCameraDisconnected(c, d);
  };
  callbacks.onError = [](void* c, ACameraDevice* d, int e) {
    CameraFrameSource::OnCameraError(c, d, e);
  };
  callbacks.onClientSharedAccessPriorityChanged = nullptr;
  camera_status_t open_status = ACAMERA_ERROR_UNKNOWN;
  ACameraDevice* opened_device = nullptr;
  open_status = ACameraManager_openCamera(
      manager, camera_id_value.c_str(), &callbacks, &opened_device);
  ACameraManager_deleteCameraIdList(ids);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    device_ = opened_device;
    device_opened_ = open_status == ACAMERA_OK && opened_device != nullptr
        && !camera_callback_error_;
  }
  if (!device_opened_) {
    DMS_LOGE("open camera failed status=%d", open_status);
    Close();
    return false;
  }

  AImageReader* reader = nullptr;
  const media_status_t reader_status = AImageReader_new(
      requested_width_, requested_height_, AIMAGE_FORMAT_YUV_420_888, 4, &reader);
  if (reader_status != AMEDIA_OK) {
    DMS_LOGE("AImageReader_new failed status=%d size=%dx%d", reader_status,
             requested_width_, requested_height_);
    Close();
    return false;
  }
  reader_ = reader;
  AImageReader_ImageListener listener{};
  listener.context = this;
  listener.onImageAvailable = [](void* c, AImageReader* r) {
    CameraFrameSource::OnImage(c, r);
  };
  const media_status_t listener_status = AImageReader_setImageListener(reader, &listener);
  if (listener_status != AMEDIA_OK) {
    DMS_LOGE("AImageReader_setImageListener failed status=%d", listener_status);
    Close();
    return false;
  }

  ANativeWindow* window = nullptr;
  if (AImageReader_getWindow(reader, &window) != AMEDIA_OK || window == nullptr
      || ACaptureSessionOutputContainer_create(
             reinterpret_cast<ACaptureSessionOutputContainer**>(&outputs_)) != ACAMERA_OK
      || ACaptureSessionOutput_create(
             window, reinterpret_cast<ACaptureSessionOutput**>(&output_)) != ACAMERA_OK
      || ACaptureSessionOutputContainer_add(
             reinterpret_cast<ACaptureSessionOutputContainer*>(outputs_),
             reinterpret_cast<ACaptureSessionOutput*>(output_)) != ACAMERA_OK) {
    Close();
    return false;
  }

  ACameraCaptureSession_stateCallbacks session_callbacks{};
  session_callbacks.context = this;
  // Lambda capture-less giữ chữ ký NDK (ACameraCaptureSession*) nhưng được
  // viết tại chỗ đăng ký — truy cập private member của class hợp lệ vì nằm
  // trong scope Open(); OnSessionClosed(void*) vẫn host-testable.
  session_callbacks.onClosed = [](void* c, ACameraCaptureSession*) {
    CameraFrameSource::OnSessionClosed(c, nullptr);
  };
  session_callbacks.onReady = OnSessionReady;
  session_callbacks.onActive = OnSessionActive;
  const camera_status_t session_status = ACameraDevice_createCaptureSession(
      reinterpret_cast<ACameraDevice*>(device_),
      reinterpret_cast<ACaptureSessionOutputContainer*>(outputs_),
      &session_callbacks,
      reinterpret_cast<ACameraCaptureSession**>(&session_));
  const camera_status_t request_status = session_status == ACAMERA_OK
      ? ACameraDevice_createCaptureRequest(
            reinterpret_cast<ACameraDevice*>(device_), TEMPLATE_PREVIEW,
            reinterpret_cast<ACaptureRequest**>(&request_))
      : session_status;
  const camera_status_t target_status = request_status == ACAMERA_OK
      ? ACameraOutputTarget_create(
            window, reinterpret_cast<ACameraOutputTarget**>(&target_))
      : request_status;
  const camera_status_t add_target_status = target_status == ACAMERA_OK
      ? ACaptureRequest_addTarget(
            reinterpret_cast<ACaptureRequest*>(request_),
            reinterpret_cast<ACameraOutputTarget*>(target_))
      : target_status;
  if (add_target_status != ACAMERA_OK) {
    DMS_LOGE("camera capture session setup failed status=%d", add_target_status);
    Close();
    return false;
  }
  std::array<int32_t, 2> fps_range{fps_, fps_};
  if (ACaptureRequest_setEntry_i32(
          reinterpret_cast<ACaptureRequest*>(request_),
          ACAMERA_CONTROL_AE_TARGET_FPS_RANGE, 2, fps_range.data()) != ACAMERA_OK) {
    // Some HALs only expose a small set of ranges. The default preview range
    // is safer than refusing a working sensor solely because 15 FPS is not an
    // advertised exact interval.
    DMS_LOGE("camera HAL rejected requested FPS range=%d", fps_);
  }
  const camera_status_t repeating_status = ACameraCaptureSession_setRepeatingRequest(
      reinterpret_cast<ACameraCaptureSession*>(session_), nullptr, 1,
      reinterpret_cast<ACaptureRequest**>(&request_), nullptr);
  if (repeating_status != ACAMERA_OK) {
    DMS_LOGE("camera repeating request failed status=%d", repeating_status);
    Close();
    return false;
  }
  DMS_LOGI("camera opened id=%s stream=%dx%d fps=%d", camera_id_value.c_str(),
           requested_width_, requested_height_, fps_);
  open_ = true;
  return true;
#endif
}

bool CameraFrameSource::NextFrame(Frame* out) {
  if (out == nullptr) return false;
  std::unique_lock<std::mutex> lock(mutex_);
  // Cửa sổ FRAME ĐẦU phải dài hơn nhịp frame: lúc boot lạnh, ISP/libcamera
  // cần vài giây warm-up (AE hội tụ, ISP ra frame đầu) trước khi frame đầu
  // tiên tới. Đợi 250 ms cho frame đầu là nguồn gốc lỗi 09-21: dmsd thoát
  // sạch (exit 0) ngay sau khi mở camera thành công và init restart thành
  // vòng lặp vĩnh viễn — hệ thống "sống" nhưng không bao giờ có hình.
  // 250 ms vẫn là khoảng chờ đúng cho CÁC frame về sau (drop-late).
  const bool first_frame = generation_ == 0;
  if (!frame_cv_.wait_for(lock, first_frame ? std::chrono::milliseconds(5'000)
                                            : std::chrono::milliseconds(250),
                          [this] {
                            return stopping_
                                || (pending_ready_ && generation_ != delivered_generation_);
                          })) {
    DMS_LOGE("camera frame timeout %s", first_frame ? "first-frame 5 s" : "250 ms");
    return false;
  }
  if (stopping_ || !pending_ready_) return false;
  active_y_.swap(pending_y_);
  active_u_.swap(pending_u_);
  active_v_.swap(pending_v_);
  delivered_generation_ = generation_;
  pending_ready_ = false;
  out->ts_us = active_timestamp_us_;
  out->width = active_width_;
  out->height = active_height_;
  out->y = active_y_.data();
  out->u = active_u_.data();
  out->v = active_v_.data();
  out->y_stride = active_width_;
  out->uv_stride = active_width_ / 2;
  out->uv_pixel_stride = 1;
  return true;
}

void CameraFrameSource::OnImageAvailable() {
#if defined(__ANDROID__)
  AImage* image = nullptr;
  {
    // Giữ mutex_ xuyên suốt acquire -> copy -> delete: Close() có thể đang
    // chạy song song trên thread khác và kết thúc bằng AImageReader_delete.
    // Không giữ lock, acquireLatestImage có thể chạy vào một reader đã bị
    // xoá — use-after-free (NdkImageReader không tự khoá). CopyImageLocked
    // copy plane rồi mới swap pending_, nên giữ lock thêm ~1 ms/frame ở 15 fps.
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) return;
    auto* reader = reinterpret_cast<AImageReader*>(reader_);
    if (reader == nullptr ||
        AImageReader_acquireLatestImage(reader, &image) != AMEDIA_OK) {
      return;
    }
    if (!CopyImageLocked(image)) DMS_LOGE("could not copy camera image");
    AImage_delete(image);
  }
#endif
}

bool CameraFrameSource::CopyImageLocked(void* opaque_image) {
#if !defined(__ANDROID__)
  (void)opaque_image;
  return false;
#else
  // MỚI: hàm này CHỈ được gọi khi caller đang giữ mutex_ (OnImageAvailable).
  // Caller giữ lock tới hết AImage_delete để Close() không thể xoá reader
  // giữa chừng.
  auto* image = static_cast<AImage*>(opaque_image);
  int32_t width = 0, height = 0;
  int64_t timestamp_ns = 0;
  if (AImage_getWidth(image, &width) != AMEDIA_OK
      || AImage_getHeight(image, &height) != AMEDIA_OK
      || AImage_getTimestamp(image, &timestamp_ns) != AMEDIA_OK
      || width < 2 || height < 2) return false;

  std::vector<uint8_t> y(static_cast<size_t>(width) * height);
  std::vector<uint8_t> u(static_cast<size_t>(width / 2) * (height / 2));
  std::vector<uint8_t> v(u.size());
  for (int plane = 0; plane < 3; ++plane) {
    uint8_t* data = nullptr;
    int data_length = 0, row_stride = 0, pixel_stride = 0;
    if (AImage_getPlaneData(image, plane, &data, &data_length) != AMEDIA_OK
        || AImage_getPlaneRowStride(image, plane, &row_stride) != AMEDIA_OK
        || AImage_getPlanePixelStride(image, plane, &pixel_stride) != AMEDIA_OK
        || data == nullptr || row_stride <= 0 || pixel_stride <= 0) return false;
    const int plane_width = plane == 0 ? width : width / 2;
    const int plane_height = plane == 0 ? height : height / 2;
    auto& dst = plane == 0 ? y : (plane == 1 ? u : v);
    for (int row = 0; row < plane_height; ++row) {
      for (int col = 0; col < plane_width; ++col) {
        const size_t source = static_cast<size_t>(row) * row_stride
            + static_cast<size_t>(col) * pixel_stride;
        if (source >= static_cast<size_t>(data_length)) return false;
        dst[static_cast<size_t>(row) * plane_width + col] = data[source];
      }
    }
  }
  // Caller (OnImageAvailable) đã giữ mutex_ — không khoá lại ở đây.
  pending_y_.swap(y);
  pending_u_.swap(u);
  pending_v_.swap(v);
  active_width_ = width;
  active_height_ = height;
  active_timestamp_us_ = timestamp_ns / 1000;
  pending_ready_ = true;
  ++generation_;
  frame_cv_.notify_one();
  return true;
#endif
}

}  // namespace dms
