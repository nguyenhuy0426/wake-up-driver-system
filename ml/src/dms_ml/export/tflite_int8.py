# ml/src/dms_ml/export/tflite_int8.py
from pathlib import Path

import tensorflow as tf

# Kiểu io cho phép. Mặc định float32 vì hợp đồng của native là float:
#   IInferenceEngine::Invoke(const float* in, size_t, float* out, size_t)
# và engine.cpp lấy `typed_input_tensor<float>(0)` — với tensor int8 hàm này
# trả nullptr — rồi tính số phần tử bằng `bytes / sizeof(float)`, sai gấp 4 lần.
# Xuất io int8 nghĩa là model đo tốt trên Kaggle rồi chết lặng lẽ trên xe.
_IO_DTYPES = ("float32", "int8")


def export_int8(saved_model_dir: str, repr_factory, out_path: Path,
                io_dtype: str = "float32") -> Path:
    """PTQ full-integer, giữ io float32 để khớp hợp đồng của native engine.

    Thân model vẫn nguyên int8; chỉ ranh giới đổi kiểu, tốn một quantize cho ảnh
    đầu vào và một dequantize cho đúng một logit đầu ra. Đổi `io_dtype="int8"`
    nếu chỗ gọi tự lo phần lượng tử hoá — nhớ sửa cả engine.cpp trước.

    `repr_factory` phải là CALLABLE sinh lại iterable mỗi lần gọi, không phải
    một generator đã tạo sẵn: TFLite gọi `representative_dataset()` (calibrator
    .py:101 `for sample in dataset_gen():`) và duyệt nó nhiều lượt. Truyền
    generator vào thì lượt hai đã cạn — im lặng hiệu chuẩn trên 0 mẫu, hoặc nổ
    TypeError giữa `convert()` sau khi đã tốn cả giờ train. Chặn ngay tại đây.
    """
    if not callable(repr_factory):
        raise TypeError(
            f"repr_factory phải là callable, nhận {type(repr_factory).__name__}. "
            "Dùng dms_ml.export.repr_dataset.representative_factory(paths, size, "
            "gray) — KHÔNG truyền thẳng representative_gen(...), nó trả về một "
            "generator dùng một lần.")
    if io_dtype not in _IO_DTYPES:
        raise ValueError(f"io_dtype phải là một trong {_IO_DTYPES}, nhận {io_dtype!r}")

    io_type = tf.float32 if io_dtype == "float32" else tf.int8
    conv = tf.lite.TFLiteConverter.from_saved_model(saved_model_dir)
    conv.optimizations = [tf.lite.Optimize.DEFAULT]
    conv.representative_dataset = repr_factory
    conv.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    conv.inference_input_type = io_type
    conv.inference_output_type = io_type
    out_path.write_bytes(conv.convert())
    return out_path
