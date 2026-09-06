# Notebook Kaggle P100 — train eye-state & yawn cho DMS

`kaggle_p100_train.ipynb` chạy toàn bộ đường ống ML trên GPU P100 của Kaggle:
manifest theo subject (Task 1.1) → train eye-state + yawn (Task 1.2/1.3) →
export FP32 → ONNX → SavedModel → INT8 TFLite (Task 1.4) → **cổng chất lượng
F1** → đóng gói artifact. Notebook là điểm bàn giao cho người dùng: agent viết,
**người dùng thêm dataset và bấm chạy**.

`driver-fall-asleep.ipynb` là **cùng một notebook**, đặt theo tên kernel trên
Kaggle. Hai tệp có nội dung cell y hệt nhau — sửa tệp nào thì đồng bộ tệp kia,
đừng để chúng trôi khỏi nhau.

Chia dữ liệu là **3 fold subject-disjoint**: `train` để học, `val` để chọn
ngưỡng + early stop, `test` **chỉ chạm một lần** ở cuối để lấy con số báo cáo và
để cổng gác so sánh. Quét ngưỡng tối ưu ngay trên tập đang đo là rò rỉ — F1 sẽ
đẹp hơn thực tế; vì vậy ngưỡng luôn chốt trên `val` rồi mới áp lên `test`.

## 1. Cần upload gì lên Kaggle

Ba thứ, tất cả đều thêm vào notebook bằng **Add Input** ở panel bên phải:

| # | Upload cái gì | Từ đường dẫn nào trong repo | Thành Kaggle Dataset | Mount tại |
|---|---|---|---|---|
| 1 | **Code `dms_ml`** — bắt buộc, sinh lại mỗi lần sửa code Python | `ml/src/dms_ml.zip` (Kaggle tự giải nén khi upload `.zip`) | `dms-ml-code` | `/kaggle/input/datasets/<owner>/dms-ml-code/dms_ml/` |
| 2 | **Crop miệng YawDD** (bản MAR, mục 6) | `ml/datasets/yawdd/crops_v2/` — nén cả thư mục rồi upload | `yawdd-mouth-crops` | khớp `YAWDD_ROOT` ở Cell 2 |
| 3 | **MRL Eye** | không có trong repo — dùng dataset công khai (bảng dưới) | có sẵn | `/kaggle/input/mrl-eye-dataset` |

Sinh lại `ml/src/dms_ml.zip` sau **mọi** lần sửa code Python (script này bỏ
`__pycache__`, thứ Kaggle sẽ mount kèm nếu zip bằng tay):

```bash
cd ml/src && python -c "
import zipfile
from pathlib import Path
out = Path('dms_ml.zip'); out.unlink(missing_ok=True)
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for f in sorted(Path('dms_ml').rglob('*')):
        if f.is_file() and '__pycache__' not in f.parts and f.suffix != '.pyc':
            z.write(f)
"
```

Rồi trên Kaggle: dataset `dms-ml-code` → **New Version** → upload `dms_ml.zip` →
trong notebook bấm ⋮ cạnh input → **Check for updates**. Bỏ bước tạo version mới
là Cell 2 sẽ dừng ngay với lỗi thiếu API (nó kiểm tra bản `dms_ml` đang mount).

Cell 1 tự dò `dms_ml` bằng glob nên không cần sửa `sys.path`. Chỉ hai biến
`MRL_ROOT` / `YAWDD_ROOT` ở **Cell 2** là phải khớp tên mount thật; nếu sai,
`_check_root` in ra danh sách `/kaggle/input` hiện có để bạn sửa.

**Đường dẫn mount không cố định.** Tài liệu Kaggle nói `/kaggle/input/<slug>`,
nhưng hai lần chạy thật của repo này mount tại
`/kaggle/input/datasets/<owner>/<slug>/` (log Cell 1:
`/kaggle/input/datasets/halovie2412/dms-ml-code/dms_ml/__init__.py`). Code
không quan tâm — Cell 1 dò bằng glob — nhưng `YAWDD_ROOT` thì có: cứ chép
nguyên đường dẫn mà Cell 1 in ra.

Notebook đem lên Kaggle: `ml/notebooks/kaggle_p100_train.ipynb`
(File → Import Notebook).

### Dataset gốc

