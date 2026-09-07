// native/include/dms/vehicle_aidl_sink.h
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>

#include "dms/vhal_publisher.h"

namespace dms {

// Cài đặt IVhalSink thật: gói android.hardware.automotive.vehicle.IVehicle
// (AIDL V3) qua libbinder_ndk.
//
// Vì sao ghi được vào property vốn là READ trong AIDL: DefaultVehicleHal
// ::checkPermissionHelper chỉ xét chế độ access trong CONFIG của property —
// không có kiểm tra danh tính người gọi ở tầng HAL (đó là việc của
// CarService). rpi4 khai lại DDAW_STATE/WARNING thành READ_WRITE qua
// /vendor/etc/automotive/vhaloverride/ nên dmsd đóng đúng vai
// vehicle-hardware backend, ghi vào VehiclePropertyStore và sự kiện
// property được phát tới mọi subscriber. Xem device/brcm/rpi4/dms/vhal/.
//
// Header này KHÔNG kéo theo type AIDL nào (pimpl), nhờ vậy nó biên dịch được
// trên host; phần thân chỉ có thật khi DMS_WITH_VHAL được bật.
class VehicleAidlSink : public IVhalSink {
 public:
  VehicleAidlSink();
  ~VehicleAidlSink() override;
  VehicleAidlSink(const VehicleAidlSink&) = delete;
  VehicleAidlSink& operator=(const VehicleAidlSink&) = delete;

  // Trả false khi không có dịch vụ VHAL (kể cả mọi lần build host). Người gọi
  // phải kiểm tra: chỉ khi true mới được cắm sink này vào Pipeline.
  bool Connect();

  bool SetInt32(int32_t prop_id, int32_t area_id, int32_t value) override;
  bool SetInt32Vec(int32_t prop_id, int32_t area_id, const int32_t* values,
                   size_t count) override;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace dms
