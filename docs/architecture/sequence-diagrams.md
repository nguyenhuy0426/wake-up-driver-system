# DMS — Sequence diagrams

4 sơ đồ luồng thời gian chính. Sơ đồ 1 dùng nguyên văn từ plan Task 0.2; các sơ đồ 2–4 phản ánh các sửa H9, H12, H13, H14 và bảng ngưỡng chốt (H8).

---

## Sơ đồ 1 — Khởi động

Thứ tự bắt buộc (sửa H12): `sys.boot_completed` → `canhalctrl up can0` → start `dmsd`. KHÔNG gọi `/system/bin/ip`.

```mermaid
sequenceDiagram
    participant init
    participant canhal as CAN HAL
    participant dmsd
    participant cam as cameraserver
    init->>init: sys.boot_completed = 1
    init->>canhal: canhalctrl up can0 (500k, restart-ms 100)
    canhal-->>init: can0 UP
    init->>dmsd: start dmsd (class late_start)
    dmsd->>dmsd: mmap 4 model .tflite
    dmsd->>cam: ACameraManager_openCamera
    cam-->>dmsd: ACameraDevice ready
    dmsd->>dmsd: vào chế độ CALIBRATING (10 s)
    Note over dmsd: phát CAN state=CALIBRATING @10Hz
```

Ghi chú: grace period 5 s của ESP32 sau boot chạy song song (xem Sơ đồ 4) — heartbeat thiếu trong 5 s đầu KHÔNG kích hoạt beep (H14). Sau CALIBRATING 10 s, dmsd chuyển FSM sang OK và bắt đầu vòng lặp frame.

---

## Sơ đồ 2 — Vòng lặp mỗi frame

Điểm mấu chốt: crop cho mesh lấy từ **frame gốc full-res** (H9), KHÔNG từ ảnh đã letterbox 192²; drop-late luôn giữ frame mới nhất.

```mermaid
sequenceDiagram
    autonumber
    participant src as IFrameSource (Camera2 NDK)
    participant dmsd as Frame loop (dmsd)
    participant det as BlazeFace (mỗi 5 frame)
    participant mesh as Face mesh FP32 (mỗi frame)
    participant alg as EAR / MAR / head-pose
    participant cal as Calibrator + PERCLOS
    participant fsm as Drowsiness FSM
    participant can as ICanSink (can0)

    loop mỗi frame — drop-late
        src->>dmsd: NextFrame(out) — ts_us + YUV full-res
        Note over dmsd: luôn giữ frame MỚI NHẤT,<br/>bỏ frame cũ khi bận (độ trễ có chặn trên)
        alt frame thứ 5 hoặc mất track
            dmsd->>det: letterbox 192x192 từ frame hiện tại
            det-->>dmsd: face box trong không gian 192²
            dmsd->>dmsd: MapToFullRes — scale box về tọa độ frame gốc
            dmsd->>dmsd: ExpandRect(ROI, 1.25)
        else các frame còn lại (tracking)
            dmsd->>dmsd: giữ ROI của frame trước
        end
        dmsd->>mesh: crop từ frame GỐC full-res (H9)
        mesh-->>alg: 468 landmarks FP32 (H4 — không INT8)
        alg->>cal: EAR, MAR, yaw/pitch/roll
        cal->>fsm: PERCLOS cân theo timestamp (H6),<br/>baseline mắt-mở đã calibrate (H5)
        fsm->>dmsd: state OK/ATTENTION/WARNING/CRITICAL/FAULT
        dmsd->>can: Encode 8 byte (0x18FFD010, EFF)
        can->>can: Send @10Hz + NGAY khi chuyển state
    end
```

---

## Sơ đồ 3 — Leo thang cảnh báo có hysteresis

Một bảng ngưỡng duy nhất (H8): PERCLOS 10/15/30%; nhắm mắt liền 1,5 s/2,5 s; MAR≥0,6 kéo dài ≥1,2 s. Leo thang lập tức; hạ cấp phải tín hiệu nguội về 70% ngưỡng và giữ 3 s.

