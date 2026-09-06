# ml/src/dms_ml/datasets/mrl_eye.py
"""MRL Eye — ảnh HỒNG NGOẠI. v1 của DMS là RGB-only (ADR-0003), nên dataset này
chỉ dùng làm nguồn PHỤ. Luôn báo cáo F1 riêng cho MRL và cho dữ liệu RGB."""
from pathlib import Path

from .manifest import Sample, build_manifest

# s0001_00001_0_0_0_0_0_01.png
# subject_imageId_gender_glasses_eyeState_reflections_lighting_sensorId
_N_FIELDS = 8
_EYE_STATE = 4


def _fields(p: Path) -> list[str]:
    """Tách tên tệp, và khi hỏng thì nói rõ tệp nào.

    Bản gốc gọi thẳng `p.stem.split("_")[4]`, nên một tệp lệch định dạng ném
    IndexError trần trụi giữa 84.898 ảnh mà không nhắc tên tệp. Với các bản
    mirror trên Kaggle hay đổi tên, đó là một cuộc truy tìm mù.
    """
    parts = p.stem.split("_")
    if len(parts) < _N_FIELDS:
        raise ValueError(
            f"{p.name}: tên tệp MRL phải có {_N_FIELDS} trường ngăn bởi '_' "
            f"(vd s0001_00001_0_0_0_0_0_01), chỉ thấy {len(parts)}"
        )
    return parts


def _label(p: Path) -> int:
    state = _fields(p)[_EYE_STATE]
    if state not in ("0", "1"):
        raise ValueError(
            f"{p.name}: trường trạng thái mắt phải là 0 hoặc 1, nhận {state!r}"
        )
    return int(state)                      # 0=nhắm, 1=mở


def _subject(p: Path) -> str:
    return _fields(p)[0]                   # sNNNN


def load(root: Path) -> list[Sample]:
    samples = build_manifest(root, _label, _subject)
    if not any(s.label == 0 for s in samples) or not any(s.label == 1 for s in samples):
        raise ValueError("MRL manifest thiếu một trong hai lớp — kiểm tra lại đường dẫn")
    return samples
