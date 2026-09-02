# DMS — Kiến trúc hệ thống

**Dự án:** Driver Monitoring System trên Raspberry Pi 4 + AOSP 15 Automotive (`aosp_rpi4_car-bp1a-userdebug`)
**Nguồn sự thật:** `docs/superpowers/handoff/2026-08-31-dms-context-handoff.md` (mục 2, 3, 4) — KHÔNG suy diễn lại.

---

## 1. Sơ đồ khối phần cứng (2 node)

```mermaid
flowchart LR
    subgraph nodeA["Node A — RPi4 (AOSP 15 Automotive)"]
        CAM["Camera RGB<br/>640x480 YUV_420_888"]
        DMSD["dmsd — system daemon<br/>/system/bin/dmsd"]
        SOC["RPi4B<br/>4x Cortex-A72"]
        MCP["MCP2515<br/>CAN controller, 8 MHz XTAL"]
        TRX1["SN65HVD230<br/>CAN transceiver 3.3 V"]
        CAM --> DMSD
        DMSD --> SOC
        SOC -- "SPI0 8 MHz, CE0, INT GPIO25" --> MCP
        MCP --> TRX1
    end
    subgraph nodeB["Node B — ESP32-C3 actuator"]
        TRX2["SN65HVD230"]
        TWAI["ESP32-C3<br/>TWAI controller"]
        FW["Firmware<br/>heartbeat watchdog + FSM decode"]
        BZ["Buzzer (PWM)"]
        LED["Warning light"]
        TRX2 --> TWAI
        TWAI --> FW
        FW --> BZ
        FW --> LED
    end
    TRX1 <-- "CAN H/L twisted pair<br/>500 kbps, 120 Ω x2" --> TRX2
```

Sự thật phần cứng đã kiểm chứng (handoff mục 2):

| Hạng mục | Sự thật |
|---|---|
| SPI | `CONFIG_SPI_BCM2835=y` — sẵn sàng |
| Overlay MCP2515 | `device/brcm/rpi4-kernel/overlays/mcp2515-can0.dtbo` đã ship sẵn; `dtoverlay=mcp2515-can0,oscillator=8000000,interrupt=25` |
| CAN bus | 500 kbps, twisted pair, termination 120 Ω ở **cả hai đầu** |
| BOM transceiver | TJA1050 trên module MCP2515 phổ biến, **cấp toàn module ở 3,3 V** cho bring-up (GPIO Pi không chịu 5 V). Tách nguồn MCP2515 3,3 V / TJA1050 5 V trước khi thử trên xe — xem [ADR-0004](adr/0004-mcp2515-module-8mhz-tja1050.md) |
| Nguồn | RPi4 5 V/3 A, tổng rig ≈ 7–8 W |

Kernel: CAN đang **tắt** trong defconfig (`android_rpi4_defconfig:1518` → `# CONFIG_CAN is not set`); phải bật `CONFIG_CAN`, `CONFIG_CAN_RAW`, `CONFIG_CAN_DEV`, `CONFIG_CAN_MCP251X`, `CONFIG_CAN_CALC_BITTIMING` (M9). Build kernel bằng Kleaf: `tools/bazel build //common:rpi4`.

---

## 2. Bảng phân tầng phần mềm

Copy từ `DMS_Project_Plan.md` §2.2, đã sửa dòng `dmsd` theo QĐ-1 (handoff mục 3): **system daemon `/system/bin/dmsd`, không vendor, không APEX**.

