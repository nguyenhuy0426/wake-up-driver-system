# Driver Monitoring System (DMS)

## Goal

A driver monitoring system running on a **Raspberry Pi 4 with AOSP 15 Automotive**. A camera detects
drowsiness (EAR, MAR, PERCLOS, head pose); the native daemon `dmsd` computes and encodes the state and
sends it over CAN at 500 kbps to an **ESP32-C3**, which drives a buzzer and a warning light. The whole
C++ pipeline builds and tests on a Linux host without an RPi4 or an AOSP tree, because every platform
dependency sits behind an interface (`IFrameSource`, `ICanSink`, `IInferenceEngine`).

## Highlights

- **Android Automotive integration:** the native C++17 daemon `dmsd` runs as a system service in AOSP 15
  (`aosp_rpi4_car`) with its own `Android.bp` module, init `.rc` file and SELinux policy, and publishes the
  standard VHAL property `DRIVER_DROWSINESS_ATTENTION_STATE`.
- **Kernel and board bring-up:** CAN support added to the Raspberry Pi 4 kernel build (Kleaf defconfig fragment
  with `CONFIG_CAN*` and `CONFIG_CAN_MCP251X`) and the `mcp2515-can0` device-tree overlay.
  [ADR-0004](docs/architecture/adr/0004-mcp2515-module-8mhz-tja1050.md) records a silent fault: declaring
  16 MHz for an 8 MHz MCP2515 module halves the bus to 250 kbps while `can0` still reports UP.
- **CAN protocol:** 8-byte frame on extended ID `0x18FFD010` protected by CRC-8 (SAE J1850); SocketCAN sender on
  the Pi; ESP32-C3 TWAI receiver that filters in hardware, validates each frame and uses a watchdog grace timer
  before it sounds the alarm.
- **Testable without hardware:** camera, CAN and inference sit behind `IFrameSource`, `ICanSink` and
  `IInferenceEngine`, so the whole pipeline builds and runs on a Linux host, with `vcan0` for CAN tests.

## Verification status (checked 2026-12-11)

| Check | Result |
|---|---|
| Host C++ tests (`ctest`, GoogleTest, built with ASan + UBSan, `-Wall -Wextra -Wpedantic`) | 227 tests: 224 passed, 3 skipped (they need a `vcan0` interface), 0 failed |
| ESP32-C3 firmware logic (`make -C firmware/esp32c3/test run`, on host) | 128 checks, 0 failures |
| ML package (`pytest`, branch coverage gate 80%) | 98 passed, coverage 95% |
| Real pipeline + real models on a PC ([host evaluation](docs/evaluation/host-model-eval.md)) | 147 RPi4 camera frames: face and mesh 100%, 0 false closures, 0 missed closures; 30,000-frame soak with flat memory |
| CAN between the Pi and the ESP32-C3 on real hardware | Not yet: the bench MCP2515 does not answer on SPI (see Limitations) |
| End-to-end latency and frame rate on the Pi | Not formally benchmarked yet |

The host evaluation found that the old closed-eye threshold (0.8 x open-eye EAR) counted a glance
down at the dashboard as a closure on 12% of open-eye frames; it is now 0.65 x baseline with a
regression test. See [docs/evaluation/host-model-eval.md](docs/evaluation/host-model-eval.md).

Author: Nguyen Nhat Huy (personal project, 08/2026 - 10/2026).

## Block diagram

```text
+-------------+     +----------------------------------+     +-------------+
|   Camera    | --> |            RPi4 (AOSP 15 Auto)   | --> |   ESP32-C3  |
| (USB/CSI,   |     |  Camera2 NDK -> IFrameSource     |     |  TWAI RX    |
|  RGB v1)    |     |  BlazeFace -> mesh FP32          |     |  grace      |
+-------------+     |  EAR/MAR/PERCLOS/head-pose + FSM |     |  watchdog   |
                    |  dmsd (system daemon)            |     |  buzzer +   |
                    |  VHAL: DRIVER_DROWSINESS_        |     |  light      |
                    |        ATTENTION_STATE (289411098)|    +-------------+
                    |  CAN 500 kbps -> MCP2515 (SPI)   |
                    +----------------------------------+
                                  ^               ^
                        ICanSink (SocketCAN can0) |
                                  |               |
                          vcan0 (host test)   CAN bus
```

