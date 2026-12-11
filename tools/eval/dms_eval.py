"""Run the real dmsd pipeline on a PC: C++ decisions, LiteRT inference.

libdms_eval.so (native/tools/eval/dms_eval_capi.cpp) wraps dms::Pipeline
behind a C ABI. This module runs BlazeFace and FaceMesh with LiteRT and hands
the outputs back through callbacks, so every preprocessing step, decoder,
gate, filter, calibration, PERCLOS window and FSM transition is the C++ code
that ships in /system/bin/dmsd. No Raspberry Pi or AOSP tree is needed.

Host CPU latency is NOT Raspberry Pi 4 latency (Cortex-A72, no SDOT/FP16).
"""
from __future__ import annotations

import ctypes
import time
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

STATE_NAMES = {0: "CALIBRATING", 1: "OK", 2: "ATTENTION", 3: "WARNING",
               4: "CRITICAL", 255: "FAULT"}

_INVOKE_FN = ctypes.CFUNCTYPE(
    ctypes.c_int, ctypes.c_void_p, ctypes.POINTER(ctypes.c_float),
    ctypes.c_size_t, ctypes.POINTER(ctypes.POINTER(ctypes.c_float)),
    ctypes.POINTER(ctypes.c_size_t), ctypes.c_size_t)


class _Config(ctypes.Structure):
    _fields_ = [("detect_every_n", ctypes.c_int),
                ("calib_window_us", ctypes.c_int64),
                ("calib_min_samples", ctypes.c_int64)]


class Result(ctypes.Structure):
    _fields_ = [("state", ctypes.c_int32),
                ("face_found", ctypes.c_int32),
                ("measurement_valid", ctypes.c_int32),
                ("calibrated", ctypes.c_int32),
                ("ear", ctypes.c_float),
                ("eye_closed_threshold", ctypes.c_float),
                ("mar", ctypes.c_float),
                ("pitch_deg", ctypes.c_float),
                ("yaw_deg", ctypes.c_float),
                ("perclos", ctypes.c_float),
                ("longest_closure_s", ctypes.c_float),
                ("can_payload", ctypes.c_uint8 * 8),
                ("can_crc_ok", ctypes.c_int32)]

    def as_dict(self) -> dict:
        return {"state": STATE_NAMES.get(self.state, str(self.state)),
                "face_found": bool(self.face_found),
                "measurement_valid": bool(self.measurement_valid),
                "calibrated": bool(self.calibrated),
                "ear": round(self.ear, 4),
                "threshold": round(self.eye_closed_threshold, 4),
                "mar": round(self.mar, 4),
                "pitch_deg": round(self.pitch_deg, 2),
                "yaw_deg": round(self.yaw_deg, 2),
                "perclos": round(self.perclos, 4),
                "longest_closure_s": round(self.longest_closure_s, 3),
                "can_crc_ok": bool(self.can_crc_ok)}


@dataclass
class LiteRtModel:
    """One TFLite model, invoked from C++ through a ctypes callback."""
    path: Path
    threads: int = 2
    latencies_ms: list[float] = field(default_factory=list)
    errors: int = 0

    def __post_init__(self) -> None:
        from ai_edge_litert.interpreter import Interpreter
        self._it = Interpreter(model_path=str(self.path), num_threads=self.threads)
        self._it.allocate_tensors()
        inp = self._it.get_input_details()[0]
        self._in_index = inp["index"]
        self._in_shape = tuple(int(d) for d in inp["shape"])
        self._outs = [(d["index"], int(np.prod(d["shape"])))
                      for d in self._it.get_output_details()]
        self.callback = _INVOKE_FN(self._invoke)

    def _invoke(self, _ctx, in_ptr, in_len, outs, out_lens, n_outs) -> int:
        try:
            if in_len != int(np.prod(self._in_shape)) or n_outs != len(self._outs):
                self.errors += 1
                return 0
            x = np.ctypeslib.as_array(in_ptr, shape=(in_len,))
            self._it.set_tensor(self._in_index,
                                x.reshape(self._in_shape).astype(np.float32))
            t0 = time.perf_counter()
            self._it.invoke()
            self.latencies_ms.append((time.perf_counter() - t0) * 1e3)
            for i, (idx, n) in enumerate(self._outs):
                if out_lens[i] != n:
                    self.errors += 1
                    return 0
                y = np.ascontiguousarray(self._it.get_tensor(idx).ravel(),
                                         dtype=np.float32)
                ctypes.memmove(outs[i], y.ctypes.data, n * 4)
            return 1
        except Exception:  # an exception must not cross the C ABI
            self.errors += 1
            return 0