| Layer | Component | Notes (grounded in the local tree) |
|-------|-----------|------------------------------------|
| Firmware | RPi boot chain (`start4.elf`, `config.txt`) | `config.txt` tại `device/brcm/rpi4/boot/config.txt`; overlays ship trong `device/brcm/rpi4-kernel/overlays/` (kèm `mcp2515-can0.dtbo`) |
| Kernel | Linux 6.6.116 (`/home/huynn/aosp/kernel/common`, `android_rpi4_defconfig`) | CAN **đang tắt** (dòng 1518); SPI OK (`CONFIG_SPI_BCM2835=y`). Build lại bằng `tools/bazel build //common:rpi4` (KHÔNG phải `build/build.sh` — file không tồn tại) |
| Kernel/DT | MCP2515 node | Áp lúc boot qua `dtoverlay=mcp2515-can0,oscillator=8000000,interrupt=25` |
| AOSP HAL | Camera (libcamera HAL đã wired trong `device.mk`), `android.hardware.automotive.can-service` (đã có trong product theo `aosp_rpi4_car.mk:57-64`, kèm `canhalctrl`/`canhaldump`/`canhalsend`) | `dmsd` nói SocketCAN trực tiếp để đơn giản; dựng can0 bằng `canhalctrl`, KHÔNG dùng `/system/bin/ip` (H12) |
| Native service | **`dmsd` — system daemon, cài tại `/system/bin/dmsd`** (không vendor, không APEX) | Bắt buộc theo QĐ-1: vendor process dùng vndbinder không với tới `cameraserver`, `libcamera2ndk` không `vendor_available`. Template `suspend_blocker` là vendor APEX — KHÔNG dùng làm template |
| Models | BlazeFace + face mesh + 2 head phụ (eye-state, yawn), `.tflite` | BlazeFace `.tflite` chính chủ Google (QĐ-2); mesh giữ **FP32** (H4); cài vào `/system/etc/dms/` (system daemon), mmap-load |
| Inference | TensorFlow Lite C++ (vendored prebuilt `libtensorflowlite.so` + XNNPACK) | Cùng file `.tflite` chạy được cả x86 host lẫn aarch64 (điều kiện test host-first) |
| Framework | CarService / VHAL | Property chuẩn đã tồn tại (H15): `DRIVER_DROWSINESS_ATTENTION_STATE = 289411098` (thang KSS 1–9), `DRIVER_DROWSINESS_ATTENTION_WARNING = 289411100` — KHÔNG tự chế property mới |
| Init/SELinux | `.rc` + `device/brcm/rpi4/sepolicy/` | Board boot **permissive** (`androidboot.selinux=permissive`); vẫn viết policy. KHÔNG dùng `critical` trong .rc (H11 — reboot head unit sau 4 crash/4 phút), dùng `onrestart` thường |
| Watchdog | init auto-restart (không `critical`) + CAN heartbeat + ESP32 fail-safe | Defense in depth (§10.5); heartbeat có grace period 5 s sau boot (H14) |

---

## 3. Luồng dữ liệu 7 bước

1. Camera streams 640×480 (YUV_420_888); `dmsd` (system process) dequeue qua **Camera2 NDK**; chính sách **drop-late** — luôn xử lý frame mới nhất, không xếp hàng.
2. `libyuv` chuyển YUV→RGB và tạo input letterboxed **192×192** cho detector; ROI mặt lấy từ tracker.
3. TFLite inference: (a) **BlazeFace** (QĐ-2) chạy **mỗi 5 frame** hoặc khi mất track; box được map ngược về tọa độ full-res rồi **mở rộng 1.25**; (b) face mesh **FP32** (H4 — không lượng tử hoá mesh) chạy mỗi frame, input crop từ **frame gốc full-res** (H9 — KHÔNG crop từ ảnh đã letterbox 192²).
4. Heuristics: EAR mỗi mắt, MAR (miệng), head-pose qua `solvePnP` trên 6 điểm 3D canonical, PERCLOS cửa sổ trượt 30 s **cân theo timestamp** (H6 — không đếm frame); calibration baseline mắt-mở theo từng người khi khởi động (H5).
5. FSM debounce + hysteresis map tín hiệu → state `{OK, ATTENTION, WARNING, CRITICAL, FAULT}`; **một** bảng ngưỡng duy nhất (H8) + luật de-escalation có hysteresis.
6. `dmsd` ghi frame CAN 8 byte (`0x18FFD010`, EFF) ở **10 Hz + ngay khi chuyển state**; MCP2515 serialize ra bus; SN65HVD230 kéo H/L; can0 cấu hình `restart-ms 100` (H13 — bus-off tự hồi phục).
7. ESP32-C3 TWAI nhận, check seq counter + heartbeat timeout 1 s (có **grace period 5 s sau boot**, H14), điều khiển còi + đèn; fail-safe phần cứng **beep chậm 3 tiếng** khi dmsd chết (không phụ thuộc CAN).

---

