from pathlib import Path

import cv2
import numpy as np
import pytest

from dms_ml.export.repr_dataset import representative_gen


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
