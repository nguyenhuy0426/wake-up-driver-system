# ml/src/dms_ml/export/repr_dataset.py
import numpy as np, cv2
from pathlib import Path

def representative_gen(paths: list[Path], size: tuple[int, int], gray: bool, n: int = 300):
    """Sinh dữ liệu hiệu chuẩn cho PTQ. PHẢI dùng ảnh cabin thật, không dùng nhiễu."""
    if len(paths) < n:
        raise ValueError(f"Cần >= {n} ảnh đại diện, chỉ có {len(paths)}. "
                         f"Dải lượng tử hoá sẽ sai nếu hiệu chuẩn trên quá ít mẫu.")
    rng = np.random.default_rng(0)
    for p in rng.choice(np.array(paths, dtype=object), size=n, replace=False):
        img = cv2.imread(str(p), cv2.IMREAD_GRAYSCALE if gray else cv2.IMREAD_COLOR)
        img = cv2.resize(img, size).astype(np.float32) / 255.0
        if gray:
            img = img[..., None]
        yield [img[None, ...]]
