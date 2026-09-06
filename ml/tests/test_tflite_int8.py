"""Test cho export_int8 — hợp đồng `representative_dataset` của TFLite.

Vì sao phải giả lập TensorFlow: `tflite_int8.py` chỉ import được khi cài extra
`export`, không có trong môi trường dev. Nó vì thế CHƯA TỪNG được chạy bởi test
nào, và bug "'generator' object is not callable" đã lọt tới tận Kaggle sau ~3
giờ train. Stub dưới đây tái hiện đúng dòng gây lỗi trong TFLite thật:

    tensorflow/lite/python/optimize/calibrator.py:101
        for sample in dataset_gen():

Chỉ cần đúng một dòng đó là đủ bắt lỗi mà không cần cài TensorFlow.
"""
import sys
import types
from pathlib import Path

import numpy as np
import pytest


class _FakeConverter:
    def __init__(self):
        self.optimizations = None
        self.representative_dataset = None
        self.target_spec = types.SimpleNamespace(supported_ops=None)
        self.inference_input_type = None
        self.inference_output_type = None

    converted = False
    last: "_FakeConverter | None" = None

    def convert(self) -> bytes:
        type(self).converted = True
        # TFLite gọi representative_dataset NHƯ MỘT HÀM, hai lần: một lần để
        # hiệu chuẩn, một lần để lượng tử hoá. Generator một lần dùng sẽ rỗng ở
        # lượt hai — nên test phải duyệt hai lượt, không phải một.
        counts = []
        for _ in range(2):
            counts.append(sum(1 for _ in self.representative_dataset()))
        assert counts[0] == counts[1], (
            f"lượt hiệu chuẩn thứ hai chỉ thấy {counts[1]} mẫu thay vì "
            f"{counts[0]} — representative_dataset không sinh lại được")
        return b"TFL3" + bytes(counts[0] % 256 for _ in range(4))


def _remember(conv: _FakeConverter) -> _FakeConverter:
    """Giữ lại converter cuối để test soi được cấu hình đã đặt lên nó."""
    _FakeConverter.last = conv
    return conv


@pytest.fixture
def export_int8(monkeypatch):
    fake_tf = types.ModuleType("tensorflow")
    fake_tf.int8 = "int8"
    fake_tf.float32 = "float32"
    fake_tf.lite = types.SimpleNamespace(
        TFLiteConverter=types.SimpleNamespace(
            from_saved_model=lambda _dir: _remember(_FakeConverter())),
        Optimize=types.SimpleNamespace(DEFAULT="DEFAULT"),
        OpsSet=types.SimpleNamespace(TFLITE_BUILTINS_INT8="INT8"),
    )
    monkeypatch.setitem(sys.modules, "tensorflow", fake_tf)
    monkeypatch.delitem(sys.modules, "dms_ml.export.tflite_int8", raising=False)
    from dms_ml.export.tflite_int8 import export_int8 as fn
    return fn


def _batches(n: int):
    for i in range(n):
        yield [np.full((1, 24, 24, 1), i / 255.0, np.float32)]


def test_accepts_a_factory_and_can_be_iterated_twice(export_int8, tmp_path):
    out = tmp_path / "m_int8.tflite"
    result = export_int8("saved", lambda: _batches(5), out)
    assert result == out
    assert out.read_bytes().startswith(b"TFL3")


def test_rejects_a_bare_generator_with_an_actionable_message(export_int8, tmp_path):
    """Đây chính xác là cách notebook đã gọi sai.

    TFLite thật CŨNG ném TypeError — nhưng ở tận calibrator.py, sau khi convert()
    đã chạy xong phần nặng, và thông báo "'generator' object is not callable"
    không hề nói phải sửa ở đâu. Cổng chặn phải nổ NGAY, trước convert(), và
    phải gọi tên hàm cần dùng.
    """
    _FakeConverter.converted = False
    out = tmp_path / "m_int8.tflite"
    with pytest.raises(TypeError, match="representative_factory"):
        export_int8("saved", _batches(5), out)
    assert not _FakeConverter.converted, "phải chặn TRƯỚC khi gọi convert()"
    assert not out.exists(), "không được để lại tệp .tflite dở dang"


def test_io_is_float32_by_default_to_match_the_native_engine(export_int8, tmp_path):
    """`IInferenceEngine::Invoke(const float* in, ..., float* out, ...)`.

    engine.cpp gọi `typed_input_tensor<float>(0)`, thứ trả về nullptr khi tensor
    thật là int8 — và tính số phần tử bằng `bytes / sizeof(float)`, sai gấp 4
    lần cho tensor int8. Xuất io int8 nghĩa là model chạy được trên Kaggle rồi
    chết lặng lẽ trên xe. Ranh giới đổi kiểu tốn đúng một quantize ở đầu vào và
    một dequantize cho một logit đầu ra; phần thân vẫn nguyên int8.
    """
    export_int8("saved", lambda: _batches(3), tmp_path / "m.tflite")
    assert _FakeConverter.last.inference_input_type == "float32"
    assert _FakeConverter.last.inference_output_type == "float32"


def test_int8_io_is_still_reachable_for_callers_that_want_it(export_int8, tmp_path):
    export_int8("saved", lambda: _batches(3), tmp_path / "m.tflite", io_dtype="int8")
    assert _FakeConverter.last.inference_input_type == "int8"
    assert _FakeConverter.last.inference_output_type == "int8"


def test_rejects_an_unknown_io_dtype(export_int8, tmp_path):
    out = tmp_path / "m.tflite"
    with pytest.raises(ValueError, match="io_dtype"):
        export_int8("saved", lambda: _batches(3), out, io_dtype="uint8")
    assert not out.exists()