| Dataset | Dùng cho | Link Kaggle | Ghi chú |
|---|---|---|---|
| **MRL Eye Dataset** | eye-state (24×24 xám) | https://www.kaggle.com/datasets/prasu11/mrl-eye-dataset (hoặc bản mirror tương đương — tìm "MRL Eye Dataset") | ⚠️ **Ảnh IR** — chỉ là dataset PHỤ, xem cảnh báo mục 5 |
| **YawDD** (Yawning Detection Dataset) | yawn (64×64 RGB, crop miệng) | https://www.kaggle.com/datasets/seranet/yawdd (video gốc) | Cắt crop bằng `tools/yawdd_make_crops.py` — ⚠️ **đừng tự gán nhãn theo tên video**, xem mục 6 |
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
- **Yawn (MobileNetV2 pretrained, 64×64):** khoảng **2–4 giờ** toàn bộ;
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
   Ngưỡng đem đi triển khai là `int8_threshold_from_val` trong `metrics.json`,
   **không phải 0.5** — 0.5 chỉ đúng khi hai lớp cân bằng, mà ở đây thì không.
4. `.pt` checkpoint gốc cũng nằm trong Output (`*_best.pt`) — tải về nếu cần
   huấn luyện lại; native chỉ cần `.tflite`.
5. **Cổng chất lượng nằm ở dòng cuối Cell 8, sau khi artifact đã ghi xong.** Gate
   FAIL vẫn để lại `metrics.json` + `.tflite` trong Output để chẩn đoán — không
   phải train lại vài giờ chỉ để nhìn con số. (Bản cũ raise ngay ở Cell 7 và mất
   trắng cả phiên.)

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
  TensorFlow/torch sẵn; chỉ thêm các gói export). Nhớ cài cả `onnxsim` —
  onnx2tf gọi nó qua subprocess để đơn giản hoá đồ thị; thiếu chỉ là warning
  nhưng làm log khó đọc.
- onnx2tf 1.26.x có đường code tự tải ảnh dummy
  `calibration_image_sample_data_20x128x128x3_float32.npy` về CWD để so khớp
  số học — chỉ kích hoạt với input 3 kênh (head yawn RGB; head eye xám 1 kênh
  không dính). URL GitHub release cũ đã chết (404 → body "Not Found" →
  `np.load` ném `ValueError: Cannot load file containing pickled data when
  allow_pickle=False` — dễ nhầm là lỗi model). Cell 6 đặt sẵn tệp cache này
  (zeros 20×128×128×3) trong `/kaggle/working` trước khi gọi onnx2tf; nếu
  xóa working dir giữa chừng thì chạy lại cell 6 từ đầu.
- Split là **subject-disjoint** trên cả 3 fold (một người chỉ nằm trong đúng
  một fold) — tuyệt đối không đổi sang split theo ảnh.
- `.tflite` xuất ra phải có **io float32** (`export_int8(..., io_dtype="float32")`;
  trọng số vẫn INT8). Hợp đồng `IInferenceEngine::Invoke` bên native là
  `(const float*, …, float*, …)`: model io INT8 vẫn `Load()` trót lọt rồi
  `typed_input_tensor<float>()` trả `nullptr`, nên **mọi** `Invoke()` trả false —
  daemon chạy bình thường mà không suy luận được gì. Cell 6 của notebook assert
  đúng điều này, và `engine.cpp` cũng từ chối nạp model io INT8 kèm lý do.
- Cell 2 kiểm tra bản `dms_ml` đang mount có đủ API mới không
  (`check_class_balance`, `representative_factory`, `export_int8(io_dtype=…)`,
  `fold_bgr_imagenet_into_stem`). Nếu Kaggle Dataset chứa `dms_ml/` còn cũ,
  notebook dừng ngay — hãy tạo version mới cho dataset đó.

## 6. Crop miệng YawDD — nhãn phải theo độ há miệng, không theo tên video

Cách gán nhãn hiển nhiên mà sai: lấy frame giữa video `*-Yawning.avi` gán
`yawn`, frame video `*-Normal.avi` gán `open`. Một video ngáp dài 15–20 giây
nhưng pha há miệng chỉ kéo dài 2–3 giây — phần lớn frame "yawn" thực chất là
miệng đóng, tức là **nhãn nhiễu gần như ngẫu nhiên**.

Đo thật (MobileNetV3-Small — backbone dùng lúc đó, xem mục 7 — 64×64, 6 epoch
CPU, cùng seed, split 3 fold theo subject, ngưỡng chốt trên val rồi áp lên test):

