# ADR-0003: RGB-only cho v1, không dùng camera IR

## Status

Accepted (QĐ-3, handoff mục 3 — đã chốt 2026-08-31)

## Context

Vấn đề suốt đêm là điểm yếu kinh điển của DMS dùng camera thường. Hai lựa chọn trong plan gốc xung đột với nhau:

- BOM hiện tại **không có** camera NoIR lẫn đèn 850 nm — không có gì để chụp ảnh IR ở v1.
- **MRL Eye** (dataset tốt nhất cho eye-state/PERCLOS, 84.898 crops) là dataset **ảnh IR**. Train trên IR rồi suy luận trên RGB là **domain mismatch** — model sẽ sụp khi gặp ảnh RGB thật.

## Decision

**v1 dùng RGB-only.** Không đưa camera IR/NoIR + đèn 850 nm vào v1.

- **MRL Eye (IR) chỉ dùng làm dataset phụ** (kèm cảnh báo domain gap rõ ràng khi train), không phải nguồn dữ liệu chính; dữ liệu chính lấy từ các dataset RGB/dashcam (YawDD, NTHU-DDD phần RGB).
- Ghi rõ vào **README phần Limitations**: ban đêm là hạn chế đã biết của v1.

## Consequences

**Thuận:**
- BOM giữ nguyên (không thêm camera NoIR, không thêm mạch đèn 850 nm + quang trở/điều khiển đèn), giữ đường găng phần cứng gọn.
- Tránh domain mismatch: model train và suy luận cùng một miền ảnh (RGB).

**Đánh đổi (nêu rõ):**
- **Không hoạt động trong tối.** Khi lái ban đêm, EAR/PERCLOS suy giảm độ tin cậy nghiêm trọng; hệ thống có thể bỏ sót buồn ngủ hoặc báo nhiễu. Đây là hạn chế đã biết và được công khai của v1 — KHÔNG tuyên bố v1 dùng được 24/7.
- V1 không đạt yêu cầu loại-approval kiểu GSR-2/DDAW (các chuẩn này yêu cầu hoạt động cả ban đêm); đó là mục tiêu của phiên bản sau (nếu có).

## Alternatives considered

| Phương án | Lý do loại / ghi chú |
|---|---|
| Camera NoIR + đèn 850 nm (v1) | BOM không có; thêm phần cứng → kéo dài đường găng, cần hoá nghiệm optomechanical |
| Train trên MRL Eye (IR) rồi chạy RGB | Domain mismatch — model mắt nhắm/mở hoạt động sai trên RGB thật |
| Trì hoãn v1 chờ phần cứng IR | Chặn toàn bộ Phase 2/3/4 vì phần cứng không có sẵn; không chấp nhận cho lộ trình prototype |
