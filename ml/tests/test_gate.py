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
