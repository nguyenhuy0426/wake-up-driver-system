// native/include/dms/vhal_publisher.h
#pragma once
#include <cstdint>
#include "dms/types.h"

namespace dms {

// Property chuẩn DDAW của AOSP Automotive. Tính từ VehicleProperty.aidl:
//   STATE   = 0x101A + SYSTEM(0x10000000) + GLOBAL(0x01000000) + INT32(0x00400000)
//           = 0x1140101A = 289411098
//   WARNING = 0x101C + ... = 0x1140101C = 289411100
// KHÔNG tự chế property mới: DDAW đã có sẵn và Car API đã hiểu nó (H15).
constexpr int32_t kPropDrowsinessState = 289411098;
constexpr int32_t kPropDrowsinessWarning = 289411100;
constexpr int32_t kAreaGlobal = 0;

// DriverDrowsinessAttentionWarning.aidl
constexpr int32_t kWarningNo = 1;   // NO_WARNING
constexpr int32_t kWarningYes = 2;  // WARNING

// ErrorState.aidl — cả hai property đều nhận giá trị ErrorState (âm) khi
// hệ thống không đưa ra được kết luận. Đây là chỗ đúng để nói "tôi không
// biết", thay vì bịa ra một thứ hạng KSS.
constexpr int32_t kErrOther = -1;            // OTHER_ERROR_STATE
constexpr int32_t kErrPoorVisibility = -5;   // NOT_AVAILABLE_POOR_VISIBILITY

// Ánh xạ sang thang Karolinska Sleepiness Scale 1-9 mà
// DRIVER_DROWSINESS_ATTENTION_STATE (289411098) mong đợi.
// 1 = cực kỳ tỉnh táo, 9 = cực kỳ buồn ngủ. Trả giá trị ÂM (ErrorState)
// khi chưa hiệu chuẩn xong hoặc đang mất mặt.
int KssFromState(DriverState s, float perclos);

// Giá trị cho DRIVER_DROWSINESS_ATTENTION_WARNING (289411100).
int32_t WarningFromState(DriverState s);

// Cổng ghi VHAL. Trên thiết bị, cài đặt thật gói IVehicle::setValues; trên
// host thì test cắm bản giả vào. Giữ platform sau interface đúng như
// IFrameSource/ICanSink/IInferenceEngine.
class IVhalSink {
 public:
  virtual ~IVhalSink() = default;
  virtual bool SetInt32(int32_t prop_id, int32_t area_id, int32_t value) = 0;
};

class VhalPublisher {
 public:
  explicit VhalPublisher(IVhalSink* sink) : sink_(sink) {}

  // Ghi hai property, chỉ khi giá trị thực sự đổi (chúng là ON_CHANGE).
  // Trả false nếu có bất kỳ lần ghi nào hỏng; giá trị hỏng KHÔNG được ghi
  // nhớ, để nhịp sau thử lại.
  bool Publish(DriverState s, float perclos);

  IVhalSink* sink() const { return sink_; }
  uint64_t writes() const { return writes_; }
  uint64_t failures() const { return failures_; }

 private:
  bool PublishOne(int32_t prop_id, int32_t value, int32_t* last);

  IVhalSink* sink_;
  // Sentinel "chưa gửi gì": không trùng bất kỳ KSS hay ErrorState hợp lệ nào.
  static constexpr int32_t kUnset = INT32_MIN;
  int32_t last_state_ = kUnset;
  int32_t last_warning_ = kUnset;
  uint64_t writes_ = 0;
  uint64_t failures_ = 0;
};

}  // namespace dms