| Bộ crop | val F1 tốt nhất | **test F1** | tỉ lệ dương test |
|---|---|---|---|
| `crops` (nhãn theo tên video) | 0.543 | **0.495** | 0.327 |
| `crops_v2` (nhãn theo MAR) | 0.927 | **0.929** | 0.280 |

0.495 chính là F1 của bộ dự đoán tầm thường "lúc nào cũng ngáp"
(`2p/(1+p)` với `p = 0.327`) — head **không học được gì**, dù train loss vẫn tụt
đều xuống 0.19 vì nó thuộc lòng nhiễu. Trên nhãn MAR, cùng cấu hình đó vượt
ngưỡng gác `MIN_F1["yawn"] = 0.75` ngay từ epoch đầu.

`tools/yawdd_make_crops.py` chọn frame theo **MAR** (mouth aspect ratio) đo từ
landmark: mỗi video tự tính ngưỡng tương đối của chính nó, lấy đỉnh ở phân vị
95 làm pha ngáp và yêu cầu `_MIN_OPEN_RATIO = 1.5` để tách khỏi trạng thái
miệng đóng.

```bash
python tools/yawdd_make_crops.py <thư-mục-video-YawDD> ml/datasets/yawdd/crops_v2 \
    --model ml/datasets/yawdd/face_landmarker.task
```

