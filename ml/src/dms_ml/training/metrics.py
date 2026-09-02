import numpy as np
from sklearn.metrics import f1_score

def best_f1_threshold(y_true: np.ndarray, y_prob: np.ndarray) -> tuple[float, float]:
    """Quét ngưỡng trên tập val. Dùng 0.5 cứng là sai khi lớp mất cân bằng.

    Raises:
        ValueError: khi phép quét không tìm được điểm vận hành hợp lệ nào —
            tập rỗng, xác suất hằng số, hoặc val không có mẫu dương. Trả về
            0.5 trong những trường hợp đó là tệ hơn hẳn: 0.5 chưa từng được
            thử trên dữ liệu này, nên model sẽ được triển khai với một ngưỡng
            tuỳ tiện mà không ai biết.
    """
    if y_true.size == 0 or y_prob.size == 0:
        raise ValueError("best_f1_threshold cần tập val khác rỗng")
    best_thr, best = None, 0.0
    for thr in np.unique(y_prob):
        pred = (y_prob >= thr).astype(int)
        if pred.all():  # degenerate: mọi mẫu đều dương -> không phải điểm vận hành hợp lệ
            continue
        f1 = f1_score(y_true, pred, zero_division=0)
        if best_thr is None or f1 > best:
            best, best_thr = f1, float(thr)
    if best_thr is None:
        raise ValueError(
            "không có ngưỡng nào cho điểm vận hành hợp lệ; kiểm tra lại tập val "
            "(xác suất hằng số, hoặc không có mẫu dương nào)"
        )
    return best_thr, float(best)
