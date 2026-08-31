# ml/src/dms_ml/export/tflite_int8.py
import tensorflow as tf
from pathlib import Path

def export_int8(saved_model_dir: str, repr_gen, out_path: Path) -> Path:
    """PTQ full-integer. io int8 để tránh vòng quantize/dequantize lúc chạy."""
    conv = tf.lite.TFLiteConverter.from_saved_model(saved_model_dir)
    conv.optimizations = [tf.lite.Optimize.DEFAULT]
    conv.representative_dataset = repr_gen
    conv.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    conv.inference_input_type = tf.int8
    conv.inference_output_type = tf.int8
    out_path.write_bytes(conv.convert())
    return out_path
