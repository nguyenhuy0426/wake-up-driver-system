# ADR-0001: `dmsd` chạy như system daemon, không phải vendor/APEX

## Status

Accepted (QĐ-1, handoff mục 3 — đã chốt 2026-08-31)

## Context

Bản plan gốc định mô hình hoá `dmsd` theo template `device/brcm/rpi4/suspend_blocker/` (cc_binary + rc + sepolicy). Rà soát cây `/home/huynn/aosp` cho thấy hai sự thật đã kiểm chứng (handoff mục 2):

- `suspend_blocker` thực chất là **vendor APEX** (`cc_binary{installable:false}` + `prebuilt_etc{installable:false}` + `apex{}`), chạy từ `/apex/.../bin/` — không phải template cho một cc_binary thường.
- Vendor process dùng vndbinder nên **không thể** với tới `cameraserver`; `libcamera2ndk` cũng không có `vendor_available` (`frameworks/av/camera/ndk/Android.bp`). Muốn dùng camera → phải là **system process**.

Đây là vi phạm ranh giới Treble, không phải lỗi link đơn thuần — blocker B1 và B2 của bản rà soát.

## Decision

`dmsd` chạy như **system daemon**, cài vào `/system/bin/dmsd`. Không vendor, không APEX, không đóng gói APEX. Việc này xoá sạch blocker B1 (camera không với tới được từ vendor) và B2 (đóng gói APEX).

## Consequences

**Thuận:**
- `dmsd` gọi được `ACameraManager_openCamera` qua `cameraserver` — pipeline camera chạy được.
- Không cần xây dựng/publish APEX, không cần chuẩn hoá ABI module; đường găng implementation rút ngắn.

**Đánh đổi (nêu rõ):**
- **Không đúng chuẩn sản phẩm thương mại.** Sản phẩm thật phải là vendor daemon + EVS (External Camera System) hoặc camera HAL riêng; đặt `dmsd` trong system image làm mất khả năng cập nhật độc lập với framework, và vi phạm triết lý Treble (system code truy cập thiết bị phần cứng trực tiếp qua SocketCAN/SPI).
- Chấp nhận cho **prototype**; nếu tiến tới sản phẩm hoá phải refactor theo hướng vendor + EVS và ghi ở đó.

## Alternatives considered

| Phương án | Lý do loại / ghi chú |
|---|---|
| Vendor daemon (`/vendor/bin/hw/dmsd`) như plan gốc | Bị chặn bởi Treble: vndbinder không với tới `cameraserver`; `libcamera2ndk` không `vendor_available` |
| Vendor APEX theo template `suspend_blocker` | Vẫn là vendor process — không giải quyết được vấn đề camera; thêm chi phí đóng gói APEX vô ích |
| EVS manager + vendor stack | Đúng chuẩn automotive, nhưng ngoài phạm vi và ngân sách thời gian của prototype |
