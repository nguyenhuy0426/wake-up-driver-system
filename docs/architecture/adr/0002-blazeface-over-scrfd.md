# ADR-0002: Detector dùng BlazeFace thay cho SCRFD-500M

## Status

Accepted (QĐ-2, handoff mục 3 — đã chốt 2026-08-31)

## Context

Plan gốc chọn SCRFD-500M làm face detector (best accuracy-per-FLOP trong lớp ~0.5 GFLOPs). Rà soát cho thấy: SCRFD **không có** `.tflite` chính thức. Dùng SCRFD kéo theo cả một khối việc chưa hề có trong WBS: xuất ONNX → chuyển TFLite → lượng tử hoá PTQ → smoke test mô hình tự chuyển đổi. Đây là blocker về chuyển đổi model, đặt trên đường găng của Phase 2.

Ngược lại, BlazeFace (short-range, dùng trong MediaPipe) có `.tflite` **chính chủ Google**, vendor thẳng vào cây được. Short-range ≤ 2 m đúng là khoảng cách camera DMS.

## Decision

Detector = **BlazeFace, file `.tflite` chính chủ Google**, vendor trực tiếp vào cây. Detector chạy **mỗi 5 frame** (chế độ tracking) hoặc khi mất track; giữa hai lần detect, mesh chạy trên ROI mở rộng từ frame trước.

## Consequences

**Thuận:**
- Xoá blocker chuyển đổi model (không cần ONNX→TFLite + PTQ tự làm), rút ngắn đường găng.
- Model có nguồn chính thức, Deterministic, dễ vendor và reproducible.

**Đánh đổi (nêu rõ):**
- **AP thấp hơn SCRFD** (SCRFD thắng về hard-face AP trong bài so sánh của plan gốc). Chấp nhận: detector chỉ chạy **mỗi 5 frame** ở chế độ tracking, sai số nhỏ của detector được mesh per-frame bù lại; lỗi detect bị che phần lớn bởi tracking.
- Nếu benchmark FPS/độ chính xác ở M3 cho kết quả xấu, có escape hatch: đổi detector sang ncnn/UltraFace trong khi giữ TFLite cho mesh (§6.2 của plan gốc).

## Alternatives considered

| Phương án | Lý do loại / ghi chú |
|---|---|
| SCRFD-500M (plan gốc) | Không có `.tflite` chính thức; kéo theo ONNX→TFLite + PTQ chưa có trong WBS — blocker |
| RetinaFace-MobileNet0.25 | Hard AP yếu (47.3), đã bị SCRFD vượt — không còn lý do chọn |
| ncnn + UltraFace | Nhanh nhất trên Pi 4 trong đo cũ (80 FPS), nhưng thêm một runtime C++ khác — để làm escape hatch, không phải lựa chọn đầu |
