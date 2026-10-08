# Đấu dây phần cứng DMS

Nguồn sự thật cho chân cắm: `firmware/esp32c3/main/main.c` (ESP32-C3), overlay
`mcp2515-can0` trong `config.txt` (RPi4) và [ADR-0004](../architecture/adr/0004-mcp2515-module-8mhz-tja1050.md)
(nguồn 3,3 V, thạch anh 8 MHz). `DMS_Project_Plan.md` §3 ghi **đảo** TX/RX của
ESP32 và ghi thạch anh 16 MHz; đừng đấu theo tài liệu đó.

Trạng thái đo trên Pi ngày 2026-10-08: phần mềm khai đúng (SPI0 bật, `can0_osc`
= 8 000 000 Hz, ngắt GPIO25, `spidev0.0` đã tắt), nhưng MCP2515 không trả lời
SPI: `mcp251x spi0.0: MCP251x didn't enter in conf mode after reset`, probe
`-110`. Đó là lỗi dây/nguồn, không phải lỗi phần mềm — xem mục 4.

## 1. RPi4 ↔ module MCP2515 (TJA1050, thạch anh 8 MHz)

| Chân Pi (header 40 chân) | Tín hiệu | Chân module | Ghi chú |
|---|---|---|---|
| 1 | 3V3 | VCC | **3,3 V, không phải 5 V** — xem cảnh báo dưới |
| 6 | GND | GND | |
| 19 | GPIO10 / SPI0 MOSI | SI | |
| 21 | GPIO9 / SPI0 MISO | SO | đảo SI/SO là lỗi hay gặp nhất |
| 23 | GPIO11 / SPI0 SCLK | SCK | |
| 24 | GPIO8 / SPI0 CE0 | CS | CE0 (chân 24), **không** phải CE1 (chân 26) |
| 22 | GPIO25 | INT | |

> **Cảnh báo 5 V.** Module bán sẵn cấp chung VCC cho MCP2515 và TJA1050. Cấp 5 V
> thì chân SO và INT đẩy 5 V vào GPIO9/GPIO25 — GPIO của Pi không chịu 5 V.
> Cấp 3,3 V cho cả module là an toàn cho Pi; TJA1050 chạy dưới định mức nhưng đủ
> cho bus 2 nút, dây ngắn trên bàn. Trước khi lên xe: tách nguồn (MCP2515 3,3 V,
> TJA1050 5 V) theo ADR-0004.

## 2. Bus CAN: MCP2515 ↔ transceiver phía ESP32-C3

ESP32-C3 có bộ điều khiển CAN (TWAI) nhưng **không có transceiver** — cần một
module transceiver 3,3 V (SN65HVD230 / VP230). Không dùng được module MCP2515
thứ hai cho việc này: module đó không đưa chân TXD/RXD của TJA1050 ra ngoài.

| Module MCP2515 | Dây | Module SN65HVD230 |
|---|---|---|
| CANH (cầu đấu H) | xoắn đôi, < 50 cm | CANH |
| CANL (cầu đấu L) | xoắn đôi | CANL |

Điện trở kết cuối: bus chỉ có 2 nút và mỗi module đã có sẵn 120 Ω → tổng 60 Ω,
đúng chuẩn. **Không** cắm thêm điện trở.

## 3. ESP32-C3

| ESP32-C3 | Nối tới | Ghi chú |
|---|---|---|
| 3V3 | SN65HVD230 3V3 | |
| GND | SN65HVD230 GND **và GND của Pi** | mass chung là bắt buộc (ADR-0004) |
| GPIO4 (TWAI TX) | SN65HVD230 CTX (chân D) | |
| GPIO5 (TWAI RX) | SN65HVD230 CRX (chân R) | |
| GPIO6 | còi, qua transistor | mức 1 = kêu |
| GPIO7 | LED, qua điện trở 330 Ω xuống GND | mức 1 = sáng |
| USB-C | nguồn 5 V | |

**Còi phải là loại ACTIVE** (có mạch dao động bên trong): firmware chỉ bật/tắt
mức logic (`gpio_set_level`), không phát xung PWM, nên còi passive sẽ im lặng.
Không cấp còi thẳng từ GPIO (chỉ ~20 mA): GPIO6 → điện trở 1 kΩ → cực B của
NPN (S8050/2N2222); E → GND; C → chân âm của còi; chân dương còi → 5 V (chân
5V/VBUS của board ESP32-C3). Module còi 3 chân loại "kích mức thấp" sẽ chạy
NGƯỢC (kêu khi không có cảnh báo) — dùng loại kích mức cao hoặc mạch NPN trên.

Đèn cảnh báo lớn hơn một LED (đèn 12 V trên xe): dùng MOSFET logic-level hoặc
relay, không nối trực tiếp.

## 4. Kiểm tra sau khi đấu

1. Đo bằng đồng hồ: VCC module MCP2515 = 3,3 V; GND Pi ↔ GND ESP32 thông mạch;
   giữa CANH và CANL (đã tắt nguồn) ≈ 60 Ω.
2. Khởi động lại Pi, rồi:
   ```bash
   adb -s 10.42.0.193:5555 shell 'dmesg | grep -i mcp251x'
   ```
   Đúng là: `mcp251x spi0.0 can0: MCP2515 successfully initialized.`
   Vẫn `didn't enter in conf mode` → kiểm lại SI/SO, CS (chân 24) và nguồn 3,3 V.
3. ```bash
   adb -s 10.42.0.193:5555 shell ip -details link show can0
   ```
   Đúng là: `state UP`, `bitrate 500000`, `ERROR-ACTIVE`.
4. Trên app: thẻ tài xế hiện chip **"Còi sẵn sàng"** (bit CAN của DMS_STATUS).
5. Cổng serial của ESP32-C3: frame `0x18FFD010` tới đều 10 lần/giây; nhắm mắt
   ~6 giây trước camera thì còi và đèn bật.

## 5. Nguồn và tản nhiệt

- RPi4: nguồn 5 V / 3 A chính hãng. Không cấp từ cổng USB của màn hình.
- Pi đo được **83,75 °C** khi chạy dmsd + giao diện (2026-10-08), sát ngưỡng tự
  hạ xung ~85 °C. Gắn tản nhiệt và quạt 5 V: dây đỏ quạt → chân 4 (5 V), dây
  đen → chân 14 (GND).
