# Driver Monitoring System (DMS)

## Mục tiêu

Hệ thống giám sát tài xế chạy trên **Raspberry Pi 4 + AOSP 15 Automotive**: camera phát hiện buồn ngủ
(EAR, MAR, PERCLOS, head-pose), daemon native `dmsd` tính toán và mã hoá trạng thái, gửi qua CAN
500 kbps tới **ESP32-C3** để kích hoạt còi và đèn cảnh báo. Toàn bộ pipeline C++ build và test được
trên máy host Linux mà không cần RPi4 hay cây AOSP — platform nằm sau interface
(`IFrameSource`, `ICanSink`, `IInferenceEngine`).

## Sơ đồ khối

```text
+-------------+     +----------------------------------+     +-------------+
|   Camera    | --> |            RPi4 (AOSP 15 Auto)   | --> |   ESP32-C3  |
| (USB/CSI,   |     |  Camera2 NDK -> IFrameSource     |     |  TWAI RX    |
|  RGB v1)    |     |  BlazeFace -> mesh FP32          |     |  grace      |
+-------------+     |  EAR/MAR/PERCLOS/head-pose + FSM |     |  watchdog   |
                    |  dmsd (system daemon)            |     |  còi + đèn  |
                    |  VHAL: DRIVER_DROWSINESS_        |     +-------------+
                    |        ATTENTION_STATE (289411098)|
                    |  CAN 500 kbps -> MCP2515 (SPI)   |
                    +----------------------------------+
                                  ^               ^
                        ICanSink (SocketCAN can0) |
                                  |               |
                          vcan0 (host test)   CAN bus
```

## Quickstart (host build + test)

C++ trên host — không cần phần cứng:

```bash
cmake -S native -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Python ML package:

```bash
cd ml
pip install -e ".[dev]"
pytest -v --cov=dms_ml --cov-report=term-missing
```

CAN ảo cho integration test trên host:

```bash
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan
sudo ip link set up vcan0
```

## Trạng thái các phase

| Phase | Nội dung | Trạng thái |
|---|---|---|
| 0 — Scaffold | source tree, CLAUDE.md, README, host build | 🟡 Đang thực hiện (Task 0.1) |
| 0 — Tài liệu kiến trúc | system-architecture, sequence diagrams, ADR | ⚪ Chưa bắt đầu |
| 0 — Project skill | `.claude/skills/aosp-rpi4-car` | ⚪ Chưa bắt đầu |
| 1 — ML pipeline | dataset manifest, eye-state, yawn, export INT8, notebook Kaggle P100 | ⚪ Chưa bắt đầu |
| 2 — Native pipeline C++ | core types, crop, TFLite wrapper, EAR/MAR, PERCLOS, FSM, CAN encode, vcan0 test | ⚪ Chưa bắt đầu |
| 3 — Tích hợp AOSP | kernel CAN/Kleaf, overlay DT, Android.bp, init .rc, sepolicy, VHAL, flash | ⚪ Chưa bắt đầu |
| 4 — Firmware ESP32-C3 | TWAI RX, watchdog grace, cảnh báo, hardware-in-the-loop | ⚪ Chưa bắt đầu |
| 5 — Đo đạc và đóng gói | benchmark độ trễ, soak test nhiệt, vá plan gốc | ⚪ Chưa bắt đầu |

## Limitations

- **v1 là RGB-only, không hoạt động trong tối** — BOM không có camera NoIR lẫn đèn 850 nm; MRL Eye
  là dataset ảnh IR nên chỉ dùng làm dataset phụ (domain gap), không phải nguồn chính.
- **SELinux đang permissive** — board boot với `androidboot.selinux=permissive`; policy thật chỉ
  được hoàn thiện ở Phase 3, chưa đạt mức enforcing của sản phẩm thương mại.
- **`dmsd` chạy ở system partition thay vì vendor** nên chưa đúng chuẩn sản phẩm thương mại —
  quyết định có chủ đích (QĐ-1): vendor process dùng vndbinder không với tới được `cameraserver`
  và `libcamera2ndk` không `vendor_available`. Chuẩn đúng sẽ là vendor + EVS, bị lùi lại.

## Tài liệu

- Plan thực thi: `docs/superpowers/plans/2026-08-31-dms-implementation.md`
- Handoff ngữ cảnh (đọc trước khi làm việc): `docs/superpowers/handoff/2026-08-31-dms-context-handoff.md`
- Bản kế hoạch thiết kế gốc: `DMS_Project_Plan.md`