## 4. Bảng interface (chốt cứng — Phase 2 implement theo đúng chữ ký này)

KHÔNG được đổi tên struct/class, KHÔNG được đổi tham số:

```cpp
struct Frame { int64_t ts_us; int width, height; const uint8_t* y; const uint8_t* u;
               const uint8_t* v; int y_stride, uv_stride; };
class IFrameSource { public: virtual ~IFrameSource() = default;
  virtual bool Open() = 0;
  virtual bool NextFrame(Frame* out) = 0;   // drop-late: luôn trả frame mới nhất
  virtual void Close() = 0; };
class ICanSink { public: virtual ~ICanSink() = default;
  virtual bool Open() = 0;
  virtual bool Send(uint32_t id, const uint8_t payload[8]) = 0;
  virtual void Close() = 0; };
class IInferenceEngine { public: virtual ~IInferenceEngine() = default;
  virtual bool Load(const std::string& model_path, int num_threads) = 0;
  virtual bool Invoke(const float* input, size_t in_len, float* output, size_t out_len) = 0; };
```

| Interface | Production | Test trên host |
|---|---|---|
| `IFrameSource` | Camera2 NDK (`ACameraDevice`, YUV_420_888) | Đọc file / sinh frame tổng hợp |
| `ICanSink` | SocketCAN `can0` | Recorder in-memory **và** `vcan0` thật trên host (`modprobe vcan`) |
| `IInferenceEngine` | TFLite aarch64 + XNNPACK | Cùng file `.tflite` chạy trên x86 host |

Nguyên tắc nền tảng (handoff mục 6): toàn bộ C++ pipeline phải build và test được trên máy host Linux, không cần RPi4, không cần cây AOSP — nhờ vậy Phase 2 đạt độ phủ test cao trước khi chạm phần cứng. CAN layout 8 byte (`0x18FFD010`, EFF) là hợp đồng dùng chung Phase 2 và Phase 4.

---

## 5. Bảng ngân sách độ trễ

> **Chưa đo — gate ban đầu 12 FPS.** Các con số dưới đây là mục tiêu thiết kế, chưa có số đo thật.

| # | Stage | Implementation | Target cost |
|---|-------|----------------|-------------|
| 1 | Capture | Camera2 NDK (`ACameraDevice`, YUV_420_888, 640×480, 4 buffers, drop-late) | ≤ 5 ms |
| 2 | Color convert & scale | `libyuv` (NEON): YUV→RGB + letterbox 192×192 | ≤ 4 ms |
| 3 | Detect | **BlazeFace** (QĐ-2), 4 threads — chỉ chạy **mỗi 5 frame** hoặc khi mất track | ≤ 30 ms, amortized ≤ 6 ms |
| 4 | Landmarks | Face mesh **FP32** trên tracked crop, mỗi frame | ≤ 50 ms |
| 5 | Heuristics | EAR/MAR, `cv::solvePnP` trên 6 điểm canonical, PERCLOS theo timestamp | ≤ 1 ms |
| 6 | FSM + CAN TX | Debounced state machine, raw `write()` tới can0 | ≤ 1 ms (8 byte @500 kbps ≈ 0,25 ms) |
| | **Tổng mỗi frame** | | **≤ 67 ms ⇒ 11–15 FPS** |

Ghi chú bắt buộc (handoff mục 4):

- **H1:** tổng các stage cộng ra **67 ms ⇒ 11–15 FPS**, mâu thuẫn với gate "≥15 FPS" và exec summary "15–25 FPS" của plan gốc. → Gate ban đầu đặt ở **12 FPS**; đo thật ở M3 rồi mới nâng gate. KHÔNG tuyên bố FPS trước khi có benchmark.
- **H2:** Cortex-A72 là **ARMv8.0-A** — không có SDOT/UDOT, không có FP16 arithmetic. Tuyên bố "INT8 nhanh 2–4×" là vô căn cứ. → **Bắt buộc benchmark FP32/XNNPACK làm baseline trước**; không giả định INT8 nhanh hơn.
- **H4:** INT8 làm hỏng EAR (tỉ số khoảng cách vài pixel) → mesh giữ FP32, chỉ lượng tử hoá 2 head phụ (eye-state, yawn).