class DmsEvaluator:
    """Owns one dms::Pipeline instance. Feed BGR frames in time order."""

    def __init__(self, lib_path: Path, models_dir: Path, *, detect_every_n: int = 5,
                 calib_window_s: float = 60.0, calib_min_samples: int = 60,
                 threads: int = 2) -> None:
        self._lib = ctypes.CDLL(str(lib_path))
        self._lib.dms_eval_result_size.restype = ctypes.c_size_t
        if self._lib.dms_eval_result_size() != ctypes.sizeof(Result):
            raise RuntimeError("dms_eval_result layout mismatch: rebuild libdms_eval.so")
        self._lib.dms_eval_create.restype = ctypes.c_void_p
        self._lib.dms_eval_create.argtypes = [ctypes.POINTER(_Config), _INVOKE_FN,
                                              ctypes.c_void_p, _INVOKE_FN,
                                              ctypes.c_void_p]
        self._lib.dms_eval_push_i420.restype = ctypes.c_int
        self._lib.dms_eval_push_i420.argtypes = [
            ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
            ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
            ctypes.c_int64, ctypes.POINTER(Result)]
        self._lib.dms_eval_destroy.argtypes = [ctypes.c_void_p]

        self.detector = LiteRtModel(models_dir / "blazeface.tflite", threads)
        self.mesh = LiteRtModel(models_dir / "face_mesh.tflite", threads)
        cfg = _Config(detect_every_n, int(calib_window_s * 1e6), calib_min_samples)
        self._h = self._lib.dms_eval_create(ctypes.byref(cfg), self.detector.callback,
                                            None, self.mesh.callback, None)
        if not self._h:
            raise RuntimeError("dms_eval_create failed")

    def push_bgr(self, bgr: np.ndarray, ts_us: int) -> Result | None:
        import cv2
        h, w = bgr.shape[:2]
        bgr = bgr[: h - h % 2, : w - w % 2]
        h, w = bgr.shape[:2]
        i420 = np.ascontiguousarray(cv2.cvtColor(bgr, cv2.COLOR_BGR2YUV_I420)).ravel()
        y = i420[: w * h]
        u = i420[w * h: w * h + (w // 2) * (h // 2)]
        v = i420[w * h + (w // 2) * (h // 2):]
        res = Result()
        ok = self._lib.dms_eval_push_i420(self._h, y.ctypes.data, u.ctypes.data,
                                          v.ctypes.data, w, h, w, w // 2,
                                          int(ts_us), ctypes.byref(res))
        return res if ok == 1 else None

    def close(self) -> None:
        if self._h:
            self._lib.dms_eval_destroy(self._h)
            self._h = None

    def __enter__(self) -> "DmsEvaluator":
        return self

    def __exit__(self, *exc) -> None:
        self.close()


def latency_summary(ms: list[float]) -> dict:
    if not ms:
        return {"n": 0}
    a = np.asarray(ms)
    return {"n": int(a.size), "mean_ms": round(float(a.mean()), 2),
            "p50_ms": round(float(np.percentile(a, 50)), 2),
            "p95_ms": round(float(np.percentile(a, 95)), 2),
            "max_ms": round(float(a.max()), 2)}