## Quickstart (host build + test)

C++ on the host, no hardware needed:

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

Virtual CAN for host integration tests:

```bash
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan
sudo ip link set up vcan0
```

## In-vehicle app (DmsMonitor)

`DmsMonitor` (`aosp/device/brcm/rpi4/dms/app`) is the head-unit app. It is written for everyday users:
plain wording, with technical detail folded away.

- **Home screen:** a driver card (alertness ring, camera and buzzer status chips), a now-playing card,
  and a large map with place search and turn-by-turn directions.
- **Driver tab:** live camera preview, alertness ring, PERCLOS bar, and a collapsible technical panel.
  Values that are not fresh are shown as unknown, never as zero.
- **Drowsiness alert:** a red banner with a "find a rest stop" shortcut appears on every tab.
- **Apps tab:** launcher grid with shortcuts to music, video, phone, messages and settings.
- **Assistant tab:** chat assistant (requires an API key set in Settings).
- **Settings tab:** Bluetooth and Wi-Fi shortcuts, autostart, connection checks, and a replayable intro.
- **Map:** Leaflet with Esri tiles, Photon place search and OSRM routing; none needs an API key, but all
  need Internet access. The Pi has no GPS yet, so navigation runs in **simulation mode**; long-press the
  map to set the vehicle position.
- **Media:** the now-playing card controls any app that publishes a media session. Install **NewPipe** for
  YouTube and **Aurora Store** for Spotify. The official YouTube app does not run because AOSP has no Google
  Play Services (it exits with `ConnectionResult=9`). In Aurora, choose *Spoof manager -> Pixel 9a* and sign
  in as Anonymous; otherwise Google answers "App not supported" for an automotive device.

Tests:

```bash
node --test aosp/device/brcm/rpi4/dms/app/tests/nav.test.js   # navigation logic
aosp/device/brcm/rpi4/dms/app/tests/run-java-tests.sh         # DriverStatus
```

## Audio

The audio HAL (`device/brcm/rpi4/audio/primary/PrimaryMixer.cpp`) selects the output from the property
`persist.vendor.audio.device`: `jack`, `hdmi0`, `hdmi1` or `dac`. This build uses **`hdmi1`** (the second
HDMI port, `vc4-hdmi-1`) because the speakers are built into the touchscreen. It can be changed live on the
Pi without rebuilding:

```bash
adb shell setprop persist.vendor.audio.device hdmi1
adb shell stop vendor.audio-rpi; adb shell start vendor.audio-rpi
adb shell cat /proc/asound/card2/pcm0p/sub0/status   # RUNNING while audio plays
```

The image default is set in `device/brcm/rpi4/vendor.prop`.

## Wiring

Pin tables for RPi4 <-> MCP2515 <-> ESP32-C3, the buzzer, the light, power and cooling:
[`docs/hardware/wiring.md`](docs/hardware/wiring.md).

## Limitations

- **v1 is RGB-only and does not work in the dark** - the BOM has neither a NoIR camera nor 850 nm
  illumination; the MRL Eye dataset is IR imagery, so it is only a secondary dataset (domain gap).
- **SELinux is permissive** - the board boots with `androidboot.selinux=permissive`; the real policy is
  not yet at the enforcing level of a commercial product.
- **`dmsd` runs on the system partition instead of vendor**, so it is not yet to commercial-product
  standard - a deliberate decision (QD-1): vendor processes use vndbinder and cannot reach `cameraserver`,
  and `libcamera2ndk` is not `vendor_available`. The correct end state is vendor + EVS, postponed.
- **No `can0` on the bench setup yet** - the MCP2515 does not answer on SPI (`didn't enter in conf mode`,
  error -110). This is a wiring or power fault, not software; the "Buzzer not connected" chip shows until
  it is fixed.
- **No GPS**, so navigation is simulated. The Pi reaches ~84 C without a heatsink and fan.
- **`dmsd` must keep ~15 fps** - do not run continuous map animation (it was measured dropping to 4-5 fps).

## Documentation

- Host model evaluation (real pipeline + LiteRT, no Pi): `docs/evaluation/host-model-eval.md`
- Hardware wiring: `docs/hardware/wiring.md`
- Original design plan: `DMS_Project_Plan.md`
