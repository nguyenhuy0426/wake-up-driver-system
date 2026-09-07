// native/include/dms/vhal_publisher.h
#pragma once
#include <cstddef>
#include <cstdint>

#include "dms/dms_status.h"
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

// Cổng ghi VHAL. Trên thiết bị, cài đặt thật gói IVehicle::setValues (xem
// vehicle_aidl_sink.h); trên host thì test cắm bản giả vào. Giữ platform sau
// interface đúng như IFrameSource/ICanSink/IInferenceEngine.
//
// Ghi được vào hai property DDAW là nhờ overlay cấu hình VHAL của rpi4 khai
// lại chúng thành READ_WRITE — xem device/brcm/rpi4/dms/vhal/. AOSP không
// kiểm tra danh tính người gọi ở tầng HAL, chế độ access trong config MỚI là
// cổng; đây là kênh có kiểm soát, không phải lách luật.
class IVhalSink {
 public:
  virtual ~IVhalSink() = default;
  virtual bool SetInt32(int32_t prop_id, int32_t area_id, int32_t value) = 0;
  // Thuần ảo, KHÔNG mặc định `return false`: một cài đặt quên viết hàm này
  // sẽ nuốt lặng toàn bộ kênh sức khoẻ mà không ai biết.
  virtual bool SetInt32Vec(int32_t prop_id, int32_t area_id,
                           const int32_t* values, size_t count) = 0;
};

class VhalPublisher {
 public:
  explicit VhalPublisher(IVhalSink* sink) : sink_(sink) {}

  // Mặc định: đập lại giá trị KHÔNG đổi mỗi 3 s, và đẩy sức khoẻ 1 Hz.
  static constexpr int64_t kDefaultHeartbeatUs = 3'000'000;
  static constexpr int64_t kDefaultStatusPeriodUs = 1'000'000;

  // Ghi hai property, chỉ khi giá trị thực sự đổi (chúng là ON_CHANGE) HOẶC
  // khi đã quá hạn nhịp tim. Trả false nếu có bất kỳ lần ghi nào hỏng; giá
  // trị hỏng KHÔNG được ghi nhớ, để nhịp sau thử lại.
  //
  // Vì sao cần nhịp tim: VehiclePropertyStore chỉ phát sự kiện ON_CHANGE khi
  // giá trị đổi, nhưng nó đóng dấu timestamp cho MỌI lần ghi. Ứng dụng poll
  // getProperty nhờ dấu thời gian đó mới phân biệt được "OK và còn sống" với
  // "OK từ mười phút trước rồi dmsd chết".
  bool Publish(DriverState s, float perclos, int64_t now_us);

  // Property vendor mang sức khoẻ, giới hạn nhịp. Lần ghi hỏng KHÔNG tính là
  // đã gửi, nên nhịp kế tiếp thử lại ngay chứ không đợi hết chu kỳ.
  bool PublishStatus(const DmsStatus& st, int64_t now_us);

  // Lúc tắt máy: ép cả hai property chuẩn về ErrorState, BỎ QUA dedupe. Nếu
  // không, giá trị "tỉnh táo" cuối cùng nằm lại trong property store vĩnh viễn.
  bool PublishUnknown(int64_t now_us);

  void set_heartbeat_us(int64_t v) { heartbeat_us_ = v; }
  void set_status_period_us(int64_t v) { status_period_us_ = v; }

  IVhalSink* sink() const { return sink_; }
  uint64_t writes() const { return writes_; }
  uint64_t failures() const { return failures_; }

 private:
  // Một property ON_CHANGE cùng mốc thời gian lần ghi thành công gần nhất.
  struct Cached {
    // Sentinel "chưa gửi gì": không trùng KSS hay ErrorState hợp lệ nào.
    static constexpr int32_t kUnset = INT32_MIN;
    int32_t value = kUnset;
    int64_t written_us = 0;
  };

  bool PublishOne(int32_t prop_id, int32_t value, Cached* c, int64_t now_us,
                  bool force);

  IVhalSink* sink_;
  int64_t heartbeat_us_ = kDefaultHeartbeatUs;
  int64_t status_period_us_ = kDefaultStatusPeriodUs;
  Cached state_;
  Cached warning_;
  bool status_sent_ = false;
  int64_t status_us_ = 0;
  uint64_t writes_ = 0;
  uint64_t failures_ = 0;
};

}  // namespace dms
