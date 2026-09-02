# ADR-0004: Module MCP2515 dùng thạch anh 8 MHz + TJA1050, cấp nguồn 3,3 V

## Status

Accepted (chốt 2026-09-02, đóng lại rủi ro M4 của handoff 2026-08-31)

## Context

Plan gốc thiết kế quanh module 3,3 V / SN65HVD230 / thạch anh 16 MHz, và `config.txt`
đã được ghi `oscillator=16000000` từ phiên kernel. Nhưng M4 đã cảnh báo: đa số module
MCP2515 bán sẵn là loại **5 V / TJA1050 / 8 MHz**. Người dùng chốt mua đúng loại phổ
biến này, nên thiết kế phải chạy theo linh kiện thật chứ không ngược lại.

Hai vấn đề độc lập phát sinh, và chúng khác bản chất nhau:

1. **Tần số thạch anh.** MCP2515 suy ra bit timing từ dao động ngoài. Khai `16000000`
   cho một module 8 MHz thì `can0` vẫn `UP` bình thường nhưng chạy **250 kbps thay vì
   500 kbps**. Không có thông báo lỗi nào; triệu chứng nhìn y hệt lỗi đấu dây, và đây
   là loại lỗi tốn nhiều giờ dò dây oan nhất.

2. **Mức điện áp.** GPIO của RPi4 là 3,3 V và **không chịu được 5 V**. Module rẻ phổ
   biến cấp chung một chân VCC cho cả MCP2515 lẫn TJA1050. Nếu cấp 5 V vào chân đó thì
   MCP2515 cũng chạy 5 V, nên chân SO (MISO) và INT của nó đẩy mức 5 V thẳng vào GPIO9
   và GPIO25 của Pi. Đó là đường hỏng Pi, không phải rủi ro lý thuyết.

Ràng buộc nguồn của hai chip xung đột nhau: MCP2515 chấp nhận 2,7–5,5 V, còn TJA1050
yêu cầu 4,75–5,25 V. Không có một mức nguồn chung nào vừa an toàn cho Pi vừa đúng
datasheet cho cả hai.

## Decision

**`oscillator=8000000`** trong `device/brcm/rpi4/boot/config.txt`. Kernel đã bật
`CONFIG_CAN_CALC_BITTIMING=y` nên `ip link set can0 type can bitrate 500000` tự tính
lại bit timing từ con số này; không cần khai tay `tq/prop_seg/phase_seg`.

**Cấp nguồn toàn module ở 3,3 V cho giai đoạn bring-up trên bàn.** Chọn theo thứ tự
ưu tiên: an toàn cho Pi trước, đúng datasheet transceiver sau.

- MCP2515 ở 3,3 V là **trong dải cho phép** — mọi ngõ ra về Pi đều 3,3 V, Pi an toàn tuyệt đối.
- TJA1050 ở 3,3 V là **dưới ngưỡng datasheet** (tối thiểu 4,75 V). Biên độ vi sai và
  biên nhiễu giảm. Chấp nhận được với bus 2 nút, dây ngắn (< 50 cm) trên bàn thí nghiệm.

**Trước khi thử trên xe hoặc kéo bus dài hơn, phải chuyển sang cấu hình tách nguồn:**
cắt đường mạch nối Vdd của MCP2515 với VCC của TJA1050, cấp MCP2515 3,3 V và TJA1050
5 V. Khi đó nếu bus chập chờn thì thêm đệm `74AHCT1G125` trên đường TXD — AHCT có
ngưỡng vào kiểu TTL (VIH 2,0 V) nên nhận sạch mức 3,3 V, giải quyết đúng chỗ vênh còn lại.

**Điện trở kết cuối:** bus chỉ có 2 nút, mỗi module đã có sẵn 120 Ω on-board → tổng 60 Ω,
đúng chuẩn. **Không** cắm thêm điện trở nào nữa.

**Dây mass chung giữa RPi4 và ESP32-C3 là bắt buộc.** CAN là tín hiệu vi sai nhưng vẫn
cần điểm tham chiếu common-mode; thiếu dây mass thì bus hoạt động chập chờn theo cách
rất khó chẩn đoán.

## Consequences

**Thuận:**
- Mua được linh kiện phổ biến, rẻ, không phải chờ hàng đặt.
- Bring-up không cần sửa mạch, không cần mỏ hàn — cắm là chạy.
- GPIO của Pi an toàn tuyệt đối ở mọi thời điểm.

**Đánh đổi (nêu rõ):**
- TJA1050 chạy dưới áp định mức trong giai đoạn bring-up. **Không được** mang cấu hình
  3,3 V này lên xe hay ra bus dài — phải tách nguồn trước.
- Ở 8 MHz, 500 kbps ứng với 16 time quantum mỗi bit, nên chỗ đặt sample point kém linh
  hoạt hơn so với 16 MHz. Vẫn thừa cho 500 kbps; nhưng 1 Mbps thì 8 MHz là không đủ —
  nếu sau này cần nâng tốc độ bus thì phải đổi thạch anh.
- `DMS_Project_Plan.md` vẫn còn ghi 16 MHz / SN65HVD230 ở phần BOM và sơ đồ đấu dây;
  sẽ vá chung trong Task 5.3. **Cho tới lúc đó, ADR này là nguồn sự thật.**

## Alternatives considered

| Phương án | Lý do loại / ghi chú |
|---|---|
| Cấp 5 V toàn module, nối thẳng vào Pi | **Làm hỏng Pi.** MISO và INT đẩy 5 V vào GPIO không chịu 5 V. Loại thẳng. |
| Cấp 5 V toàn module + level shifter 2 chiều (TXS0108E) cho cả 5 đường SPI/INT | Đúng datasheet mọi chỗ, nhưng thêm 5 đường dịch mức và một điểm hỏng nữa cho giai đoạn mới bring-up. Để dành nếu tách nguồn vẫn không đủ. |
| Tách nguồn ngay từ đầu (MCP2515 3,3 V / TJA1050 5 V) | Đúng hơn về điện, nhưng phải cắt mạch trước cả lần chạy thử đầu tiên. Đẩy sang mốc trước khi thử trên xe. |
| Đổi sang module SN65HVD230 3,3 V | Sạch nhất về điện, nhưng người dùng đã chốt mua loại TJA1050 phổ biến. |
