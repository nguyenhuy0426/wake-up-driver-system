from pathlib import Path

import cv2
import numpy as np
import pytest

from dms_ml.export.repr_dataset import (representative_factory, representative_gen,
                                        representative_paths)


def _write_images(root: Path, count: int, shape=(8, 8)) -> list[Path]:
    paths = []
    for i in range(count):
        p = root / f"cabin_{i:03d}.png"
        cv2.imwrite(str(p), np.full(shape, i % 256, np.uint8))
        paths.append(p)
    return paths


def test_yields_calibration_batches_shaped_for_the_model(tmp_path):
    paths = _write_images(tmp_path, 8)
    batches = list(representative_gen(paths, (24, 24), gray=True, n=8))
    assert len(batches) == 8
    for (arr,) in batches:
        assert arr.shape == (1, 24, 24, 1)      # NHWC, kênh xám
        assert arr.dtype == np.float32
        assert 0.0 <= arr.min() and arr.max() <= 1.0


def test_colour_calibration_keeps_three_channels(tmp_path):
    paths = _write_images(tmp_path, 4)
    (arr,), *_ = list(representative_gen(paths, (16, 16), gray=False, n=4))
    assert arr.shape == (1, 16, 16, 3)


def test_refuses_to_calibrate_on_too_few_images(tmp_path):
    paths = _write_images(tmp_path, 5)
    with pytest.raises(ValueError, match="đại diện"):
        representative_gen(paths, (24, 24), gray=True, n=300)


def test_unreadable_image_names_the_file_that_failed(tmp_path):
    # cv2.imread trả None cho file hỏng/không phải ảnh, và dòng resize kế tiếp
    # nổ ra "(-215:Assertion failed) !ssize.empty() in function 'resize'" —
    # không hề nhắc tên file. Trên tập hiệu chuẩn 300 ảnh trong Colab, đó là
    # một cuộc truy tìm mù. Lỗi phải chỉ thẳng vào file có vấn đề.
    paths = _write_images(tmp_path, 3)
    corrupt = tmp_path / "corrupt.png"
    corrupt.write_bytes(b"not a png at all")
    paths.append(corrupt)
    with pytest.raises(ValueError, match="corrupt.png"):
        list(representative_gen(paths, (24, 24), gray=True, n=4))


def test_factory_is_callable_and_regenerates_on_every_call(tmp_path):
    # TFLite duyệt representative_dataset nhiều lượt; lượt hai phải vẫn đủ mẫu.
    paths = _write_images(tmp_path, 6)
    factory = representative_factory(paths, (24, 24), gray=True, n=6)
    assert callable(factory)
    assert len(list(factory())) == 6
    assert len(list(factory())) == 6, "lượt hai cạn -> hiệu chuẩn trên 0 mẫu"


def test_factory_checks_the_sample_count_eagerly(tmp_path):
    # Guard phải nổ lúc dựng factory, không phải giữa convert() sau nhiều phút.
    paths = _write_images(tmp_path, 5)
    with pytest.raises(ValueError, match="đại diện"):
        representative_factory(paths, (24, 24), gray=True, n=300)


# --- Hiệu chuẩn phải phủ CẢ HAI lớp ------------------------------------------
#
# PTQ đặt dải kích hoạt per-tensor từ min/max quan sát trên tập hiệu chuẩn. Lấy
# 300 ảnh ngẫu nhiên từ fold train của yawn (27.9% dương) thì chỉ ~84 ảnh có
# miệng há to — đúng chế độ sinh ra kích hoạt biên. Thiếu phủ ở đó thì dải bị
# thu hẹp và mọi miệng há mạnh đều bị kẹp.

def _labelled(tmp_path, n_open, n_yawn):
    paths, labels = [], []
    for cls, n, lab in (("open", n_open, 0), ("yawn", n_yawn, 1)):
        d = tmp_path / cls
        d.mkdir()
        for i in range(n):
            p = d / f"s{i}.png"
            cv2.imwrite(str(p), np.full((8, 8, 3), 10 + i % 200, dtype=np.uint8))
            paths.append(p)
            labels.append(lab)
    return paths, labels


def test_calibration_is_class_balanced_when_labels_are_given(tmp_path):
    paths, labels = _labelled(tmp_path, 300, 60)
    picked = representative_paths(paths, n=40, labels=labels)
    n_yawn = sum(1 for p in picked if p.parent.name == "yawn")
    assert len(picked) == 40
    assert n_yawn == 20, f"cần 20 dương / 20 âm, nhận {n_yawn} dương"


def test_balanced_sampling_falls_back_when_a_class_is_too_small(tmp_path):
    # Chỉ có 5 ảnh dương: không thể lấy 20. Phải lấy hết lớp hiếm rồi bù bằng
    # lớp còn lại, chứ không được ném lỗi hay lặp lại ảnh.
    paths, labels = _labelled(tmp_path, 300, 5)
    picked = representative_paths(paths, n=40, labels=labels)
    assert len(picked) == 40 and len(set(picked)) == 40
    assert sum(1 for p in picked if p.parent.name == "yawn") == 5


def test_labels_must_line_up_with_paths(tmp_path):
    paths, labels = _labelled(tmp_path, 10, 10)
    with pytest.raises(ValueError, match="nhãn"):
        representative_paths(paths, n=4, labels=labels[:-1])


def test_unlabelled_sampling_is_unchanged(tmp_path):
    paths, _ = _labelled(tmp_path, 20, 20)
    assert len(representative_paths(paths, n=10)) == 10
