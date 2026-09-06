# ml/src/dms_ml/export/gate.py
import numpy as np


# Sàn F1 tuyệt đối cho một head được phép xuất xưởng. Trên tập nhị phân của DMS,
# tỉ lệ lớp dương nằm quanh 0.33 nên F1 của phép đoán mò rơi vào ~0.50; 0.75 là
# mức thấp nhất còn cách xa vùng đó mà vẫn dưới mục tiêu thực tế (eye ~0.95,
# yawn ~0.85). Head nào có lý do chính đáng để đặt bar khác thì truyền min_f1.
DEFAULT_MIN_F1 = 0.75


def bootstrap_f1_drop(y_true, prob_fp32, prob_int8, thr_fp32: float,
                      thr_int8: float, n_boot: int = 2000,
                      seed: int = 0) -> tuple[float, float, float]:
    """Khoảng tin cậy 95% cho độ tụt F1 (FP32 - INT8), lấy mẫu lại CÓ GHÉP CẶP.

    Ngân sách `max_drop = 0.02` là một lằn ranh trên một ước lượng điểm, nhưng
    fold test của head yawn chỉ có 642 mẫu / 180 dương: một âm tính lật qua
    ngưỡng đã làm F1 đổi ~0.0017, nên 0.02 chỉ bằng khoảng 12 mẫu — nhỏ hơn sai
    số lấy mẫu của chính phép đo. Lần chạy Kaggle FAIL ở độ tụt 0.029, tức
    khoảng 12 âm tính biên: không phân biệt được với nhiễu.

    Lấy mẫu lại phải GHÉP CẶP — cùng một tập chỉ số cho cả hai model — vì hai
    phép đo chạy trên đúng những tấm ảnh đó. Lấy mẫu độc lập hai bên sẽ cộng
    thêm phương sai giữa các fold vào một đại lượng vốn chỉ nói về chênh lệch
    giữa hai model, và cho ra khoảng tin cậy rộng vô nghĩa.
    """
    y = np.asarray(y_true).ravel()
    a = np.asarray(prob_fp32, dtype=np.float64).ravel()
    b = np.asarray(prob_int8, dtype=np.float64).ravel()
    if not (y.size == a.size == b.size):
        raise ValueError(f"lệch độ dài: {y.size} nhãn, {a.size} FP32, {b.size} INT8")
    if y.size == 0:
        raise ValueError("bootstrap cần tập test khác rỗng")
    pred_a = (a >= float(thr_fp32)).astype(np.int8)
    pred_b = (b >= float(thr_int8)).astype(np.int8)
    pos = (y == 1).astype(np.int8)

    # Sinh chỉ số theo lô: fold test của head eye có 10392 mẫu, dựng thẳng ma
    # trận 2000 x 10392 chỉ số int64 là 166 MB chỉ để rồi vứt đi.
    rng = np.random.default_rng(seed)
    per_chunk = max(1, 4_000_000 // y.size)
    parts, remaining = [], int(n_boot)
    while remaining > 0:
        k = min(per_chunk, remaining)
        idx = rng.integers(0, y.size, size=(k, y.size))
        parts.append(_f1_rows(pos[idx], pred_a[idx]) - _f1_rows(pos[idx], pred_b[idx]))
        remaining -= k
    drops = np.concatenate(parts)
    lo, hi = np.percentile(drops, [2.5, 97.5])
    return float(drops.mean()), float(lo), float(hi)


def _f1_rows(pos: np.ndarray, pred: np.ndarray) -> np.ndarray:
    """F1 cho từng hàng của một ma trận lần-lấy-mẫu x mẫu."""
    tp = (pos & pred).sum(axis=1)
    denom = pred.sum(axis=1) + pos.sum(axis=1)
    return np.where(denom > 0, 2.0 * tp / np.maximum(denom, 1), 0.0)


def check_gate(fp32_f1: float, int8_f1: float, max_drop: float = 0.02,
               min_f1: float = DEFAULT_MIN_F1,
               drop_ci: tuple[float, float, float] | None = None) -> tuple[bool, str]:
    """Chặn export nếu lượng tử hoá làm hỏng chất lượng, HOẶC model vốn đã tồi.

    Hai điều kiện, không phải một:

    1. `fp32_f1 >= min_f1` — model FP32 phải thực sự học được gì đó. Bản cũ chỉ
       kiểm độ tụt FP32 -> INT8, nên head yawn với F1 = 0.5192 (precision 0.397
       so với tỉ lệ lớp dương 0.332 — đoán mò) đã PASS và được đóng dấu "đạt".
       Một cổng chất lượng chỉ đo độ tụt sẽ luôn cho qua một model rác ổn định.
    2. `fp32_f1 - int8_f1 <= max_drop` — lượng tử hoá không được ăn mất chất
       lượng quá ngưỡng.

    `drop_ci` là bộ ba `(trung bình, cận dưới, cận trên)` từ `bootstrap_f1_drop`.
    Truyền vào thì điều kiện 2 chuyển từ "ước lượng điểm vượt lằn ranh" sang
    "CÓ BẰNG CHỨNG độ tụt vượt ngân sách", tức cận dưới của khoảng tin cậy phải
    vượt `max_drop`. Khi khoảng tin cậy vắt qua ngân sách thì cổng cho qua kèm
    CẢNH BÁO rõ ràng: fold test quá nhỏ để chứng nhận mức `max_drop` này, đó là
    hạn chế của phép đo chứ không phải bằng chứng model tốt.

    Điều kiện 1 KHÔNG được nới theo khoảng tin cậy: sàn F1 nói model có học được
    gì không, không liên quan tới lượng tử hoá.
    """
    for name, v in (("fp32_f1", fp32_f1), ("int8_f1", int8_f1),
                    ("max_drop", max_drop), ("min_f1", min_f1)):
        # F1 ngoài [0, 1] nghĩa là chỗ gọi truyền nhầm biến (accuracy %, loss).
        # Cổng im lặng nhận vào thì con số rác đi thẳng vào metrics.json.
        if not 0.0 <= float(v) <= 1.0:
            raise ValueError(f"{name} phải trong [0, 1], nhận {v}")

    drop = fp32_f1 - int8_f1
    problems, warnings = [], []
    if fp32_f1 < min_f1:
        problems.append(
            f"F1 FP32 {fp32_f1:.3f} < sàn {min_f1:.3f} — model chưa đủ tốt để "
            f"xuất xưởng, lượng tử hoá không cứu được. Sửa dữ liệu/nhãn trước.")

    if drop_ci is None:
        drop_over_budget = drop > max_drop
        ci_note = ""
    else:
        _, ci_lo, ci_hi = (float(v) for v in drop_ci)
        drop_over_budget = ci_lo > max_drop
        ci_note = f" [KTC95% {ci_lo:+.3f}..{ci_hi:+.3f}]"
        if drop > max_drop and not drop_over_budget:
            warnings.append(
                f"CẢNH BÁO: độ tụt {drop:.3f} vượt ngân sách {max_drop:.3f} "
                f"nhưng khoảng tin cậy {ci_lo:+.3f}..{ci_hi:+.3f} vắt qua nó — "
                f"fold test quá nhỏ để phân biệt với nhiễu. Đây là hạn chế của "
                f"phép đo, KHÔNG phải bằng chứng lượng tử hoá vô hại.")
    if drop_over_budget:
        problems.append(
            f"F1 tụt {drop:.3f} > {max_drop:.3f} khi lượng tử hoá. Chuyển sang "
            f"QAT bằng tfmot.quantization.keras, hoặc giữ head này ở FP32.")

    head = "FAIL" if problems else "PASS"
    body = " | ".join(problems) if problems else (
        f"F1 FP32 {fp32_f1:.3f} >= sàn {min_f1:.3f}, tụt {drop:.3f} <= {max_drop:.3f}")
    msg = f"{head} (FP32 {fp32_f1:.3f} -> INT8 {int8_f1:.3f}){ci_note}: {body}"
    if warnings:
        msg += " || " + " ".join(warnings)
    return not problems, msg
