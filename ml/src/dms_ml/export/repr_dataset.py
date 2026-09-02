# ml/src/dms_ml/export/repr_dataset.py
from pathlib import Path
from typing import Iterator

import cv2
import numpy as np


def representative_gen(paths: list[Path], size: tuple[int, int], gray: bool,
                       n: int = 300) -> Iterator[list[np.ndarray]]:
    """Sinh dữ liệu hiệu chuẩn cho PTQ. PHẢI dùng ảnh cabin thật, không dùng nhiễu.

    Kiểm tra số lượng NGAY khi gọi, không đợi tới lần `next()` đầu tiên: TFLite
    converter chỉ kéo `representative_dataset` ở giữa `convert()`, nên nếu guard
    nằm trong thân generator thì tập hiệu chuẩn quá nhỏ sẽ nổ ra giữa chừng quá
    trình chuyển đổi thay vì chặn ngay từ đầu.
    """
    if len(paths) < n:
        raise ValueError(f"Cần >= {n} ảnh đại diện, chỉ có {len(paths)}. "
                         f"Dải lượng tử hoá sẽ sai nếu hiệu chuẩn trên quá ít mẫu.")
    return _yield_batches(paths, size, gray, n)


def _yield_batches(paths: list[Path], size: tuple[int, int], gray: bool,
                   n: int) -> Iterator[list[np.ndarray]]:
    rng = np.random.default_rng(0)
    for p in rng.choice(np.array(paths, dtype=object), size=n, replace=False):
        flag = cv2.IMREAD_GRAYSCALE if gray else cv2.IMREAD_COLOR
        img = cv2.imread(str(p), flag)
        if img is None:
            # cv2 báo lỗi bằng cách trả None; để nguyên thì dòng resize kế tiếp
            # ném "!ssize.empty()" mà không nhắc tên file nào.
            raise ValueError(f"Không đọc được ảnh hiệu chuẩn: {p}")
        img = cv2.resize(img, size).astype(np.float32) / 255.0
        if gray:
            img = img[..., None]
        yield [img[None, ...]]
