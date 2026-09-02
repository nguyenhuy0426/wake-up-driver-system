# ml/src/dms_ml/datasets/manifest.py
from __future__ import annotations
import random
from collections import namedtuple
from pathlib import Path
from typing import Callable

Sample = namedtuple("Sample", "path label subject")

def split_by_subject(samples: list[Sample], val_frac: float,
                     seed: int = 0) -> tuple[list[Sample], list[Sample]]:
    """Chia train/val theo subject để không rò rỉ cùng một người sang hai fold.

    `val_frac` phải nằm trong khoảng (0, 1) và cần ít nhất hai subject: chia
    theo subject nghĩa là mỗi fold phải nhận trọn ít nhất một người. Số subject
    val bị kẹp về [1, n-1], vì `round(4 * 0.9) == 4` sẽ đẩy toàn bộ subject
    sang val và trả về tập train rỗng mà không báo lỗi gì.
    """
    if not 0.0 < val_frac < 1.0:
        raise ValueError(f"val_frac phải trong khoảng (0, 1), nhận {val_frac}")
    subjects = sorted({s.subject for s in samples})
    if len(subjects) < 2:
        raise ValueError(
            f"cần ít nhất 2 subject để chia theo subject, chỉ có {len(subjects)}"
        )
    rng = random.Random(seed)
    rng.shuffle(subjects)
    n_val = min(len(subjects) - 1, max(1, round(len(subjects) * val_frac)))
    val_subjects = set(subjects[:n_val])
    train = [s for s in samples if s.subject not in val_subjects]
    val = [s for s in samples if s.subject in val_subjects]
    return train, val

def build_manifest(root: Path, labeler: Callable[[Path], int],
                   subject_of: Callable[[Path], str],
                   patterns: tuple[str, ...] = ("*.png", "*.jpg")) -> list[Sample]:
    files = sorted(p for pat in patterns for p in root.rglob(pat))
    if not files:
        raise FileNotFoundError(f"Không tìm thấy ảnh nào dưới {root}")
    return [Sample(str(p), labeler(p), subject_of(p)) for p in files]
