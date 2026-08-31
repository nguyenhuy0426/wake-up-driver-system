import numpy as np
from dms_ml.training.metrics import best_f1_threshold

def test_picks_threshold_maximising_f1_not_default_half():
    y = np.array([0, 0, 0, 0, 1, 1])
    p = np.array([0.05, 0.10, 0.15, 0.20, 0.30, 0.35])   # lớp dương điểm thấp
    thr, f1 = best_f1_threshold(y, p)
    assert f1 == 1.0
    assert 0.20 < thr <= 0.30

def test_returns_zero_f1_when_no_positive_predicted():
    y = np.array([0, 0, 1])
    p = np.array([0.0, 0.0, 0.0])
    _, f1 = best_f1_threshold(y, p)
    assert f1 == 0.0
