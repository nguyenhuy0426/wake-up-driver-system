# ml/src/dms_ml/datasets/mrl_eye.py
"""MRL Eye — ảnh HỒNG NGOẠI. v1 của DMS là RGB-only (ADR-0003), nên dataset này
chỉ dùng làm nguồn PHỤ. Luôn báo cáo F1 riêng cho MRL và cho dữ liệu RGB."""
from pathlib import Path
from .manifest import build_manifest, Sample

def _label(p: Path) -> int:
    return int(p.stem.split("_")[4])      # 0=nhắm, 1=mở

def _subject(p: Path) -> str:
    return p.stem.split("_")[0]           # sNNNN

def load(root: Path) -> list[Sample]:
    samples = build_manifest(root, _label, _subject)
    if not any(s.label == 0 for s in samples) or not any(s.label == 1 for s in samples):
        raise ValueError("MRL manifest thiếu một trong hai lớp — kiểm tra lại đường dẫn")
    return samples
