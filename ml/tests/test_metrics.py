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


def _naive_best_f1(y_true, y_prob):
    """Bản tham chiếu O(n^2) — chính là cài đặt cũ, giữ lại làm chuẩn so sánh."""
    from sklearn.metrics import f1_score
    best_thr, best = None, 0.0
    for thr in np.unique(y_prob):
        pred = (y_prob >= thr).astype(int)
        if pred.all():
            continue
        f1 = f1_score(y_true, pred, zero_division=0)
        if best_thr is None or f1 > best:
            best, best_thr = f1, float(thr)
    return best_thr, float(best)


def test_matches_the_naive_sweep_on_random_data():
    # Bản vector hoá phải cho ĐÚNG cặp (ngưỡng, F1) như vòng lặp cũ, kể cả cách
    # phá hoà: ngưỡng NHỎ NHẤT trong số các ngưỡng cùng F1 cao nhất.
    rng = np.random.default_rng(7)
    for trial in range(20):
        n = int(rng.integers(4, 200))
        y = rng.integers(0, 2, n)
        if y.sum() == 0:                      # không có mẫu dương -> hàm phải raise
            continue
        p = np.round(rng.random(n), 2)        # làm tròn để cố tình tạo trùng lặp
        assert best_f1_threshold(y, p) == pytest.approx(_naive_best_f1(y, p)), trial


def test_tie_breaks_on_the_lowest_threshold():
    # Hai ngưỡng cho cùng F1=1.0; hợp đồng cũ trả về cái nhỏ hơn (recall an toàn
    # hơn cho cảnh báo buồn ngủ). Vector hoá dễ vô tình trả về argmax cuối cùng.
    y = np.array([0, 1, 1])
    p = np.array([0.1, 0.6, 0.9])
    thr, f1 = best_f1_threshold(y, p)
    assert f1 == 1.0
    assert thr == pytest.approx(0.6)


def test_sweep_stays_fast_on_a_realistic_val_set():
    # Tập val thật ~17k ảnh, gọi mỗi epoch x 25 epoch x 2 head. Vòng lặp Python
    # cũ mất hàng chục giây mỗi lần gọi và ăn hết ngân sách 9h của Kaggle.
    import time
    rng = np.random.default_rng(0)
    n = 17_000
    y = rng.integers(0, 2, n)
    p = rng.random(n)
    t0 = time.perf_counter()
    best_f1_threshold(y, p)
    assert time.perf_counter() - t0 < 1.0, "quét ngưỡng quá chậm cho vòng train"


def test_raises_when_val_has_no_positive_sample():
    # Toàn nhãn âm: mọi F1 = 0, không có điểm vận hành nào có nghĩa. Trả về một
    # ngưỡng bất kỳ ở đây nghĩa là deploy với ngưỡng chưa từng được đo.
    y = np.zeros(5, dtype=int)
    p = np.linspace(0.1, 0.9, 5)
    with pytest.raises(ValueError):
        best_f1_threshold(y, p)


# --- Chốt ngưỡng ở GIỮA vùng phẳng, không ở mép -------------------------------
#
# Đường cong F1 theo ngưỡng gần đỉnh gần như phẳng, nên argmax bị nhiễu chi phối:
# trên Kaggle, ngưỡng val tốt nhất của head yawn nhảy 0.216 -> 0.719 qua các
# epoch trong khi val F1 chỉ dao động 0.965-0.975. Lấy mép dưới của vùng phẳng
# thì test rơi vào recall = 1.0000 và một dịch chuyển logit tí xíu (INT8) đủ đẩy
# thêm hàng chục âm tính qua ngưỡng.

def test_plateau_centering_moves_the_threshold_off_the_edge():
    # Hai lớp chồng lấn nhẹ — đúng hình dạng của val thật, nơi cả một dải ngưỡng
    # cho F1 chênh nhau chưa tới 0.01. tol=0 dừng ở mép dưới (ngưỡng thấp nhất
    # trong các ngưỡng hoà nhau, tức thiên recall tối đa); tol>0 phải kéo lên.
    rng = np.random.default_rng(5)
    y = np.r_[np.ones(60, int), np.zeros(60, int)]
    p = np.r_[rng.normal(0.62, 0.18, 60), rng.normal(0.38, 0.18, 60)].clip(0.01, 0.99)
    edge, f1_edge = best_f1_threshold(y, p)
    mid, f1_mid = best_f1_threshold(y, p, plateau_tol=0.02)
    assert mid > edge, "tol > 0 phải đẩy ngưỡng ra khỏi mép recall của vùng phẳng"
    assert f1_mid >= f1_edge - 0.02


def test_plateau_tol_zero_keeps_the_old_contract_exactly():
    rng = np.random.default_rng(11)
    for _ in range(20):
        n = int(rng.integers(4, 200))
        y = rng.integers(0, 2, n)
        if y.sum() == 0:
            continue
        p = np.round(rng.random(n), 2)
        assert best_f1_threshold(y, p, plateau_tol=0.0) == pytest.approx(
            best_f1_threshold(y, p))


def test_plateau_threshold_never_costs_more_f1_than_the_tolerance():
    rng = np.random.default_rng(3)
    tol = 0.01
    for _ in range(30):
        n = int(rng.integers(20, 400))
        y = rng.integers(0, 2, n)
        if y.sum() == 0:
            continue
        p = rng.random(n)
        _, best = best_f1_threshold(y, p)
        _, got = best_f1_threshold(y, p, plateau_tol=tol)
        assert got >= best - tol - 1e-12


def test_negative_plateau_tol_is_refused():
    y = np.array([0, 1, 1])
    p = np.array([0.1, 0.6, 0.9])
    with pytest.raises(ValueError, match="plateau_tol"):
        best_f1_threshold(y, p, plateau_tol=-0.01)