```mermaid
sequenceDiagram
    autonumber
    participant sig as Tín hiệu (PERCLOS, closure, MAR)
    participant fsm as FSM (hysteresis)
    participant can as CAN 0x18FFD010
    participant esp as ESP32-C3

    Note over sig,fsm: Ngưỡng leo thang (bảng duy nhất — H8)<br/>PERCLOS: 10% / 15% / 30%<br/>nhắm mắt liền: ≥1,5 s / ≥2,5 s<br/>MAR ≥ 0,6 kéo dài ≥ 1,2 s

    sig->>fsm: vượt ngưỡng ATTENTION
    fsm->>can: OK → ATTENTION (leo thang NGAY)
    can->>esp: state = ATTENTION

    sig->>fsm: vượt ngưỡng WARNING
    fsm->>can: ATTENTION → WARNING (NGAY)
    can->>esp: còi + đèn theo pattern WARNING

    sig->>fsm: vượt ngưỡng CRITICAL
    fsm->>can: WARNING → CRITICAL (NGAY)
    can->>esp: còi + đèn mạnh nhất

    loop de-escalation (hysteresis hạ cấp)
        sig->>fsm: tín hiệu nguội về ≤ 70% ngưỡng bậc hiện tại
        Note over fsm: KHÔNG hạ ngay — chỉ hạ khi điều kiện nguội<br/>duy trì liên tục 3 s; hạ từng bậc một
        fsm->>fsm: đếm 3 s tín hiệu nguội
        fsm->>can: hạ 1 bậc (ví dụ CRITICAL → WARNING)
        can->>esp: state mới, pattern giảm tương ứng
    end

    Note over sig,fsm: Nâng cấp bậc không cần chờ —<br/>hạ cấp bắt buộc qua cửa hysteresis 70% + 3 s
```

---

## Sơ đồ 4 — Fail-safe (H13, H14)

dmsd chết → ESP32 hết heartbeat → **beep chậm 3 tiếng**, KHÔNG beep trong grace period 5 s sau boot (H14); bus-off tự hồi phục nhờ `restart-ms 100` (H13).

```mermaid
sequenceDiagram
    autonumber
    participant boot as init (boot)
    participant dmsd as dmsd
    participant can as can0 (SocketCAN + MCP2515)
    participant esp as ESP32-C3 (TWAI)
    participant bz as Buzzer + đèn

    boot->>esp: ESP32-C3 lên nguồn cùng hệ
    Note over esp: Grace period 5 s sau boot (H14):<br/>chưa có heartbeat KHÔNG tính là lỗi,<br/>tránh beep suốt mỗi lần khởi động
    boot->>dmsd: start dmsd (sau sys.boot_completed)
    dmsd->>can: heartbeat mỗi frame @10Hz (seq tăng dần)
    esp->>esp: check seq + heartbeat 1 s (sau grace 5 s)

    alt dmsd chết / treo (mất heartbeat ≥ 1 s, đã qua grace)
        esp->>esp: heartbeat timeout — KHÔNG qua CAN
        esp->>bz: beep chậm 3 tiếng (fail-safe độc lập)
        esp->>bz: đèn cảnh báo ON
        Note over esp,bz: ESP32 tự quyết, không cần bus hoạt động
    end

    alt bus-off trên can0
        can->>can: MCP2515 vào bus-off
        Note over can: restart-ms 100 (H13):<br/>driver tự restart bus sau 100 ms —<br/>bus-off KHÔNG vĩnh viễn
        can-->>dmsd: can0 UP lại
        dmsd->>can: tiếp tục Send, seq tiếp tục tăng
    end

    alt dmsd hồi phục (heartbeat quay lại trong khi timeout chưa kíp?)
        esp->>bz: tắt beep, trở về trạng thái theo state hiện hành
    end
```

---

## Ràng buộc tổng hợp từ handoff

| ID | Ràng buộc | Sơ đồ |
|---|---|---|
| H5 | Calibration baseline mắt-mở mỗi người khi khởi động | 2 |
| H6 | PERCLOS cân theo timestamp, không đếm frame | 2 |
| H8 | Một bảng ngưỡng duy nhất + de-escalation hysteresis | 3 |
| H9 | Crop mesh từ frame gốc full-res | 2 |
| H12 | `sys.boot_completed` → `canhalctrl` → dmsd; không dùng `ip` | 1 |
| H13 | `restart-ms 100` — bus-off tự hồi phục | 1, 4 |
| H14 | Grace period 5 s sau boot trước khi fail-safe beep | 4 |
