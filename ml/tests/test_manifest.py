# ml/tests/test_manifest.py
import pytest

from dms_ml.datasets.manifest import Sample, build_manifest, split_by_subject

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

def test_split_never_empties_the_training_set():
    # round(4 * 0.9) = 4 -> toàn bộ subject vào val, train rỗng và việc
    # huấn luyện chạy trên tập trống mà không báo gì.
    samples = [Sample(f"s{i}/i.png", 0, f"s{i}") for i in range(4)]
    train, val = split_by_subject(samples, val_frac=0.9)
    assert train, "train không được rỗng"
    assert val


def test_split_rejects_a_single_subject():
    # Một subject thì không thể chia mà không rò rỉ hoặc bỏ trống một fold.
    samples = [Sample("s0/a.png", 0, "s0"), Sample("s0/b.png", 1, "s0")]
    with pytest.raises(ValueError):
        split_by_subject(samples, val_frac=0.2)


@pytest.mark.parametrize("bad", [0.0, 1.0, -0.1, 1.5])
def test_split_rejects_out_of_range_val_frac(bad):
    samples = [Sample(f"s{i}/i.png", 0, f"s{i}") for i in range(4)]
    with pytest.raises(ValueError):
        split_by_subject(samples, val_frac=bad)


from dms_ml.datasets import mrl_eye

def test_mrl_parses_label_and_subject(tmp_path):
    for subj, eye in [("s0001", 0), ("s0002", 1)]:
        (tmp_path / subj).mkdir()
        (tmp_path / subj / f"{subj}_00001_0_0_{eye}_0_0_01.png").write_bytes(b"x")
    samples = mrl_eye.load(tmp_path)
    assert {s.subject for s in samples} == {"s0001", "s0002"}
    assert sorted(s.label for s in samples) == [0, 1]


def test_mrl_refuses_a_manifest_missing_a_whole_class(tmp_path):
    # Chỉ toàn mắt nhắm: train trên đây cho model luôn đoán "nhắm" và F1 nhìn
    # vẫn đẹp. Sai đường dẫn hay giải nén hụt phải chặn ngay ở khâu nạp.
    (tmp_path / "s0001").mkdir()
    for i in range(2):
        (tmp_path / "s0001" / f"s0001_0000{i}_0_0_0_0_0_01.png").write_bytes(b"x")
    with pytest.raises(ValueError, match="thiếu một trong hai lớp"):
        mrl_eye.load(tmp_path)


def test_build_manifest_reports_the_root_it_found_nothing_under(tmp_path):
    with pytest.raises(FileNotFoundError, match=str(tmp_path)):
        build_manifest(tmp_path, lambda p: 0, lambda p: "s0")