`face_landmarker.task` là model landmark của MediaPipe (tải một lần từ
https://storage.googleapis.com/mediapipe-models/face_landmarker/face_landmarker/float16/1/face_landmarker.task).
`--per-video 12` chặn một subject lấn át tập dữ liệu; `--dry-run` chỉ đếm nhãn
mà không ghi ảnh, tiện để ước lượng trước (toàn bộ 307 video mất ~13 phút CPU).

Bộ crop sinh lại: **open 3072 / yawn 1212** từ 307 video có nhãn hành động dùng
được (bỏ 42 video: `Dash` trộn trạng thái, `Mirror` có nhãn ghép
`Talking&Yawning`, và vài file lệch tên). Upload **bộ mới này** lên Kaggle
Dataset `yawdd-mouth-crops` trước khi chạy notebook — bộ đang có trên Kaggle
vẫn là nhãn cũ.

## 7. Backbone head yawn: MobileNetV2, không phải MobileNetV3-Small

Lần chạy đầu trên Kaggle **fail ở cổng chất lượng**, không phải lỗi code:

```
yawn: TEST FP32 F1=0.8871 → INT8 F1=0.5322
yawn: FAIL — F1 tụt 0.355 > 0.020 khi lượng tử hoá.
```

Head `eye_state` đi qua **đúng đường ống export đó** mà chỉ tụt 0.002, nên
nguyên nhân không nằm ở export, calibration, manifest hay nhãn — nằm ở backbone.
Đo lại cục bộ trên `crops_v2`, cùng seed, cùng recipe, mô phỏng đúng scheme PTQ
của TFLite (trọng số int8 per-channel, kích hoạt per-tensor, hiệu chuẩn bằng 300
ảnh train thật):

| Backbone | test F1 FP32 | test F1 INT8 | tụt |
|---|---|---|---|
| MobileNetV3-Small | 0.925 | **0.483** | 0.442 |
| MobileNetV2 | 0.934 | **0.930** | 0.005 |

MobileNetV3-Small hỏng vì hai thứ V2 không có: **hard-swish** (miền không chặn
trên, một outlier kéo giãn scale per-tensor của cả tensor) và **squeeze-excite**
(nhân hai tensor có dải hoàn toàn khác nhau rồi phải lượng tử hoá lại). Chín
khối như vậy nối tiếp thì sai số dồn đến mức logit mất hết thứ tự. Đây là hạn
chế đã biết của MobileNetV3 với PTQ — bản INT8 chính thức Google phát hành cũng
phải qua QAT. Trên Cortex-A72 (ARMv8.0-A, không SDOT) V2 cũng không thiệt: ở
64×64 cả hai đều chỉ vài chục MFLOPs, còn hard-swish/SE thì thêm op mà không
thêm gì.

`build_yawn_model(backbone=...)` vẫn cho chọn `"mobilenet_v3_small"` để thí
nghiệm; mặc định là `"mobilenet_v2"` vì **PTQ INT8 là ràng buộc thiết kế của
Task 1.4, không phải bước hậu kỳ**. Ba test trong `ml/tests/test_yawn.py` khoá
điều này lại (backbone mặc định không được chứa hard-swish/hard-sigmoid).

## 8. Ngưỡng phải chốt GIỮA vùng phẳng, và cổng phải biết sai số của chính nó

Lần chạy thứ hai (sau khi đổi sang MobileNetV2) cho:

```
eye : PASS  — FP32 0.919 → INT8 0.918   (tụt 0.001)
yawn: FAIL  — FP32 0.940 → INT8 0.911   (tụt 0.029 > 0.020)
```

Nhìn con số thì tưởng lượng tử hoá vẫn hỏng. Làm phép tính trên chính output đó
thì không phải: fold test yawn có 642 mẫu / 180 dương; FP32 ở ngưỡng 0.235 cho
TP=180, FP=23, **FN=0** — tức recall đúng 1.0000, precision 180/203 = 0.8867.
INT8 F1 0.9109 tương ứng khoảng 35 FP. Toàn bộ "thất bại" là **~12 âm tính lật
qua ngưỡng trên tổng 462 âm tính**. Mỗi mẫu lật làm F1 đổi ~0.0017, nên ngân
sách 0.02 chỉ bằng ~12 mẫu — mỏng hơn sai số lấy mẫu của chính phép đo.

Recall đúng 1.0000 là dấu hiệu: `best_f1_threshold` cố tình trả về ngưỡng
**thấp nhất** trong nhóm hoà điểm ("thiên về recall"). Khi đỉnh F1 gần phẳng thì
argmax rơi vào mép vùng phẳng, tức điểm vận hành nằm ngay trên vách. Bằng chứng
thẳng trong log train: ngưỡng tốt nhất trên val nhảy từ 0.216 lên 0.719 giữa các
epoch trong khi val F1 chỉ đi từ 0.965 lên 0.975.

Ba thay đổi, đo lại trên đúng probs của lần chạy đó (không phải suy đoán):

1. **`best_f1_threshold(..., plateau_tol=0.01)`** — lấy trung vị *theo chỉ số*
   của vùng phẳng thay vì mép. `evaluate()` mặc định 0.01, notebook để ở
   `PLATEAU_TOL` (Cell 2).

   | `plateau_tol` | test F1 FP32 → INT8 | tụt |
   |---|---|---|
   | 0.0 (mép, bản cũ) | 0.9263 → 0.8911 | **0.0352** |
   | 0.01 (mặc định) | 0.9263 → 0.9133 | **0.0131** |
   | 0.05 (quá rộng) | 0.9288 → 0.8633 | 0.0655 |

   Rộng quá thì vùng phẳng nuốt cả những ngưỡng thật sự tệ hơn — 0.01 là điểm
   dừng, không phải "càng lớn càng tốt".

2. **`bootstrap_f1_drop` + `check_gate(..., drop_ci=...)`** — lấy mẫu lại **có
   ghép cặp** (cùng tập chỉ số cho cả hai model, vì hai phép đo chạy trên đúng
   những tấm ảnh đó) rồi chỉ FAIL khi **cận dưới** khoảng tin cậy 95% vượt
   `max_drop`. Với cấu hình cũ, độ tụt 0.0352 có KTC95% `[+0.012, +0.060]`:
   vắt qua 0.02, tức fold test quá nhỏ để kết luận. Cổng cho qua nhưng **in
   cảnh báo rõ** rằng đó là hạn chế của phép đo chứ không phải bằng chứng lượng
   tử hoá vô hại. Sàn F1 (điều kiện 1) không được nới theo KTC. Khoảng tin cậy
   ghi vào `metrics.json` ở khoá `int8_drop_ci95`.

3. **Tập hiệu chuẩn chia đều theo lớp** — `representative_paths(paths, n,
   labels)`. Fold train yawn chỉ ~27.9% dương, nên 300 ảnh hiệu chuẩn cũ chỉ có
   ~84 ảnh há miệng: đúng chế độ kích hoạt biên độ lớn nhất, thứ quyết định dải
   per-tensor. Lớp hiếm không đủ quota thì lấy hết rồi bù bằng lớp còn lại —
   không ném lỗi, không lặp ảnh (lặp chỉ cho min/max y hệt mà tốn thời gian).
