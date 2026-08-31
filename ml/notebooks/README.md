# Notebook Kaggle P100 — train eye-state & yawn cho DMS

`kaggle_p100_train.ipynb` chạy toàn bộ đường ống ML trên GPU P100 của Kaggle:
manifest theo subject (Task 1.1) → train eye-state + yawn (Task 1.2/1.3) →
export FP32 → ONNX → SavedModel → INT8 TFLite (Task 1.4) → **cổng chất lượng
F1** → đóng gói artifact. Notebook là điểm bàn giao cho người dùng: agent viết,
**người dùng thêm dataset và bấm chạy**.

## 1. Dataset cần thêm (Add Input trong Kaggle)

| Dataset | Dùng cho | Link Kaggle | Ghi chú |
|---|---|---|---|
| **MRL Eye Dataset** | eye-state (24×24 xám) | https://www.kaggle.com/datasets/prasu11/mrl-eye-dataset (hoặc bản mirror tương đương — tìm "MRL Eye Dataset") | ⚠️ **Ảnh IR** — chỉ là dataset PHỤ, xem cảnh báo mục 5 |
| **YawDD** (Yawning Detection Dataset) | yawn (64×64 RGB, crop miệng) | https://www.kaggle.com/datasets/seranet/yawdd (hoặc bản có sẵn crop miệng tương đương) | Nếu tải bản gốc: tự cắt ROI miệng từ video frame thành `{open,yawn}/<subject>_*.png` |
| **NTHU-DDD** (phần RGB) | mở rộng yawn/eye-state (tùy chọn) | KHÔNG có bản public trên Kaggle — **cần xin quyền tác giả** (form tại trang dự án NTHU-DDD, lab NTHU) | Chỉ thêm khi đã được cấp; nếu không có vẫn chạy được với 2 dataset trên |

Sau khi tải về, tạo Kaggle Dataset cho từng dataset và **Add Input** vào
notebook, rồi sửa biến `MRL_ROOT` / `YAWDD_ROOT` ở Cell 2 cho khớp đường dẫn
mount thực tế (`/kaggle/input/<tên-dataset>/...`).

## 2. Cách bật GPU P100

1. Mở notebook trên Kaggle (File → Import Notebook nếu tải file `.ipynb` về rồi upload).
2. Bảng bên phải → **Settings** → **Accelerator** → chọn **GPU P100**.
3. Save version / chạy lại để accelerator áp dụng.
4. Cell 2 có khối assert tự kiểm: nếu `torch.cuda.is_available()` là `False`
   notebook **dừng ngay** với thông báo nhắc bật GPU; nếu GPU không phải P100
   (ví dụ T4×2) sẽ in cảnh báo rằng thời gian sẽ khác dự kiến — vẫn chạy được.

## 3. Thời gian dự kiến mỗi head (trên P100)

- **Eye-state (EyeStateNet, 24×24 xám, model nhỏ):** khoảng **30–60 phút**
  toàn bộ (25 epoch + early stop patience 5 + export INT8).
- **Yawn (MobileNetV3-Small pretrained, 64×64):** khoảng **2–4 giờ** toàn bộ;
  phần export INT8 với representative dataset 300 ảnh mất thêm ~10–20 phút.
- Budget session Kaggle P100 là ~9 giờ/lần chạy (30 giờ/tuần) — một lần chạy
  trọn notebook là vừa, nhưng đừng chạy lại toàn bộ chỉ để chỉnh 1 cell sau cùng.

## 4. Cách tải artifact về

1. Sau khi notebook chạy xong Cell 8, mở phiên bản đã commit (Save Version) →
   tab **Output** (hoặc panel Output bên phải của phiên đang chạy).
2. Tải 3 tệp về:
   - `eye_state_int8.tflite`
   - `yawn_int8.tflite`
   - `metrics.json`
3. Đặt vào **`native/models/`** của repo (đây là đường dẫn Phase 2/3 sẽ vendor
   vào cây AOSP). `metrics.json` giữ lại để đối chiếu F1 gate khi review.
4. `.pt` checkpoint gốc cũng nằm trong Output (`*_best.pt`) — tải về nếu cần
   huấn luyện lại; native chỉ cần `.tflite`.

## 5. CẢNH BÁO DOMAIN — MRL Eye là ảnh IR (ADR-0003)

- **MRL Eye là dataset ảnh hồng ngoại (IR).** v1 của DMS là **RGB-only**
  (QĐ-3, `docs/architecture/adr/0003-rgb-only-v1.md`): BOM không có camera
  NoIR lẫn đèn 850 nm.
- **F1 trên MRL KHÔNG đại diện hiệu năng RGB trong xe.** Model train trên IR
  rồi suy luận trên RGB là domain mismatch — MRL Eye chỉ dùng làm **dataset
  phụ** để giữ đường ống và threshold-swept F1 hoạt động, không phải nguồn
  dữ liệu chính.
- **Luôn báo cáo F1 riêng cho từng nguồn** (MRL-IR, YawDD-RGB, …) — không gộp,
  không dẫn số F1 MRL như số hiệu năng sản phẩm. `metrics.json` và log của
  notebook đã tách theo nguồn để tiện việc này.
- Hệ quả đã ghi rõ trong ADR-0003: **v1 không hoạt động trong tối** — hạn chế
  đã biết, không tuyên bố dùng được 24/7.

## Ghi chú kỹ thuật

- Notebook cần package `dms_ml`: cách A — git clone repo và `sys.path.insert`
  tới `ml/src`; cách B — tạo Kaggle Dataset chứa thư mục `dms_ml/` (từ
  `ml/src/`) rồi Add Input. Cell 1 tự dò và dừng nếu không tìm thấy.
- Nếu `onnx2tf` lỗi do lệch phiên bản, pin: `!pip install -q
  "onnx==1.16.*" "onnx2tf==1.26.*" "tensorflow==2.17.*"` (Kaggle image đã có
  TensorFlow/torch sẵn; chỉ thêm các gói export).
- Split là **subject-disjoint** (một người không nằm cả train lẫn val) —
  tuyệt đối không đổi sang split theo ảnh.
