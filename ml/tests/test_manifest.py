# ml/tests/test_manifest.py
from dms_ml.datasets.manifest import Sample, split_by_subject

def test_split_by_subject_leaks_no_subject_across_folds():
    samples = [Sample(path=f"s{s}/img{i}.png", label=i % 2, subject=f"s{s}")
               for s in range(10) for i in range(20)]
    train, val = split_by_subject(samples, val_frac=0.3, seed=0)
    assert {s.subject for s in train}.isdisjoint({s.subject for s in val})
    assert len(train) + len(val) == len(samples)
    assert 0.2 < len(val) / len(samples) < 0.4

def test_split_by_subject_is_deterministic():
    samples = [Sample(f"s{s}/i.png", 0, f"s{s}") for s in range(20)]
    assert split_by_subject(samples, 0.3, seed=42) == split_by_subject(samples, 0.3, seed=42)

from dms_ml.datasets import mrl_eye

def test_mrl_parses_label_and_subject(tmp_path):
    for subj, eye in [("s0001", 0), ("s0002", 1)]:
        (tmp_path / subj).mkdir()
        (tmp_path / subj / f"{subj}_00001_0_0_{eye}_0_0_01.png").write_bytes(b"x")
    samples = mrl_eye.load(tmp_path)
    assert {s.subject for s in samples} == {"s0001", "s0002"}
    assert sorted(s.label for s in samples) == [0, 1]
