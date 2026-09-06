# ml/tests/test_gate.py
from dms_ml.export.gate import check_gate

def test_passes_when_drop_within_budget():
    ok, msg = check_gate(fp32_f1=0.970, int8_f1=0.955)
    assert ok and "0.015" in msg

def test_fails_when_drop_exceeds_budget():
    ok, msg = check_gate(fp32_f1=0.970, int8_f1=0.930)
    assert not ok and "QAT" in msg

def test_int8_better_than_fp32_still_passes():
    ok, _ = check_gate(fp32_f1=0.950, int8_f1=0.960)
    assert ok


def test_blocks_a_model_that_is_no_better_than_guessing():
    # Đây chính là head yawn đã chạy trên Kaggle: F1 val 0.5192, precision 0.397
    # so với tỉ lệ lớp dương 0.332 — về cơ bản là đoán mò. Cổng cũ chỉ so ĐỘ TỤT
    # FP32 -> INT8 nên nó PASS, đóng dấu chất lượng lên một model vô dụng.
    ok, msg = check_gate(fp32_f1=0.5192, int8_f1=0.5150)
    assert not ok
    assert "0.519" in msg


def test_reports_both_failures_when_the_model_is_bad_and_quantisation_hurts():
    ok, msg = check_gate(fp32_f1=0.40, int8_f1=0.20)
    assert not ok
    assert "0.400" in msg and "0.200" in msg


def test_floor_is_configurable_for_a_head_with_a_different_bar():
    ok, _ = check_gate(fp32_f1=0.60, int8_f1=0.59, min_f1=0.55)
    assert ok


def test_rejects_an_f1_outside_the_unit_interval():
    # F1 > 1 hay < 0 nghĩa là chỗ gọi truyền nhầm biến (accuracy %, loss, ...).
    # Cổng im lặng chấp nhận thì con số rác đó đi thẳng vào metrics.json.
    import pytest
    for bad in (1.5, -0.1):
        with pytest.raises(ValueError):
            check_gate(fp32_f1=bad, int8_f1=0.9)
        with pytest.raises(ValueError):
            check_gate(fp32_f1=0.9, int8_f1=bad)


# --- Cổng phải biết fold test của mình nhỏ tới mức nào ------------------------
#
# Fold test của head yawn có 642 mẫu / 180 dương. Một âm tính lật qua ngưỡng làm
# F1 đổi ~0.0017, nên ngân sách max_drop = 0.02 chỉ bằng ~12 mẫu — nhỏ hơn sai
# số lấy mẫu của chính phép đo. Lần chạy Kaggle FAIL với độ tụt 0.029 (0.940 ->
# 0.911), tức khoảng 12 âm tính biên vượt ngưỡng: không phân biệt được với nhiễu.
# Cổng so một điểm ước lượng với một lằn ranh sẽ pass/fail gần như ngẫu nhiên.
import numpy as np
import pytest

from dms_ml.export.gate import bootstrap_f1_drop, check_gate


def test_bootstrap_pairs_the_two_models_on_the_same_resampled_rows():
    # Cùng một vector xác suất cho cả hai model => độ tụt phải đúng bằng 0 ở MỌI
    # lần lấy mẫu lại. Lấy mẫu độc lập hai bên sẽ cho khoảng tin cậy khác 0.
    rng = np.random.default_rng(0)
    y = rng.integers(0, 2, 400)
    p = rng.random(400)
    mean, lo, hi = bootstrap_f1_drop(y, p, p, 0.5, 0.5, n_boot=200, seed=0)
    assert mean == pytest.approx(0.0) and lo == pytest.approx(0.0) and hi == pytest.approx(0.0)


def test_bootstrap_is_deterministic_for_a_given_seed():
    rng = np.random.default_rng(1)
    y = rng.integers(0, 2, 300)
    a, b = rng.random(300), rng.random(300)
    first = bootstrap_f1_drop(y, a, b, 0.5, 0.5, n_boot=200, seed=7)
    assert first == bootstrap_f1_drop(y, a, b, 0.5, 0.5, n_boot=200, seed=7)


def test_bootstrap_brackets_the_point_estimate():
    rng = np.random.default_rng(2)
    y = rng.integers(0, 2, 500)
    a = rng.random(500)
    b = np.clip(a - 0.05, 0, 1)
    mean, lo, hi = bootstrap_f1_drop(y, a, b, 0.5, 0.5, n_boot=400, seed=0)
    assert lo <= mean <= hi


def test_a_drop_indistinguishable_from_noise_passes_but_says_so():
    # Ước lượng điểm vượt ngân sách, nhưng khoảng tin cậy vắt qua nó: không có
    # bằng chứng lượng tử hoá làm hỏng gì. Chặn ở đây là chặn theo nhiễu.
    ok, msg = check_gate(fp32_f1=0.940, int8_f1=0.911,
                         drop_ci=(0.029, -0.004, 0.061))
    assert ok, "không được FAIL khi độ tụt không phân biệt được với 0"
    assert "nhiễu" in msg.lower() or "tin cậy" in msg.lower()


def test_a_drop_confidently_over_budget_still_fails():
    # Cả khoảng tin cậy nằm trên ngân sách — đây mới là hỏng thật (MobileNetV3:
    # 0.887 -> 0.532).
    ok, msg = check_gate(fp32_f1=0.887, int8_f1=0.532,
                         drop_ci=(0.355, 0.301, 0.402))
    assert not ok and "QAT" in msg


def test_confidence_interval_never_rescues_a_model_below_the_f1_floor():
    ok, msg = check_gate(fp32_f1=0.5192, int8_f1=0.5150,
                         drop_ci=(0.004, -0.02, 0.03))
    assert not ok and "0.519" in msg
