# ml/src/dms_ml/export/repr_dataset.py
from pathlib import Path
from typing import Callable, Iterator

import cv2
import numpy as np


def representative_paths(paths: list[Path], n: int,
                         labels: list[int] | None = None) -> list[Path]:
    """Chọn `n` ảnh hiệu chuẩn; có `labels` thì chia đều theo lớp.

    PTQ đặt dải lượng tử hoá cho từng tensor kích hoạt bằng min/max quan sát
    được trên đúng tập này. Lấy mẫu đều tay theo tỷ lệ tự nhiên của tập train
    thì lớp hiếm bị lép: fold train của head yawn chỉ ~27.9% dương, nên trong
    300 ảnh hiệu chuẩn chỉ khoảng 84 ảnh có miệng há to — đúng chế độ kích hoạt
    biên độ lớn nhất, tức thứ quyết định dải. Dải bị cắt hụt ở phía đó thì mọi
    ảnh ngáp thật đều bão hoà về cùng một mức, và ranh giới quyết định trôi.

    Lớp quá nhỏ thì KHÔNG ném lỗi: lấy hết lớp hiếm rồi bù bằng lớp còn lại.
    Đủ 300 ảnh vẫn quan trọng hơn cân bằng hoàn hảo, và lặp lại ảnh để ép đủ
    quota chỉ làm min/max y hệt trong khi tốn thời gian chuyển đổi.
    """
    if n <= 0:
        raise ValueError(f"n phải > 0, nhận {n}")
    rng = np.random.default_rng(0)
    arr = np.array(paths, dtype=object)
    if labels is None:
        return list(rng.choice(arr, size=n, replace=False))

    if len(labels) != len(paths):
        raise ValueError(f"số nhãn ({len(labels)}) phải khớp số ảnh ({len(paths)})")
    lab = np.asarray(labels)
    # Lớp hiếm trước: quota của nó chốt sớm, phần thiếu dồn sang lớp còn dư.
    groups = sorted((np.flatnonzero(lab == c) for c in np.unique(lab)), key=len)
    picked: list[Path] = []
    left = n
    for k, idx in enumerate(groups):
        share = -(-left // (len(groups) - k))          # chia trần, không bỏ sót
        take = min(len(idx), share)
        picked.extend(rng.choice(arr[idx], size=take, replace=False))
        left -= take
    if left > 0:
        raise ValueError(f"Cần >= {n} ảnh đại diện, chỉ có {len(paths)}.")
    return picked


def representative_gen(paths: list[Path], size: tuple[int, int], gray: bool,
                       n: int = 300, labels: list[int] | None = None
                       ) -> Iterator[list[np.ndarray]]:
    """Sinh dữ liệu hiệu chuẩn cho PTQ. PHẢI dùng ảnh cabin thật, không dùng nhiễu.

    Kiểm tra số lượng NGAY khi gọi, không đợi tới lần `next()` đầu tiên: TFLite
    converter chỉ kéo `representative_dataset` ở giữa `convert()`, nên nếu guard
    nằm trong thân generator thì tập hiệu chuẩn quá nhỏ sẽ nổ ra giữa chừng quá
    trình chuyển đổi thay vì chặn ngay từ đầu.
    """
    if len(paths) < n:
        raise ValueError(f"Cần >= {n} ảnh đại diện, chỉ có {len(paths)}. "
                         f"Dải lượng tử hoá sẽ sai nếu hiệu chuẩn trên quá ít mẫu.")
    return _yield_batches(representative_paths(paths, n, labels), size, gray)


def representative_factory(paths: list[Path], size: tuple[int, int], gray: bool,
                           n: int = 300, labels: list[int] | None = None
                           ) -> Callable[[], Iterator[list[np.ndarray]]]:
    """Bọc `representative_gen` thành callable mà TFLite yêu cầu.

    TFLite gọi `representative_dataset()` và duyệt nhiều lượt, nên phải truyền
    hàm sinh lại được — không phải generator. Guard số lượng vẫn chạy NGAY tại
    đây (không đợi tới lượt gọi đầu tiên giữa `convert()`).
    """
    representative_gen(paths, size, gray, n, labels)   # guard chạy ngay, bỏ generator
    return lambda: representative_gen(paths, size, gray, n, labels)


def _yield_batches(paths: list[Path], size: tuple[int, int],
                   gray: bool) -> Iterator[list[np.ndarray]]:
    for p in paths:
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
