import numpy as np
from sklearn.metrics import f1_score

def best_f1_threshold(y_true: np.ndarray, y_prob: np.ndarray) -> tuple[float, float]:
    """Quét ngưỡng trên tập val. Dùng 0.5 cứng là sai khi lớp mất cân bằng."""
    candidates = np.unique(y_prob)
    best_thr, best = 0.5, 0.0
    for thr in candidates:
        pred = (y_prob >= thr).astype(int)
        if pred.all():  # degenerate: mọi mẫu đều dương -> không phải điểm vận hành hợp lệ
            continue
        f1 = f1_score(y_true, pred, zero_division=0)
        if f1 > best:
            best, best_thr = f1, float(thr)
    return best_thr, float(best)
