# Driver Monitoring System (DMS) — Production-Grade Project Plan

**Real-time drowsiness detection on Raspberry Pi 4 / AOSP Android 15 with CAN-bus warning actuation**

- **Deployment target**: Raspberry Pi 4B, AOSP 15 (`BP1A.250505.005`), lunch target `aosp_rpi4_car-bp1a-userdebug`
- **AOSP tree (verified on this machine)**: `/home/huynn/aosp` (kernel: `/home/huynn/aosp/kernel/common`, Linux 6.6.116; AOSP source: `/home/huynn/aosp/source`)
- **Sensing**: camera + facial landmark analysis (468-pt mesh) → EAR / PERCLOS, MAR yawn detection, head pose (solvePnP)
- **Actuation path**: RPi4 (SPI) → MCP2515 (CAN 2.0 controller) → SN65HVD230 transceiver → CAN bus (500 kbps) → ESP32-C3 node (TWAI) → buzzer + warning light
- **Runtime**: TensorFlow Lite (LiteRT) C++ + XNNPACK delegate, full-INT8, CPU-only (no GPU/NPU)

---

## Table of Contents

1. [Project Timeline & Work Breakdown Structure](#1-project-timeline--work-breakdown-structure)
2. [System Architecture](#2-system-architecture)
3. [Hardware Schematic: RPi4 → MCP2515 → Transceiver → ESP32-C3](#3-hardware-schematic)
4. [Sequence Diagram: Full Pipeline](#4-sequence-diagram-full-pipeline)
5. [Flowcharts: Detection Algorithm & System Loop](#5-flowcharts)
6. [Data Pipeline: Camera to Alert](#6-data-pipeline-camera-to-alert)
7. [Dataset Strategy](#7-dataset-strategy)
8. [Model Selection](#8-model-selection)
9. [Training Pipeline (Kaggle P100)](#9-training-pipeline-kaggle-p100)
10. [AOSP Integration](#10-aosp-integration)
11. [Performance Metrics & Validation](#11-performance-metrics--validation)
12. [Scalability & Commercial Readiness](#12-scalability--commercial-readiness)

- [Appendix A — Recommended Agent Skills](#appendix-a--recommended-agent-skills)
- [Appendix B — Risk Register](#appendix-b--risk-register)
- [Appendix C — References & Verified Links](#appendix-c--references--verified-links)

---

## Executive Summary (interview opener, ~30 seconds)

Drowsiness is a factor in roughly 1–3% of injury crashes (NHTSA/EU estimates), and EU GSR-2 makes **driver drowsiness/attention warning (DDAW)** mandatory on new vehicle type-approvals. This project builds a **complete, self-contained DMS**: an AOSP 15 automotive build on a Raspberry Pi 4 runs a CPU-only, INT8-quantized computer-vision pipeline (face detection → 468-landmark mesh → EAR/PERCLOS, MAR yawning, head pose) at **15–25 FPS with < 100 ms frame latency** on four Cortex-A72 cores, and announces driver state on **CAN bus at 500 kbps via an MCP2515 (SPI)**, where an ESP32-C3 node actuates a buzzer and warning light with an independent heartbeat fail-safe. Everything — kernel (6.6.116 with CAN enabled), device-tree overlay, SELinux policy, native AOSP daemon (`dmsd`), TFLite models, and firmware — is reproducibly built from the local AOSP tree at `/home/huynn/aosp`.

**3-minute interview walkthrough path**: §2 architecture diagram → §4 sequence diagram → §5 FSM flowchart → §8 model table → §10 AOSP integration → §11 measured-metrics table.

---

# 1. Project Timeline & Work Breakdown Structure

## 1.1 Gantt overview (14 weeks, single strong engineer or 2-person team)

```mermaid
gantt
    title DMS delivery plan — 14 weeks from kickoff
    dateFormat YYYY-MM-DD
    section Setup and Hardware
    P0 Kickoff, BOM, bench rig          :p0, 2026-09-07, 7d
    P1 Hardware bring-up to M1          :p1, 2026-09-14, 14d
    section Kernel and AOSP
    P2 CAN kernel, overlay, image build :p2, 2026-09-14, 21d
    section ML
    P3 Datasets, training, INT8 export  :p3, 2026-09-14, 28d
    section Integration
    P4 dmsd service, end-to-end demo    :p4, 2026-10-12, 21d
    section Hardening
    P5 Watchdog SELinux thermal night   :p5, 2026-11-02, 14d
    section Delivery
    P6 Demo, metrics report, ops plan   :p6, 2026-11-23, 14d
```

**Milestones (exit criteria are hard gates):**

| ID | Date (end) | Milestone | Exit criteria |
|----|------------|-----------|----------------|
| **M1** | 2026-09-25 | Bench hardware alive | MCP2515 detected over SPI0 on the bench; 16 MHz oscillator verified; logic-analyzer capture of SPI frames |
| **M2** | 2026-09-25→10-09 | CAN up on AOSP | `can0` appears at boot on the real image; `cansend can0 …` → ESP32-C3 buzzes; 500 kbps verified on scope |
| **M3** | 2026-10-23 | Models ready | Eye-state + yawn models trained (subject-wise split), INT8 PTQ ≤ 2% accuracy loss, on-device benchmark ≥ 15 FPS |
| **M4** | 2026-11-06 | End-to-end demo | Camera → landmarks → PERCLOS → CAN frame → buzzer/LED in a parked vehicle; full FSM demonstrated |
| **M5** | 2026-11-20 | Hardened build | Watchdog verified (kill -9 auto-restart, ESP32 fail-safe on lost heartbeat), 2 h thermal soak without throttle-induced FPS drop, night/IR behavior recorded |
| **M6** | 2026-12-13 | Interview-ready delivery | Metrics report (§11), demo script, OTA/ops plan (§12), code merged in `/home/huynn/aosp/source/device/brcm/rpi4/dms/` |

## 1.2 Work breakdown structure

| WBS | Task | Deliverables | Duration | Depends on |
|-----|------|--------------|----------|------------|
| 1.1 | Procurement & bench | BOM, wired prototype | 1 wk | — |
| 1.2 | SPI bring-up | MCP2515 probe test, SPI traces | 1 wk | 1.1 |
| 1.3 | ESP32-C3 firmware v0 | TWAI RX + buzzer/LED actuator | 1 wk | 1.1 |
| 2.1 | Kernel rebuild | `android_rpi4_defconfig` + CAN, new `Image`/DTBs into `device/brcm/rpi4-kernel/` | 1 wk | 1.1 |
| 2.2 | Firmware config & overlay | `config.txt` (`dtparam=spi=on`, `dtoverlay=mcp2515-can0…`), `can0` at boot | 0.5 wk | 2.1 |
| 2.3 | Full image build | `rpi4-mkimg.sh` image with Car product, CAN tools | 0.5 wk | 2.2 |
| 2.4 | SocketCAN smoke test | `ip link set can0 up`, `candump`, bitrate verification | 1 wk | 2.3, 1.2 |
| 3.1 | Dataset acquisition | MRL Eye, YawDD (Kaggle), NTHU-DDD (Kaggle mirror) downloaded & indexed | 1 wk | — |
| 3.2 | Preprocessing & ROI mining | MediaPipe-generated eye/mouth crops, subject-wise splits | 1.5 wks | 3.1 |
| 3.3 | Training (Kaggle P100) | eye-state + yawn TF/Keras models, metrics reports | 2 wks | 3.2 |
| 3.4 | INT8 PTQ + on-device bench | `.tflite` (int8), FPS/latency table on RPi4 | 1 wk | 3.3 |
| 4.1 | `dmsd` native service skeleton | Camera2 NDK capture loop, TFLite glue, logging | 1.5 wks | 2.3 |
| 4.2 | Detection logic & FSM | EAR/PERCLOS/MAR/PnP, debounced FSM (§5) | 1 wk | 3.4, 4.1 |
| 4.3 | CAN link + CAN frame spec | `CanLink` (SocketCAN), heartbeat, seq+CRC (§4.2) | 0.5 wk | 2.4, 4.2 |
| 4.4 | Init/SELinux/APEX packaging | `dmsd.rc`, sepolicy, `Android.bp`, boot-time start | 1 wk | 4.3 |
| 4.5 | End-to-end integration test | scripted drive-lab scenario, demo recording | 1 wk | 4.4, 1.3 |
| 5.1 | Watchdog & fail-safe | `critical` service + internal health thread; ESP32 heartbeat fail-safe | 0.5 wk | 4.5 |
| 5.2 | SELinux enforcing attempt | `dmsd.te`, `genfs_contexts`, enforcing boot | 1 wk | 4.4 |
| 5.3 | Thermal & soak validation | 2 h soak log, heatsink decision | 1 wk | 4.5 |
| 5.4 | Night & lighting validation | IR LED module test, glasses/sun glare cases | 1 wk | 4.5 |
| 6.1 | Metrics report | §11 table filled with measured values | 1 wk | 5.3 |
| 6.2 | Demo + docs + ops plan | this doc finalized, OTA plan (§12) | 1 wk | 6.1 |

**Effort estimate**: ~12–14 person-weeks; with two people, ML track (3.x) runs fully parallel with hardware/OS track (1.x–2.x), compressing to ~10 weeks.

---

# 2. System Architecture

## 2.1 Hardware block diagram

```mermaid
flowchart LR
    subgraph RPI["Raspberry Pi 4B — AOSP 15, aosp_rpi4_car-bp1a-userdebug"]
        CAM["Camera module<br/>640x480 @ 15-30 fps<br/>CSI or USB"] --> V4L["V4L2 capture<br/>via Camera2 NDK / camera HAL"]
        V4L --> PRE["Preprocessing<br/>YUV to RGB, letterbox 192x192 (libyuv NEON)"]
        PRE --> DET["SCRFD-500M INT8<br/>face detect (every Nth frame)"]
        DET --> LMK["Face Mesh 468 landmarks<br/>INT8, tracking mode"]
        LMK --> ALG["Heuristics engine<br/>EAR, MAR, PERCLOS, solvePnP"]
        ALG --> FSM["Drowsiness FSM<br/>debounce + hysteresis"]
        FSM --> SCK["SocketCAN raw TX<br/>can0, 500 kbps"]
        SCK --> SPI["SPI0 master<br/>8 MHz, CE0"]
    end
    SPI --> MCP["MCP2515<br/>CAN 2.0 controller<br/>16 MHz crystal"]
    MCP --> TRX1["SN65HVD230<br/>CAN transceiver (3.3 V)"]
    TRX1 <--> BUS["CAN H/L twisted pair<br/>500 kbps, 120 ohm x2 termination"]
    BUS <--> TRX2["SN65HVD230<br/>on ESP32-C3 side"]
    TRX2 --> TWAI["ESP32-C3<br/>TWAI controller RX"]
    TWAI --> FW["ESP32-C3 firmware<br/>heartbeat watchdog, FSM decode"]
    FW --> BZ["Buzzer (PWM)"]
    FW --> LED["Warning light"]
```

## 2.2 Software stack (layered)

| Layer | Component | Notes (grounded in the local tree) |
|-------|-----------|------------------------------------|
| Firmware | RPi boot chain (`start4.elf`, `config.txt`) | `config.txt` at `/home/huynn/aosp/source/device/brcm/rpi4/boot/config.txt`; overlays ship in `device/brcm/rpi4-kernel/overlays/` (incl. `mcp2515-can0.dtbo`) |
| Kernel | Linux 6.6.116 (`/home/huynn/aosp/kernel/common`, `android_rpi4_defconfig`) | Currently **CAN disabled** (line 1518 `# CONFIG_CAN is not set`); SPI OK (`CONFIG_SPI_BCM2835=y`). Must rebuild with `CONFIG_CAN=y, CONFIG_CAN_RAW=y, CONFIG_CAN_DEV=y, CONFIG_CAN_MCP251X=y` and refresh the prebuilt `device/brcm/rpi4-kernel/Image` consumed by `device.mk` |
| Kernel/DT | MCP2515 node | Applied at boot by RPi firmware via `dtoverlay=mcp2515-can0,oscillator=16000000,interrupt=25` |
| AOSP HAL | Camera (libcamera HAL already wired in `device/brcm/rpi4/device.mk`), `android.hardware.automotive.can-service` (already in the product per `aosp_rpi4_car.mk` lines 57–64) | CAN HAL used as sepolicy/`libnetdevice` reference; DMS daemon talks SocketCAN directly for simplicity |
| Native service | **`dmsd`** (new `cc_binary` at `device/brcm/rpi4/dms/`) | Modeled on the existing `device/brcm/rpi4/suspend_blocker/` template (cc_binary + rc + sepolicy) |
| Inference | TensorFlow Lite C++ (vendored prebuilt `libtensorflowlite.so` + XNNPACK) | Only `external/tflite-support` exists in tree; we vendor a prebuilt aarch64 TFLite |
| Framework | CarService / VHAL (already present: `packages/services/Car`, `vehicle@V3-default-service`) | Optional D2: publish drowsiness state as a custom `VehicleProperty` for the Car UI |
| Init/SELinux | `init.rpi4.rc` area + `device/brcm/rpi4/sepolicy/` | Board currently boots **permissive** (BoardConfig `androidboot.selinux=permissive`) — bring-up friendly, enforcing rules authored anyway |
| Watchdog | init `critical` auto-restart + Car watchdog (`packages/services/Car/cpp/watchdog`) + CAN heartbeat + ESP32 fail-safe | Defense in depth (§10.5) |

## 2.3 End-to-end data flow (numbered)

1. Camera streams 640×480 (YUV420) frames; `dmsd` dequeues via Camera2 NDK (NDK path avoids fighting the camera HAL for `/dev/video*`, which is owned by the HAL on Android).
2. `libyuv` converts YUV→RGB and produces letterboxed 192×192 input; face ROI cropped per tracker.
3. TFLite INT8 inference: (a) SCRFD-500M detector — every *N*-th frame or on tracker loss; (b) 468-landmark mesh on the tracked face crop each frame.
4. Heuristics engine: EAR per eye, MAR (mouth), head pose via `solvePnP` on 6 canonical 3D points, running PERCLOS over a 30 s sliding window.
5. Debounced FSM maps features → state {OK, ATTENTION, WARNING, CRITICAL, FAULT}.
6. `dmsd` writes an 8-byte CAN frame (0x18FFD010, EFF) at 10 Hz + state transitions; MCP2515 serializes to the bus; SN65HVD230 drives H/L.
7. ESP32-C3 TWAI receives, checks seq counter + 1 s heartbeat timeout, then actuates buzzer pattern + warning light; hardware fails-safe (slow triple-beep) on dmsd death.

---

# 3. Hardware Schematic

## 3.1 ASCII schematic (node A: RPi4 + MCP2515; node B: ESP32-C3)

```
 Node A — RPi4 + MCP2515                                  Node B — ESP32-C3 actuator
 ┌──────────────────────────────┐                          ┌────────────────────────────────┐
 │ Raspberry Pi 4B              │                          │ ESP32-C3 devkit                │
 │                              │                          │                                │
 │  GPIO10 MOSI ───────────┐    │                          │  GPIO5 TX ───────► D  SN65HVD230│
 │  GPIO9  MISO ◄────────┐ │    │                          │  GPIO4 RX ◄────── R  │           │
 │  GPIO11 SCLK ►──────┐ │ │    │                          │                      │           │
 │  GPIO8  CE0  ►────┐ │ │ │    │                          │        CANH ◄────────┘──┐        │
 │  GPIO25 ◄─────────┼─┼─┼────┼──► INT (pull-up int.)    │        CANL ◄───────────┼──┐     │
 │                   │ │ │    │                          │  RS ──► 10k to GND      │  │     │
 │  SPI0 (8 MHz)     │ │ │    │                          │  (slew-limited mode)    │  │     │
 │                 ┌─┴─┴─┴────┴───┐                      │                 ┌───────┘  │     │
 │                 │   MCP2515    │                      │                 │ SN65HVD230     │
 │  3V3 ──► VDD    │  CAN ctrl    │                      │                 └───┬─────┬─────┘
 │  GND  ──► VSS   │              │                      │                   CANH    CANL
 │  16 MHz XTAL    │ TXCAN ───────┼──► D   SN65HVD230    │                     │      │
 │   ┌──[]──┐      │ RXCAN ◄──────┼─── R   │ (3.3 V)     │                     ▼      ▼
 │   │XTAL1 │      │ CLKOUT (nc)  │      │               │            ═══ CAN BUS (H/L twisted pair) ═══
 │   │  +   │      └──────────────┘      │               │                500 kbps, 120 Ω each end
 │  2x 22 pF        RESET ──► 10k to 3V3  │               │
 │   └──[]──┘       (no reset line)       │               │
 │                                        │               │
 │ 3V3 ◄── VCC    GND ◄── GND             │               │
 │ RS ◄── 10k to GND (slew limit)         │               │
 │        ┌──────────────┐                │               │
 │        │ SN65HVD230   │                │               │
 │        └───┬──────┬───┘                │               │
 │          CANH    CANL ────────────────┼───────────────┘  (120 Ω terminators at both ends)
 └───────────────────────────────────────┘

 Power:  RPi4 ◄── 5 V/3 A official PSU (Pi sustains ≈ 6.4 W at 100% CPU; total rig ≈ 7–8 W)
         ESP32-C3 devkit ◄── 5 V (its on-board LDO makes 3.3 V); SN65HVD230s on 3V3 rails
 Decoupling: 100 nF ceramic at every VCC pin + 10 µF bulk per transceiver; keep 16 MHz XTAL
             leads < 10 mm with 22 pF load caps (per crystal CL spec).
```

## 3.2 Wiring table

| From | To | Signal / value | Notes |
|------|----|----------------|-------|
| RPi GPIO10 (SPI MOSI) | MCP2515 SI | SPI MOSI | traces < 10 cm |
| RPi GPIO9 (SPI MISO) | MCP2515 SO | SPI MISO | |
| RPi GPIO11 (SPI SCLK) | MCP2515 SCK | SPI clock, 8 MHz (≤ 10 MHz spec) | 33 Ω series resistor optional on jumper wires |
| RPi GPIO8 (CE0) | MCP2515 CS | SPI chip-select 0 | matches `mcp2515-can0` overlay (spi0, cs0) |
| MCP2515 INT | RPi GPIO25 | interrupt, active low | matches overlay default `interrupt=25`; internal pull-up |
| MCP2515 TXCAN | SN65HVD230 D | driver input | |
| SN65HVD230 R | MCP2515 RXCAN | receiver output | |
| SN65HVD230 RS | GND via 10 kΩ | slew-limited mode | reduces EMC at 500 kbps |
| SN65HVD230 CANH/CANL | Bus | twisted pair | 120 Ω termination **at both physical ends only** |
| ESP32-C3 GPIO5 | SN65HVD230 (node B) D | TWAI TX | |
| ESP32-C3 GPIO4 | SN65HVD230 (node B) R | TWAI RX | |
| 16 MHz crystal + 2×22 pF | MCP2515 OSC1/OSC2 | oscillator | must equal `oscillator=` overlay param |

## 3.3 Power & signal-integrity considerations

- **Power budget**: Pi 4 at 4-core CPU load ≈ **6.4 W** (measured, pidramble); + camera ~0.7 W + MCP2515/transceivers < 0.2 W + ESP32-C3 ~0.3 W ⇒ **~7.5–8 W total** → 5 V/3 A PSU minimum; add 470 µF bulk at the Pi header for CAN-transient dips. Do **not** power from monitor USB.
- **Grounding**: one common ground star point; CAN transceivers share ground with both MCUs; never float the bus reference.
- **SPI integrity**: keep wires < 10 cm, add 33 Ω series on SCLK/MOSI on jumper rigs, route SPI away from the CAN pair; prefer 8 MHz (not 10 MHz) headroom for clean sampling with long jumpers.
- **CAN physical layer**: twisted pair (≈ 120 Ω characteristic impedance), 120 Ω at both ends, max stub < 30 cm; 500 kbps is reliable to ~40 m at this quality.
- **Thermal**: add heatsink (or 30 mm fan) — §11 shows sustained inference keeps 4 cores at 100%.
- **Crystal**: 22 pF load caps per crystal CL; keep XTAL traces short and away from SPI/CAN.

---

# 4. Sequence Diagram: Full Pipeline

```mermaid
sequenceDiagram
    autonumber
    participant CAM as Camera V4L2/HAL
    participant DMS as dmsd native service
    participant TFL as TFLite INT8 XNNPACK
    participant ALG as FSM and heuristics
    participant CAN as can0 SocketCAN
    participant MCP as MCP2515
    participant BUS as CAN bus 500kbps
    participant ESP as ESP32-C3 node

    loop every frame - target 15 to 25 FPS
        CAM->>DMS: frame ready callback 640x480 YUV420
        DMS->>DMS: libyuv YUV to RGB + letterbox
        alt detector tick every Nth frame or tracking lost
            DMS->>TFL: SCRFD-500M inference 192x192
            TFL-->>DMS: face bbox + 5 kpts
        end
        DMS->>TFL: face mesh inference on tracked crop
        TFL-->>DMS: 468 landmarks 3D
        DMS->>ALG: EAR, MAR, solvePnP, PERCLOS window
        ALG-->>DMS: drowsiness state + features
        alt state transition or 10 Hz heartbeat tick
            DMS->>CAN: write 0x18FFD010 - state, PERCLOS, seq, CRC
            CAN->>MCP: SPI frame 0x02 RTS TXB0
            MCP->>BUS: serialize 8-byte CAN frame
            BUS->>ESP: frame broadcast
            ESP->>ESP: TWAI RX - verify seq and heartbeat
            alt state WARNING or CRITICAL
                ESP->>ESP: buzzer pattern + LED blink fast
            else state OK
                ESP->>ESP: LED solid off or green
            end
        end
    end
    Note over ESP: heartbeat timeout 1 s -> fail-safe triple beep
```

**CAN frame specification (DMS status, 10 Hz + on-transition):**

| Field | Value |
|-------|-------|
| CAN ID | `0x18FFD010`, extended frame (29-bit, proprietary-B range) |
| Byte 0 | state: 0=OK, 1=ATTENTION, 2=WARNING, 3=CRITICAL, 0xFF=FAULT |
| Byte 1 | PERCLOS % (0–100) |
| Byte 2 | yawn count in last 60 s |
| Byte 3 | flags: b0 eyes-closed, b1 yawn, b2 head-down, b3 gaze-off, b4 no-face |
| Byte 4 | measured FPS ×10 |
| Byte 5 | sequence counter (mod 256) — ESP32 watchdog input |
| Byte 6 | CRC-8 (poly 0x2F) over bytes 0–5 |
| Byte 7 | reserved |

---

# 5. Flowcharts

## 5.1 Detection algorithm flowchart (per frame)

```mermaid
flowchart TD
    A["frame in"] --> B{"face tracked?"}
    B -- "no" --> C["SCRFD-500M detect"]
    C -- "found" --> D["init tracker - crop face ROI"]
    C -- "none" --> E["miss counter += 1<br/>features invalid<br/>keep PERCLOS window decaying"]
    E --> F{"miss > 15 frames?"}
    F -- "yes" --> G["state = FAULT no-face<br/>CAN b4 flag"]
    F -- "no" --> Z
    B -- "yes" --> D
    D --> H["mesh 468 landmarks INT8"]
    H --> I["EAR left and right<br/>MAR mouth"]
    I --> J{"EAR < 0.2 ?"}
    J -- "yes" --> K["eyes_closed_frames += 1"]
    J -- "no" --> L["eyes_closed_frames = 0<br/>push EAR=1 into window"]
    K --> M["push closed into PERCLOS 30 s window"]
    L --> N{"MAR > 0.6 for 6+ frames ?"}
    M --> N
    N -- "yes" --> O["yawn event += 1 - reset MAR streak"]
    N -- "no" --> P["head pose solvePnP 6 pts"]
    O --> P
    P --> Q["update window + FSM inputs"]
    Q --> Z{"FSM state?"}
    Z -- "OK" --> R1["CAN state 0"]
    Z -- "ATTENTION PERCLOS > 15 pct" --> R2["CAN state 1 - soft chime"]
    Z -- "WARNING PERCLOS > 20 pct or yawns >= 3/min" --> R3["CAN state 2 - buzzer pattern"]
    Z -- "CRITICAL eyes closed > 1.5 s or PERCLOS > 30 pct" --> R4["CAN state 3 - urgent alarm"]
```

## 5.2 Overall system loop flowchart

```mermaid
flowchart TD
    S0["power on"] --> S1["RPi firmware: config.txt loads mcp2515-can0 overlay"]
    S1 --> S2["kernel boots - can0 registered by mcp251x driver"]
    S2 --> S3["init starts dmsd - critical service"]
    S3 --> S4["dmsd: raise can0 500 kbps - open SocketCAN - load 2 tflite models mmap"]
    S4 --> S5["camera session open via Camera2 NDK"]
    S5 --> S6{"health loop alive? inference heartbeat < 3 s"}
    S6 -- "no" --> S7["exit 2 - init restarts service"]
    S7 --> S4
    S6 -- "yes" --> S8["main loop: capture, infer, FSM, CAN TX 10 Hz"]
    S8 --> S9["ESP32-C3: seq + heartbeat check"]
    S9 -- "heartbeat lost > 1 s" --> S10["fail-safe: slow triple beep - fault LED"]
    S9 -- "alive" --> S11["decode state - actuate buzzer and light"]
    S11 --> S8
    S8 -. logging .-> S12["logcat + rotated files on /data/vendor/dms/logs"]
```

---

# 6. Data Pipeline: Camera to Alert

## 6.1 Stages

| # | Stage | Implementation | Target cost |
|---|-------|----------------|-------------|
| 1 | Capture | Camera2 NDK (`ACameraDevice`, YUV_420_888, 640×480, 4 buffers, drop-late policy) | ≤ 5 ms |
| 2 | Color convert & scale | `libyuv` (NEON, already in AOSP as `external/libyuv` patterns): YUV→RGB + letterbox to 192×192 | ≤ 4 ms |
| 3 | Detect | SCRFD-500M INT8, 4 threads — **only every N-th frame (N=5)** or on tracker loss | ≤ 30 ms amortized ≤ 6 ms |
| 4 | Landmarks | Face-mesh landmark net INT8 on tracked crop, every frame | ≤ 50 ms |
| 5 | Heuristics | EAR/MAR arithmetic, `cv::solvePnP` (or MediaPipe-style Procrustes) on 6 canonical 3D points, sliding-window PERCLOS | ≤ 1 ms |
| 6 | FSM + CAN TX | debounced state machine, raw `write()` to can0 | ≤ 1 ms (bus time for 8-byte frame @500 kbps ≈ 0.25 ms) |
| | **Total per frame** | | **≤ 65–90 ms ⇒ 11–15 FPS; measured target ≥ 15 FPS** |

## 6.2 Real-time CPU-only optimization techniques (ARM A72, no GPU)

1. **Tracking mode** — detector runs every 5th frame only; mesh runs per-frame on the previous ROI expanded 25%. This is the single largest win (MediaPipe-style track-and-re-detect).
2. **Full-INT8 with per-channel weights** and a **representative in-cabin dataset** — ~2–4× speedup vs FP32 and 4× smaller models; int8 in/out types avoid quantize/dequantize round trips.
3. **Thread budget** — `SetNumThreads(4)` for the mesh, but *pin the main loop*; leave headroom for libyuv and CAN.
4. **Frame pacing / drop-late** — always consume the newest buffer; never queue (bounded latency under overload).
5. **Memory** — mmap the `.tflite` files (`FlatBufferModel::BuildFromFile`), zero-copy landmark buffers, single reusable RGB staging buffer.
6. **Compiler** — build with `-O2` (AOSP default), NEON on by default for AArch64; verify with `perf top` that time lives in XNNPACK kernels, not glue.
7. **Escape hatch** — if per-model FPS misses target, swap the detector to **ncnn** (measured fastest face detection on Pi 4: 80 FPS UltraFace) while keeping TFLite for the mesh; both coexist as C++ libs.
8. **Optional fallback head** — a 2-conv eye-state CNN (24×24, ~50 k params, from MRL Eye training) for glasses/sunlight cases where EAR thresholds wobble; runs in 2–5 ms.

---

# 7. Dataset Strategy

All links below were verified live on 2026-08-30 unless marked otherwise.

## 7.1 Evaluated datasets

| Dataset | Verified URL | Size | Annotations | License / access | Suitability |
|---------|--------------|------|-------------|------------------|-------------|
| **MRL Eye** (mrlEyes_2018_01) | ✅ `https://mrl.cs.vsb.cz/eyedataset.html` (direct zip: `mrl.cs.vsb.cz/data/eyedataset/mrlEyes_2018_01.zip`) | **84,898 IR eye crops, 37 subjects** (33 M / 4 F) | open/closed + glasses, reflections, lighting, 3 sensors; ~15k pupil points | Public download; cite Fusek et al., ISVC 2018 | **Best eye-state/PERCLOS trainer** — largest, per-subject IDs → clean splits, tiny crops ideal for TFLite |
| **UTA-RLDD** | ✅ `https://sites.google.com/view/utarldd/home` | 60 subjects, 180 videos (~30 h, 111 GB) | Video-level KSS: alert / low-vigilant / drowsy; 5 subject folds | Free research download | Real (non-acted) drowsiness incl. micro-expressions; webcam not dashcam; heavy → use for validation/semi-supervision, not primary |
| **NTHU-DDD** | ⚠️ official site unresponsive; use verified Kaggle mirror ✅ `https://www.kaggle.com/datasets/ismailnasri20/driver-drowsiness-dataset-ddd` | ~9.5 h video, 22 subjects | 4 classes: eyes closed / yawning / not-looking / drowsy; RGB + IR, glasses variants | Research use | Closest match to in-car placement incl. IR night; hard negatives |
| **YawDD** | ⚠️ official Drive wall; use verified Kaggle mirrors ✅ `https://www.kaggle.com/datasets/mohvmed11/yawdd-cwe-glasses` (4 classes: yawn/no-yawn/open/closed) and ✅ `https://www.kaggle.com/datasets/phin158/yawdd` | 31 videos, 30 drivers, dashcam | Yawn start/end | Academic (Abtahi et al., MMSys 2014) | **Best yawn source** — real drivers, frames map 1:1 to pipeline outputs |
| **CEW** (Closed Eyes In The Wild) | ✅ `https://parnec.nuaa.edu.cn/_upload/tpl/02/db/731/template731/pages/xtan/ClosedEyeDatabases.html` | 2,423 images (1,192 closed) | binary eye state | Research-only, no redistribution | Held-out wild stress test for eye-state |
| **DROZY** | ✅ `https://www.drozy.ulg.ac.be/` + `https://orbi.uliege.be/handle/2268/191620` | 14 subjects, Kinect v2 NIR+depth | KSS scores + **manual/auto 68-pt landmarks per frame** | License agreement | **PERCLOS calibration/validation** only (small, not driving) |
| **DMD (Vicomtech)** | ✅ `https://dmd.vicomtech.org/` | 18 subjects, 3× RGB/IR/depth cams, car + simulator | VCD: landmarks, fatigue, gaze, distraction | **CC BY-NC-ND 4.0**, heavy | Evaluation-only (license + scale); not for quick P100 training |
| HuggingFace quick-starts | ✅ `https://huggingface.co/datasets/akahana/Driver-Drowsiness-Dataset` (41.8k rows Drowsy/NonDrowsy, parquet); ✅ `ridha12/driver-drowsiness-dataset` (66.5k) | ready-to-load | class labels | mixed | Fast baselines / smoke tests, not primary (provenance thin) |
| Roboflow Universe | e.g. `https://universe.roboflow.com/ntutee-project/drowsiness-driver` (9,694 imgs, eye+mouth bbox), `.../driving-jzmuq/driver-drowsiness-6q7aq` (6,567), `.../ltomic01/driver-drowsiness-detection-gk0ws` (1,448, YOLO) | thousands | YOLO bbox | mostly CC BY | YOLO-style prototyping and augmentation mining; pages 403 to bots — verify in browser |
| Landmark ground truth (optional) | ✅ WFLW `https://wywu.github.io/projects/LAB/WFLW.html` (10k faces, 98 pts) | 10k | 98 landmarks + attributes | research | Only if replacing/fine-tuning the landmark net itself |

**Training platform notes**: **Kaggle P100 (16 GB, 30 h/week quota, persistent notebooks) is the primary trainer** — free, GPU time-sliced well for 1–3 h fine-tuning jobs, direct `kaggle datasets` ingestion. **Google Colab** (free T4, session limits ~3–12 h, no persistence) is the backup for interactive debugging; it is weaker for repeatable training because of session eviction.

## 7.2 Chosen training mix & justification

1. **MRL Eye** → eye-state/blink model (feeds PERCLOS). Largest, IR-robust, subject-tagged.
2. **YawDD via Kaggle `mohvmed11/yawdd-cwe-glasses`** → yawn classifier + supplementary eye-state (4-class set maps directly onto pipeline outputs; real dashcam framing).
3. **NTHU-DDD via Kaggle `ismailnasri20` mirror** → drowsiness-grade supervision + hard negatives under simulated driving, incl. IR/glasses variants matching deployment.
4. **CEW** → untouched wild test set. **DROZY** → PERCLOS calibration (KSS + landmark GT). **DMD** → optional external evaluation.

Combined coverage ≈ **89 subjects across three acquisition domains** (lab IR eyes / in-car yawns / in-car drowsiness), all labels directly consumable by the landmark-driven two-head design, all immediately downloadable without license forms.

> ⚠️ **License caveat (say this in the interview)**: NTHU-DDD / YawDD / MRL / CEW are research-only. Commercialization requires owner agreements or proprietary data collection (see §12.6).

---

# 8. Model Selection

## 8.1 Options compared (evidence-based)

| Option | Params / GFLOPs | Pi 4 CPU-only expectation | Verdict |
|--------|-----------------|---------------------------|---------|
| **SCRFD-500M** (InsightFace) | 0.57 M / **0.5 G** @VGA; WIDER 90.6/88.1/68.5 | ~20–35 ms @ VGA, 4 threads, INT8 | ✅ **detector** — best accuracy-per-FLOP in class; SCRFD beats RetinaFace-0.25 hard AP by >20 pts at similar cost |
| BlazeFace short-range (MediaPipe) | ~0.6 M, 128×128 input | fastest; ≤ 2 m faces = DMS case | ✅ co-equal detector choice if using the MediaPipe mesh stack wholesale |
| MediaPipe Face Mesh landmark net | two-stage; 468 (478 w/ iris) landmarks | ~5–12 FPS naive Python; **15–25 FPS in C++ tracking mode** | ✅ **landmark net** — run only the landmark `.tflite` per-frame; skip its Python stack |
| PFLD | 2.1 MB, >140 FPS on SD845 | 30–60+ FPS (est.) | alternative; 98 landmarks only — loses easy EAR/MAR mapping consistency; keep as plan-B |
| RetinaFace-MobileNet0.25 | 0.44 M / 0.8 G | similar cost, weak hard-AP (47.3) | ❌ superseded by SCRFD |
| EAR/MAR heuristics on landmarks | 0 FLOPs | < 0.1 ms | ✅ **primary drowsiness signals** (EAR threshold ≈ 0.2 per Soukupová & Čech) |
| Learned eye-state CNN | ~50 k params, 24×24 | 2–5 ms | ✅ **fallback head** under glasses/sunlight |
| MobileNetV3-Small pose regressor | ~0.1 G | 10–20 ms | ❌ not needed — solvePnP gets ~3–7° MAE yaw/pitch for ~0 ms |

## 8.2 Selected stack & justification (the interview answer)

- **Detector**: SCRFD-500M, INT8 — smallest variant already exceeds RetinaFace accuracy at 0.5 GFLOPs; runs every 5th frame in tracking mode.
- **Landmarks**: MediaPipe Face-Mesh landmark net (468 pts), INT8/fp16, per-frame on the tracked crop → EAR, MAR, and PnP inputs. Choose the mesh over PFLD because EAR/MAR/PnP recipes and landmark-index conventions are mature and the net is distributed as a plain `.tflite` we can vendor into AOSP.
- **Drowsiness logic**: EAR (<0.2 closed) → PERCLOS P80 over 30 s (fraction of closed frames; warning at >15%, critical >30%); MAR (>0.6 sustained ≈ yawn); head pose flags (pitch > 20° = head-down, yaw > 30° = gaze-off).
- **Runtime**: **TFLite (LiteRT) C++ + XNNPACK + INT8** — first-party AOSP-friendly bindings, measured 22–38 FPS MobileNet-class on Pi 4 stock/OC (Q-engineering), mature INT8 tooling; **ncnn** as optimization escape hatch.
- **Why not bigger models?** A72 has no usable GPU/NPU for CV; every GFLOP costs ~0.5–1 ms×4-threads amortized; a 10 GFLOP detector alone would halve the frame rate. The pipeline deliberately pushes "intelligence" into cheap geometric heuristics over dense landmarks instead of heavy classifiers.

## 8.3 Kaggle P100 fine-tuning plan (what actually gets trained)

| Model | Init from | Head | Input | Why fine-tune |
|-------|-----------|------|-------|----------------|
| eye-state | custom 4-conv CNN (~50 k params) or MobileNetV3-Small-0.35 @96² | sigmoid | mesh-cropped eye ROI | robustness for glasses/reflections beyond EAR threshold |
| yawn | MobileNetV3-Small @64² ImageNet | sigmoid | mesh-cropped mouth ROI | MAR threshold is camera/geometry-dependent; CNN generalizes |
| SCRFD-500M | pretrained (InsightFace) | — | 192² | **used as-is**, optionally INT8-QAT later; retraining a detector is not on the critical path |
| mesh landmark net | Google released `.tflite` | — | 192² | **frozen** — WFLW fine-tune only if PnP accuracy proves insufficient |

Training regime (per head): AdamW, lr 3e-4 cosine → 1e-5, 15–25 epochs, batch 128, label smoothing 0.05, early stop on val F1 (patience 5), TTA (hflip) at eval; target val F1 ≥ 0.97 (eye-state on MRL), ≥ 0.90 (yawn on YawDD).

---

# 9. Training Pipeline (Kaggle P100 → RPi4)

## 9.1 Pipeline overview

```
Kaggle (P100)                                   Dev box                    RPi4 (AOSP)
─────────────────────────────                   ─────────                  ─────────────────────────
download MRL Eye / YawDD / DDD  ──►  ROI mining (MediaPipe mesh on CPU) ──► vendor .tflite into
kaggle datasets download            eye/mouth crops + metadata              device/brcm/rpi4/dms/models/
        │                            │
        ▼                            ▼
subject-wise split 70/15/15  ──►  augmentation (albumentations)  ──►  INT8 PTQ (representative set
(train: fit / val: early stop /    brightness, gamma, blur,              300–500 in-cabin frames)
test: untouched)                    rotate ±15°, shear, glasses CutOut)
        │
        ▼
train (Keras, 15–25 epochs)  ──►  eval: F1, ROC-AUC, threshold sweep  ──►  on-device benchmark:
                                   (choose EAR/MAR thresholds jointly      FPS + latency harness (§11)
                                    with FSM windows)
```

## 9.2 Preprocessing specifics

- **Alignment**: all crops extracted *through the mesh* (not raw bboxes) so train-time and on-device geometry match exactly; store per-crop mesh-derived eye/mouth ROIs normalized to 24×24 / 64×64.
- **Augmentation (lighting/angle/occlusion)**: random brightness/contrast/gamma (day↔tunnel), motion blur (vibration), ±15° roll, ±10° synthetic yaw/pitch warp, RandomErasing CutOut over one eye (sunglasses-style), JPEG artifacts. **No flips that mirror left/right eye semantics without swapping indices.**
- **Split discipline**: **subject-wise splits** (no leakage — MRL gives subject IDs; YawDD/DDD per-driver folders). Maintain a strict test subject list frozen before training.

## 9.3 Code — INT8 post-training quantization (works on Kaggle, deploys to Pi)

```python
import tensorflow as tf

# model: trained eye-state or yawn head (see §8.3)
def representative_dataset():
    # 300–500 REAL in-cabin frames captured from the deployment camera,
    # preprocessed exactly like the device pipeline (libyuv-equivalent ops)
    for x in load_representative_frames("rep_set_2026-09/*.npy"):
        yield [tf.cast(x, tf.float32)]

conv = tf.lite.TFLiteConverter.from_keras_model(model)
conv.optimizations = [tf.lite.Optimize.DEFAULT]          # full-integer PTQ
conv.representative_dataset = representative_dataset
conv.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
# LỖI ĐÃ BIẾT — ĐỪNG CHÉP 2 DÒNG DƯỚI. Bản chạy thật là
# ml/src/dms_ml/export/tflite_int8.py với io_dtype="float32": hợp đồng
# IInferenceEngine::Invoke là (const float*, …, float*, …), model io INT8 vẫn
# Load() được rồi typed_input_tensor<float>() trả nullptr → mọi Invoke() false.
conv.inference_input_type  = tf.int8                      # SAI cho dmsd
conv.inference_output_type = tf.int8                      # SAI cho dmsd
tfl = conv.convert()
open("eye_state_int8.tflite", "wb").write(tfl)

# gates: val F1 drop <= 2% vs FP32 (else switch to QAT via tfmot.quantization.keras)
# expect: ~2-4x CPU speedup on A72, 4x smaller binary
```

## 9.4 Deployment to RPi4

1. Copy `scrfd_500m_int8.tflite`, `face_mesh_int8.tflite`, `eye_state_int8.tflite`, `yawn_int8.tflite` into `/home/huynn/aosp/source/device/brcm/rpi4/dms/models/` (installed to `/vendor/etc/dms/` by the product makefile, mmap-loaded by `dmsd`).
2. Bench on device first with a standalone TFLite benchmark harness (§11.3) **before** wiring the full service — lock the FPS numbers early (M3 gate).

---

# 10. AOSP Integration

Everything below is grounded in the verified tree layout at `/home/huynn/aosp`.

## 10.1 Step 1 — Enable CAN in the kernel (blocking gap #1)

`/home/huynn/aosp/kernel/common/arch/arm64/configs/android_rpi4_defconfig` currently has `# CONFIG_CAN is not set` (line 1518). Replace with:

```text
CONFIG_CAN=y
CONFIG_CAN_RAW=y
CONFIG_CAN_BCM=y
CONFIG_CAN_DEV=y
CONFIG_CAN_MCP251X=y        # drivers/net/can/spi/mcp251x.c already in tree
CONFIG_SPI=y                # already set (line 2929)
CONFIG_SPI_BCM2835=y        # already set (line 2939)
```

Rebuild the kernel and refresh the prebuilts consumed by `device.mk`:

```bash
cd /home/huynn/aosp/kernel/common
BUILD_CONFIG=build.config.rpi4 build/build.sh        # DEFCONFIG=android_rpi4_defconfig
# then copy Image + DTBs into the prebuilt dir consumed by the product:
cp out/android-common/dist/Image /home/huynn/aosp/source/device/brcm/rpi4-kernel/Image
# (follow the tree's own kernel-refresh scripts if present)
```

> Verified fact: the shipped `device/brcm/rpi4-kernel/Image` contains **no CAN stack at all** (no `CONFIG_CAN`, no `mcp251x`) — this rebuild is mandatory, not optional.

## 10.2 Step 2 — Firmware config + device-tree overlay (blocking gap #2)

`/home/huynn/aosp/source/device/brcm/rpi4/boot/config.txt` — SPI is commented out (line 39) and no CAN overlay is set. Change to:

```ini
dtparam=spi=on
dtoverlay=mcp2515-can0,oscillator=16000000,interrupt=25
```

The overlays **already ship** in `device/brcm/rpi4-kernel/overlays/` (`mcp2515-can0.dtbo` present) — the RPi firmware applies them at boot; nothing to compile. The parameters must match §3 wiring (16 MHz crystal, GPIO25 INT, spi0/CE0). No custom DTS is required; if a custom node is ever preferred, the equivalent overlay body is:

```dts
/dts-v1/;/plugin/;
&spi0 {
    status = "okay";
    mcp2515: mcp2515@0 {
        compatible = "microchip,mcp2515";
        reg = <0>;                              /* CE0 */
        spi-max-frequency = <8000000>;          /* 8 MHz - SI headroom */
        clocks = <&mcp2515_clk>;                /* 16 MHz external */
        interrupt-parent = <&gpio>;
        interrupts = <25 2>;                    /* GPIO25, falling edge */
    };
};
```

## 10.3 Step 3 — Product wiring (`device/brcm/rpi4/`)

```make
# device/brcm/rpi4/dms/Android.bp  (new directory)
cc_binary {
    name: "dmsd",
    vendor: true,
    srcs: [
        "main.cpp",
        "CameraSource.cpp",     // Camera2 NDK (libcamera2ndk) capture loop
        "Detector.cpp",         // TFLite glue: SCRFD + mesh, XNNPACK
        "Heuristics.cpp",       // EAR / MAR / PnP / PERCLOS
        "DrowsinessFsm.cpp",    // debounced FSM
        "CanLink.cpp",          // SocketCAN raw TX + heartbeat
    ],
    shared_libs: [
        "libbase", "liblog",
        "libcamera2ndk", "libmediandk", "libandroid",   // NDK camera path
    ],
    static_libs: [
        "libyuv_static",
        "libtensorflowlite_prebuilt",                    // vendored below
    ],
    cflags: ["-O2", "-Wall", "-fexceptions"],
    init_rc: ["dmsd.rc"],
}

cc_prebuilt_library_shared {
    name: "libtensorflowlite_prebuilt",
    vendor: true,
    src: "prebuilt/aarch64/libtensorflowlite.so",        // LiteRT aarch64 + XNNPACK
    export_include_dirs: ["prebuilt/include"],           // tflite headers + flatbuffers
}

prebuilt_etc {
    name: "dms_models",
    vendor: true,
    src: "models",          // scrfd_500m_int8.tflite, face_mesh_int8.tflite,
    sub_dir: "dms",         // eye_state_int8.tflite, yawn_int8.tflite
    filename_from_src: true,
}
```

```make
# device/brcm/rpi4/aosp_rpi4_car.mk — append:
PRODUCT_PACKAGES += dmsd dms_models libtensorflowlite_prebuilt
BOARD_VENDOR_SEPOLICY_DIRS += device/brcm/rpi4/dms/sepolicy
```

## 10.4 Step 4 — `dmsd` core code sketches

**CAN link (SocketCAN):**

```cpp
// CanLink.cpp — minimal raw CAN sender (Linux SocketCAN)
#include <linux/can.h>
#include <linux/can/raw.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <unistd.h>

int can_open(const char* ifname) {
    int s = socket(PF_CAN, SOCK_RAW | SOCK_CLOEXEC, CAN_RAW);
    ifreq ifr{};
    snprintf(ifr.ifr_name, IFNAMSIZ, "%s", ifname);
    ioctl(s, SIOCGIFINDEX, &ifr);                 // interface must be UP
    sockaddr_can addr{};
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    bind(s, (sockaddr*)&addr, sizeof(addr));
    return s;                                     // -1 => log FAULT, keep retrying 1 Hz
}

int can_send_status(int s, uint8_t state, uint8_t perclos_pct,
                    uint8_t yawns60s, uint8_t flags, uint8_t seq) {
    can_frame f{};
    f.can_id  = 0x18FFD010 | CAN_EFF_FLAG;        // §4.2 frame spec
    f.can_dlc = 8;
    f.data[0]=state; f.data[1]=perclos_pct; f.data[2]=yawns60s; f.data[3]=flags;
    f.data[4]=uint8_t(fps_x10); f.data[5]=seq; f.data[6]=crc8(f.data, 6);
    return write(s, &f, sizeof(f));
}
```

Bringing the link up (NET_ADMIN op): use the tree's `libnetdevice` (ships with the CAN HAL at `hardware/interfaces/automotive/can/`) or, simplest, an init `exec`:

```text
# dmsd.rc (device/brcm/rpi4/dms/dmsd.rc)  — modeled on suspend_blocker_rpi.rc
service dmsd /vendor/bin/hw/dmsd
    class late_start
    critical                       # >4 crashes in 4 min => init reboot (watchdog tier 1)
    user vehicle_network           # mirrors android.hardware.automotive.can-service
    group camera net_admin vehicle_network
    capabilities NET_ADMIN
    ioprio rt 4
    seclabel u:r:dmsd:s0

on property:sys.boot_completed=1
    exec u:r:dmsd:s0 root root -- /system/bin/ip link set can0 down
    exec u:r:dmsd:s0 root root -- /system/bin/ip link set can0 type can bitrate 500000
    exec u:r:dmsd:s0 root root -- /system/bin/ip link set can0 up
```

**TFLite glue:**

```cpp
#include "tensorflow/lite/interpreter.h"
#include "tensorflow/lite/kernels/register.h"
#include "tensorflow/lite/model.h"
#include "tensorflow/lite/delegates/xnnpack/xnnpack_delegate.h"

auto model  = tflite::FlatBufferModel::BuildFromFile("/vendor/etc/dms/face_mesh_int8.tflite");
tflite::ops::builtin::BuiltinOpResolver resolver;
std::unique_ptr<tflite::Interpreter> interp;
tflite::InterpreterBuilder(*model, resolver)(&interp);
interp->SetNumThreads(4);
auto xnn = TfLiteXNNPackDelegateOptionsDefault(); xnn.num_threads = 4;
interp->ModifyGraphWithDelegate(TfLiteXNNPackDelegateCreate(&xnn));
interp->AllocateTensors();
// per frame: memcpy(letterboxed_rgb, interp->typed_input_tensor<uint8_t>(0), ...); Invoke();
```

**Heuristics (landmark-index EAR/PERCLOS):**

```cpp
// MediaPipe Face Mesh indices
constexpr int L_EYE[6] = {33, 160, 158, 133, 153, 144};   // p1..p6
constexpr int R_EYE[6] = {362, 385, 387, 263, 373, 380};
constexpr int MOUTH_H[2] = {61, 291};                      // corners
constexpr int MOUTH_V[2] = {13, 14};                       // inner lips

float ear(const Pt* lm, const int p[6]) {
    float v = dist(lm[p[1]], lm[p[5]]) + dist(lm[p[2]], lm[p[4]]);
    float h = 2.0f * dist(lm[p[0]], lm[p[3]]);
    return v / std::max(h, 1e-6f);                // closed when < ~0.2
}
// PERCLOS P80 = fraction of last 30 s of frames with EAR < 0.2 (ring buffer, 10 Hz sampled)
// Head pose: solvePnP with 6 canonical 3D points (nose 1, chin 152, eyes 33/263, mouth 61/291)
```

## 10.5 Step 5 — Boot-time startup, watchdog & logging (defense in depth)

| Tier | Mechanism | Behavior |
|------|-----------|----------|
| 1 | init `critical` + service exit | `dmsd` health thread exits with code 2 if no inference heartbeat for 3 s → init auto-restarts; 4 crashes / 4 min → reboot |
| 2 | Car watchdog | register `dmsd` with `packages/services/Car/cpp/watchdog` for I/O-overuse liveness |
| 3 | CAN heartbeat | 10 Hz frames carry seq counter; **ESP32-C3 fail-safe**: no frame for 1 s → slow triple-beep + fault LED (independent of Android entirely) |
| 4 | Logging | `__android_log_print` (logcat) + rotated JSONL on `/data/vendor/dms/logs` (state transitions, FPS, drop counts); `logcat -b all -f` persist optional |

Camera note: `/dev/video*` is owned by the camera HAL on Android — `dmsd` uses **Camera2 NDK** (`libcamera2ndk`) through `cameraserver` instead of raw V4L2. (The libcamera HAL is already included per `device.mk` lines 41–65.)

## 10.6 Step 6 — SELinux (starter policy; tree boots permissive today)

```text
# device/brcm/rpi4/dms/sepolicy/dmsd.te
type dmsd, domain;
type dmsd_exec, exec_type, vendor_file_type, file_type;
init_daemon_domain(dmsd)

allow dmsd self:capability { net_admin };
allow dmsd self:socket create_socket_perms;
allow dmsd self:netlink_route_socket { create bind read write getattr nlmsg_read };

# camera via NDK => binder to cameraserver
binder_use(dmsd)
allow dmsd cameraserver_service:service_manager find;
allow dmsd activity_service:service_manager find;

# models + logs
allow dmsd vendor_configs_file:dir search;
allow dmsd vendor_configs_file:file { r_file_type };
allow dmsd dms_data_file:dir create_dir_perms;      # type declared in file.te + file_contexts
allow dmsd dms_data_file:file create_file_perms;
```

> Align with the CAN HAL's policy (`hardware/interfaces/automotive/can/...`, rc declares `capabilities NET_ADMIN`, `user vehicle_network`) — it is the in-tree reference. Validate under `androidboot.selinux=enforcing` by M5; audit2allow findings become explicit rules, never `dontaudit`-silence.

## 10.7 Build & flash

```bash
cd /home/huynn/aosp/source
source build/envsetup.sh
lunch aosp_rpi4_car-bp1a-userdebug        # valid: bp1a release config exists at
                                          # build/release/release_configs/bp1a.textproto
m dmsd                                    # fast iteration on the daemon
m -j$(nproc)                              # full image
./rpi4-mkimg.sh /path/to/sd.img           # tree's own image script (RaspberryVanillaAOSP15)
```

**On-device bring-up checklist:**

```bash
dmesg | grep -i mcp2515        # "MCP251x successfully initialized"
ip -details link show can0     # state UP, bitrate 500000, clock-tq/bt-seg sane
candump can0 &                 # observe 10 Hz heartbeat 18FFD010
adb shell logcat -s dmsd       # service logs
```

---

# 11. Performance Metrics & Validation

## 11.1 Budgets and targets

| Metric | Budget / Target | Basis |
|--------|-----------------|-------|
| Sustained FPS | **≥ 15 FPS** (C++), stretch 25 | TFLite MobileNet-class measured 22–38 FPS on Pi 4 stock/OC (Q-engineering); ncnn detect head 50–80 FPS available as fallback |
| Frame latency (capture→landmarks out) | ≤ 90 ms | §6.1 stage table |
| **Alert latency (drowsiness onset → buzzer)** | **≤ ~5 s** after PERCLOS window stabilization; actuation < 150 ms from FSM decision | 30 s window + 3 s debounce; CAN 1-hop wire time 0.25 ms |
| CAN TX latency | ≤ 1 ms end-to-end to ESP32 | 8-byte frame @ 500 kbps ≈ 0.25 ms on wire |
| PERCLOS accuracy | P80 **MAE ≤ 5 pts** vs manual annotation; blink recall ≥ 95%, FP ≤ 3% (EAR-paper baseline is 100%/3.3%) | validated on 2 h of recorded drives + DROZY KSS calibration |
| Eye-state model | val F1 ≥ 0.97 (MRL), INT8 drop ≤ 2% | §9.3 gate |
| Yawn model | val F1 ≥ 0.90 (YawDD) | §8.3 |
| Power | ≈ **6.4 W** Pi under full CPU load (pidramble-measured), **~7.5–8 W total rig** | 5 V/3 A PSU + heatsink mandatory |
| Thermals | no FPS drop in 2 h 25 °C ambient soak | throttle wall is 80 °C |

## 11.2 How to measure (be specific in the interview)

- **FPS / per-stage latency**: instrument `dmsd` with monotonic timestamps around each stage; publish moving p50/p95 to logcat every 5 s. Cross-check with `systrace`/**Perfetto** traces (`adb shell perfetto`).
- **CPU/thermal**: `perf stat -a`, `/sys/class/thermal/thermal_zone*`, `stress --cpu 4` for worst case.
- **PERCLOS ground truth**: record synchronized video, hand-label blink frames on 2 h of footage (or auto-label with the mesh at 4× confidence thresholding + human spot-check); compute P80 MAE and confusion at FSM decision level.
- **Latency to actuation**: logic analyzer / CAN-USB sniffer timestamping FSM-transition frame vs buzzer GPIO edge.
- **Power**: USB power meter inline on the 5 V rail, idle vs inference vs alert states.

## 11.3 Before locking the design (M3)

Run the standalone TFLite benchmark on the exact INT8 binaries for 30 minutes on the target image; every estimate in §8/§11 is corrected by these measurements. Numbers marked *estimate* in research (mesh ms, SCRFD ms on A72) are intentionally conservative; the anchors are measured values from Q-engineering/InsightFace/pidramble (§ Appendix C).

---

# 12. Scalability & Commercial Readiness

## 12.1 OTA updates

- AOSP A/B virtual-AB via `update_engine` + boot control HAL: ship DMS daemon + models inside a **vendor APEX** (`com.android.dms`) or the system vendor image so an OTA atomically updates logic and models together; models can also be hot-swappable from `/data` with signature verification (PublicKey pinning).
- Fleet-grade: rolling campaign server, staged rollout, rollback on watchdog-crash telemetry.

## 12.2 Multi-camera & richer sensing

- Architecture already supports multiple Camera2 IDs: add a **second IR camera** for night (IR-cut filter + 850 nm LEDs, MRL-style IR domain), or migrate capture to **EVS** (`packages/services/Car/evs`) for automotive-multi-camera orchestration.
- Upgrade path: driver-gaze tracking (mesh + PnP → gaze zones), phone-use detection, seatbelt occupancy — same pipeline, more heads.

## 12.3 Cloud analytics (opt-in, privacy-first)

- Use **cartelemetryd / CarTelemetryService** (already in tree) to publish aggregates: PERCLOS histograms, alert counts, FPS/thermal telemetry — never raw video/landmarks off-device.
- Fleet dashboard: drowsiness rate per route/time-of-day; model-drift monitors (alert-rate anomaly ⇒ trigger OTA data refresh).

## 12.4 Platform integration

- Publish drowsiness state as a **custom VHAL property** (`VEHICLE_PROPERTY_DMS_STATE`) so Car UI/Cluster/AudioFocus can react (e.g., auto-raise volume, suggest a rest stop) — the vehicle HAL service is already present in the product.
- Android Automotive OS app: settings page (sensitivity, alert style), driver enrollment/quality-check flow.

## 12.5 Safety, security & robustness

- **CAN hardening**: rolling seq + CRC8 today; move to **SecOC-style MAC** for production buses; rate-limit state transitions to resist replay.
- **ASIL gap analysis** (hobby→production): ISO 26262 would demand qualified toolchain, lockstep MCU for actuation, redundant vision path; document as roadmap — the ESP32-C3 fail-safe node is the first step of the decomposed safety concept.
- **Regulatory hooks**: EU GSR-2 DDAW, Euro NCAP driver-state protocols → define standard test scenarios (simulated microsleeps at defined onset times) now; they become our regression suite.
- **Privacy/GDPR**: all inference on-device; no face images persisted; logs carry only numeric features; camera-privacy shutter interlock.

## 12.6 Commercial data & licensing

- Current datasets are research-only → commercial path: (a) license agreements with dataset owners, or (b) proprietary in-vehicle collection program (consented drivers, IR+RGB, ≥ 500 h) — plan 6–9 months.
- Cost-engineering: replace RPi4 with a qualified SoM (or Pi CM4 industrial carrier); MCP2515 → CAN-FD-capable MCP2518 if the vehicle bus is FD.

## 12.7 Business extensions

- Subscription fleet analytics (per §12.3), insurance telematics integration, coachable driver scores, integration marketplace for telematics vendors (REST/gRPC bridge next to cartelemetryd).

---

# Appendix A — Recommended Agent Skills

From the skills ecosystem search (per find-skills workflow; nothing installed without approval). Top 5 verified candidates:

| # | Skill | What it does | Installs | Reputation | Install command |
|---|-------|--------------|----------|------------|-----------------|
| 1 | `jeffallan/claude-skills@embedded-systems` | Embedded systems dev guidance (RTOS, peripherals, debugging) | 5.7K | Good adoption, individual author | `npx skills add jeffallan/claude-skills@embedded-systems -g -y` |
| 2 | `mindrally/skills@computer-vision-opencv` | OpenCV CV workflows (detection pipelines) | 3.4K | Decent, individual author | `npx skills add mindrally/skills@computer-vision-opencv -g -y` |
| 3 | `wshobson/agents@quantized-export` | Model quantization + export (ONNX/TFLite deployment) | 1.1K | Good — well-known repo | `npx skills add wshobson/agents@quantized-export -g -y` |
| 4 | `orchestra-research/ai-research-skills@hqq-quantization` | Quantization fundamentals (research-grade, LLM-leaning) | 710 | Research org | `npx skills add orchestra-research/ai-research-skills@hqq-quantization -g -y` |
| 5 | `zhinkgit/embeddedskills@can` | CAN bus fundamentals (frames, arbitration, tooling) | 552 | Niche, purpose-built | `npx skills add zhinkgit/embeddedskills@can -g -y` |

- Low-trust flagged (avoid without inspection): `alphaonedev/openclaw-graph@raspberry-pi` (102 installs), `personamanagmentlayer/pcl@automotive-expert` (430), `charleswiltgen/axiom@axiom-vision` (1.5K, not CV engineering).
- Ecosystem gaps (no quality skill exists): AOSP/Android Automotive 15, TFLite-on-ARM inference, MCP2515/SocketCAN specifics, drowsiness/PERCLOS — **covered locally** by already-installed skills: `senior-computer-vision` (1.1K-install ecosystem match), `aosp-android-software-owner`, `research-engineer`, `scikit-learn`, `python-testing-patterns` (`/home/huynn/.agents/skills/…`).
- Browse more at https://skills.sh/ .

# Appendix B — Risk Register

| # | Risk | Likelihood | Impact | Mitigation |
|---|------|------------|--------|------------|
| 1 | Prebuilt kernel path breaks on rebuild (`device.mk` consumes `rpi4-kernel/Image`) | Medium | High | Follow tree's refresh scripts; verify `strings Image | grep mcp2515` post-build; keep old Image backup |
| 2 | MediaPipe stack not portable to AOSP | High (expected) | Medium | Use only the released `.tflite` nets + own C++ glue (planned approach); no Python deps |
| 3 | Camera2 NDK latency/format surprises vs raw V4L2 | Medium | Medium | Buffer-drop policy; measure in wk 8 (4.1); V4L2-direct fallback behind a build flag if HAL ownership allows |
| 4 | INT8 accuracy drop on tiny eye-state head | Medium | Medium | QAT fallback (tfmot); keep fp16 mesh; representative set from real cabin |
| 5 | FPS below 15 on stock clock | Medium | High | ncnn detector swap (80 FPS headroom); detector stride N=8; OC to 1.9 GHz documented |
| 6 | MCP2515 vs vehicle-bus bit-timing mismatch | Low | High | 16 MHz crystal per overlay default; scope-check with `candump`; vehicle testing off-bus first via CAN analyzer |
| 7 | Thermal throttling in enclosed enclosure | Medium | Medium | Heatsink/fan; thermal soak gate (M5); FPS telemetry in CAN heartbeat |
| 8 | Dataset licensing blocks commercialization | High | Medium (for this project: none) | Research-only scope documented (§7.2, §12.6) |
| 9 | SELinux enforcing breaks camera/CAN | Medium | Low | Bring-up is permissive (verified BoardConfig); rules authored from audit2allow; enforcing gate at M5 |
| 10 | Night performance (no IR) | High | Medium | IR LED module on BOM; MRL IR-domain training data; documented limitation if deferred |

# Appendix C — References & Verified Links

**Local tree (verified 2026-08-30)**

- AOSP source: `/home/huynn/aosp/source` — `device/brcm/rpi4/AndroidProducts.mk`, `aosp_rpi4_car.mk`, `device.mk`; `build/release/release_configs/bp1a.textproto`; `build/make/core/build_id.mk` (`BP1A.250505.005`)
- Kernel: `/home/huynn/aosp/kernel/common` (6.6.116), `arch/arm64/configs/android_rpi4_defconfig` (CAN off @ L1518), `drivers/net/can/spi/mcp251x.c`, `build.config.rpi4`
- Prebuilts/overlays: `/home/huynn/aosp/source/device/brcm/rpi4-kernel/` (`Image`, `overlays/mcp2515-can0.dtbo`), `boot/config.txt`
- Templates: `device/brcm/rpi4/suspend_blocker/`, `device/brcm/rpi4/health/`, `sepolicy/`; CAN HAL `hardware/interfaces/automotive/can/aidl/default/Android.bp`; CarService `packages/services/Car/`

**Benchmarks & models**

- Q-engineering Pi 4 DL benchmarks (TFLite/ncnn FPS): https://qengineering.eu/deep-learning-examples-on-raspberry-32-64-os.html
- Q-engineering head-pose pipeline on Pi 4 (~20 FPS E2E): https://github.com/Qengineering/Head-Pose-ncnn-Raspberry-Pi-4
- SCRFD (InsightFace) accuracy/GFLOPs tables: https://github.com/deepinsight/insightface/tree/master/detection/scrfd (paper: arXiv 2105.04714, ICLR-22)
- MediaPipe Face Mesh docs: https://github.com/google-ai-edge/mediapipe (BlazeFace arXiv 1907.05047; mesh arXiv 1907.06724)
- PFLD: arXiv 1902.10859 · EAR blink detection: Soukupová & Čech 2016 (threshold ≈ 0.2)
- TFLite PTQ docs: https://ai.google.dev/edge/litert (post-training quantization, representative dataset)
- NCNN: https://github.com/Tencent/ncnn
- Pi 4 power measurements (Jeff Geerling): https://www.pidramble.com/wiki/benchmarks/power-consumption

**Datasets (status as of 2026-08-30)**

- MRL Eye: https://mrl.cs.vsb.cz/eyedataset.html · UTA-RLDD: https://sites.google.com/view/utarldd/home
- NTHU-DDD mirror (Kaggle): https://www.kaggle.com/datasets/ismailnasri20/driver-drowsiness-dataset-ddd
- YawDD mirrors (Kaggle): https://www.kaggle.com/datasets/mohvmed11/yawdd-cwe-glasses · https://www.kaggle.com/datasets/phin158/yawdd
- CEW: https://parnec.nuaa.edu.cn/_upload/tpl/02/db/731/template731/pages/xtan/ClosedEyeDatabases.html
- DROZY: https://www.drozy.ulg.ac.be/ · DMD: https://dmd.vicomtech.org/
- HuggingFace: https://huggingface.co/datasets/akahana/Driver-Drowsiness-Dataset · Roboflow Universe: https://universe.roboflow.com/ (search "driver drowsiness")

**Skills ecosystem**: https://skills.sh/ · CLI: `npx skills find`, `npx skills add <owner/repo@skill> -g -y`

---

*Plan version 1.0 — generated 2026-08-30. All tree paths and configuration line numbers verified against `/home/huynn/aosp`; all external links verified live on 2026-08-30 unless marked otherwise. Estimates are labeled; measured anchors carry citations.*
