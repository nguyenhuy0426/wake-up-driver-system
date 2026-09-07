// native/src/vhal/vehicle_aidl_sink.cpp
#include "dms/vehicle_aidl_sink.h"

#if defined(DMS_WITH_VHAL)

#include <aidl/android/hardware/automotive/vehicle/BnVehicleCallback.h>
#include <aidl/android/hardware/automotive/vehicle/IVehicle.h>
#include <aidl/android/hardware/automotive/vehicle/SetValueRequest.h>
#include <aidl/android/hardware/automotive/vehicle/SetValueRequests.h>
#include <aidl/android/hardware/automotive/vehicle/StatusCode.h>
#include <aidl/android/hardware/automotive/vehicle/VehiclePropValue.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <vector>

namespace dms {
namespace {

namespace vhal = ::aidl::android::hardware::automotive::vehicle;

constexpr char kVhalService[] =
    "android.hardware.automotive.vehicle.IVehicle/default";
// Bus xe không đợi được: thà báo hỏng và thử lại nhịp sau còn hơn treo vòng
// lặp phát hiện buồn ngủ vì một VHAL đang kẹt.
constexpr auto kSetTimeout = std::chrono::milliseconds(500);

// setValues trả kết quả BẤT ĐỒNG BỘ qua IVehicleCallback::onSetValues, nên
// phải có một callback thật mới biết lần ghi có tới nơi hay không.
class SetResultWaiter : public vhal::BnVehicleCallback {
 public:
  ::ndk::ScopedAStatus onGetValues(const vhal::GetValueResults&) override {
    return ::ndk::ScopedAStatus::ok();
  }
  ::ndk::ScopedAStatus onSetValues(const vhal::SetValueResults& r) override {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& p : r.payloads) {
      if (p.requestId != waiting_id_) continue;
      status_ = p.status;
      done_ = true;
    }
    cv_.notify_all();
    return ::ndk::ScopedAStatus::ok();
  }
  ::ndk::ScopedAStatus onPropertyEvent(const vhal::VehiclePropValues&,
                                       int32_t) override {
    return ::ndk::ScopedAStatus::ok();
  }
  ::ndk::ScopedAStatus onPropertySetError(const vhal::VehiclePropErrors&) override {
    return ::ndk::ScopedAStatus::ok();
  }

  void Arm(int64_t request_id) {
    std::lock_guard<std::mutex> lock(mu_);
    waiting_id_ = request_id;
    done_ = false;
    status_ = vhal::StatusCode::TRY_AGAIN;
  }

  // false khi hết hạn chờ HOẶC khi VHAL trả mã lỗi — hai chuyện đều là
  // "giá trị chưa vào property store", và cả hai đều phải thử lại.
  bool Await() {
    std::unique_lock<std::mutex> lock(mu_);
    if (!cv_.wait_for(lock, kSetTimeout, [this] { return done_; })) {
      ALOGW("dmsd: VHAL setValues timed out after %lldms",
            static_cast<long long>(kSetTimeout.count()));
      return false;
    }
    return status_ == vhal::StatusCode::OK;
  }

 private:
  std::mutex mu_;
  std::condition_variable cv_;
  int64_t waiting_id_ = -1;
  bool done_ = false;
  vhal::StatusCode status_ = vhal::StatusCode::TRY_AGAIN;
};

}  // namespace

struct VehicleAidlSink::Impl {
  std::shared_ptr<vhal::IVehicle> vehicle;
  std::shared_ptr<SetResultWaiter> waiter;
  std::mutex call_mu;  // tuần tự hoá: waiter chỉ chờ được một request một lúc
  int64_t next_request_id = 1;

  // timestamp để 0: FakeVehicleHardware::setValue gọi writeValue với
  // useCurrentTimestamp=true, nên VHAL tự đóng dấu. Tự điền đồng hồ của mình
  // vào đây là cách chắc chắn để dính "outdated timestampNanos".
  bool Set(const vhal::VehiclePropValue& value) {
    std::lock_guard<std::mutex> lock(call_mu);
    vhal::SetValueRequest req;
    req.requestId = next_request_id++;
    req.value = value;
    vhal::SetValueRequests reqs;
    reqs.payloads.push_back(std::move(req));

    waiter->Arm(reqs.payloads[0].requestId);
    const auto st = vehicle->setValues(waiter, reqs);
    if (!st.isOk()) {
      ALOGE("dmsd: VHAL setValues transport error on prop %d: %s", value.prop,
            st.getDescription().c_str());
      return false;
    }
    return waiter->Await();
  }
};

VehicleAidlSink::VehicleAidlSink() : impl_(std::make_unique<Impl>()) {}
VehicleAidlSink::~VehicleAidlSink() = default;

bool VehicleAidlSink::Connect() {
  // Không dùng waitForService: nó chờ vô hạn. dmsd chạy sau boot_completed,
  // nên VHAL vắng mặt là bất thường — báo ngay để chạy tiếp ở chế độ chỉ CAN.
  ::ndk::SpAIBinder binder(AServiceManager_checkService(kVhalService));
  if (binder.get() == nullptr) {
    ALOGW("dmsd: %s not available; running CAN-only", kVhalService);
    return false;
  }
  impl_->vehicle = vhal::IVehicle::fromBinder(binder);
  if (impl_->vehicle == nullptr) {
    ALOGE("dmsd: %s is not an IVehicle", kVhalService);
    return false;
  }
  // Callback chỉ về được khi tiến trình có thread pool binder đang chạy.
  ABinderProcess_startThreadPool();
  impl_->waiter = ::ndk::SharedRefBase::make<SetResultWaiter>();
  return true;
}

bool VehicleAidlSink::SetInt32(int32_t prop_id, int32_t area_id, int32_t v) {
  if (impl_->vehicle == nullptr) return false;
  vhal::VehiclePropValue value;
  value.prop = prop_id;
  value.areaId = area_id;
  value.timestamp = 0;
  value.value.int32Values = {v};
  return impl_->Set(value);
}

bool VehicleAidlSink::SetInt32Vec(int32_t prop_id, int32_t area_id,
                                  const int32_t* values, size_t count) {
  if (impl_->vehicle == nullptr) return false;
  vhal::VehiclePropValue value;
  value.prop = prop_id;
  value.areaId = area_id;
  value.timestamp = 0;
  value.value.int32Values.assign(values, values + count);
  return impl_->Set(value);
}

}  // namespace dms

#else  // !DMS_WITH_VHAL

namespace dms {

// Build host: không có binder. Connect() trả false nên Pipeline không bao giờ
// nhận sink này, và không có đường nào để một lần ghi hỏng đi qua im lặng.
struct VehicleAidlSink::Impl {};

VehicleAidlSink::VehicleAidlSink() = default;
VehicleAidlSink::~VehicleAidlSink() = default;
bool VehicleAidlSink::Connect() { return false; }
bool VehicleAidlSink::SetInt32(int32_t, int32_t, int32_t) { return false; }
bool VehicleAidlSink::SetInt32Vec(int32_t, int32_t, const int32_t*, size_t) {
  return false;
}

}  // namespace dms

#endif  // DMS_WITH_VHAL
