# ml/src/dms_ml/export/gate.py
def check_gate(fp32_f1: float, int8_f1: float, max_drop: float = 0.02) -> tuple[bool, str]:
    """Chặn export nếu lượng tử hoá làm hỏng chất lượng quá ngưỡng."""
    drop = fp32_f1 - int8_f1
    if drop <= max_drop:
        return True, f"PASS: F1 tụt {drop:.3f} <= {max_drop:.3f}"
    return False, (f"FAIL: F1 tụt {drop:.3f} > {max_drop:.3f}. "
                   f"Chuyển sang QAT bằng tfmot.quantization.keras, "
                   f"hoặc giữ head này ở FP32.")
