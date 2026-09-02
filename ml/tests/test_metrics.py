import numpy as np
import pytest

from dms_ml.training.metrics import best_f1_threshold

def test_picks_threshold_maximising_f1_not_default_half():
    y = np.array([0, 0, 0, 0, 1, 1])
    p = np.array([0.05, 0.10, 0.15, 0.20, 0.30, 0.35])   # lớp dương điểm thấp
    thr, f1 = best_f1_threshold(y, p)
    assert f1 == 1.0
    assert 0.20 < thr <= 0.30

def test_raises_when_no_valid_operating_point_exists():
    # Xác suất hằng số: ngưỡng ứng viên duy nhất là 0.0, và nó dự đoán TOÀN
    # dương — điểm suy biến duy nhất. Tên cũ của test này nói "không dự đoán
    # dương nào", ngược hẳn với thứ nó thật sự kiểm, và nó chứng thực cho
    # đường trả về (0.5, 0.0) với ngưỡng 0.5 chưa hề được thử.
    y = np.array([0, 0, 1])
    p = np.array([0.0, 0.0, 0.0])
    with pytest.raises(ValueError):
        best_f1_threshold(y, p)


def test_raises_when_probabilities_are_empty():
    with pytest.raises(ValueError):
        best_f1_threshold(np.array([]), np.array([]))
