#!/usr/bin/env python3
"""Cross-dataset check of the two auxiliary INT8 heads on a PC (LiteRT).

    python tools/eval/eval_aux_classifiers.py --models native/models \
        --metrics native/models/metrics.json --data DATA_ROOT

DATA_ROOT holds class folders anywhere below it: Closed_Eyes / Open_Eyes for
eye_state_int8.tflite (24x24 grey, output P(open)) and Yawn / No_yawn for
yawn_int8.tflite (64x64 BGR/255, output P(yawn)). Preprocessing matches the
training notebook (cv2.imread, resize, /255). Decisions use the shipped
int8_threshold_from_val, never 0.5.

These heads are NOT in dmsd's decision path (BlazeFace + FaceMesh + EAR/MAR
geometry is); this measures how well the trained models generalise.
"""
from __future__ import annotations

import argparse
import json
import time
from pathlib import Path

import cv2
import numpy as np

IMG_EXT = {".png", ".jpg", ".jpeg", ".bmp"}
HEADS = {
    "eye_state": {"model": "eye_state_int8.tflite", "size": (24, 24), "gray": True,
                  "pos": "Open_Eyes", "neg": "Closed_Eyes"},
    "yawn": {"model": "yawn_int8.tflite", "size": (64, 64), "gray": False,
             "pos": "Yawn", "neg": "No_yawn"},
}


def _files(root: Path, cls: str) -> list[Path]:
    return sorted(p for d in root.rglob(cls) if d.is_dir()
                  for p in d.iterdir() if p.suffix.lower() in IMG_EXT)


def _auc(y: np.ndarray, s: np.ndarray) -> float:
    """ROC-AUC via the rank statistic (ties averaged)."""
    order = s.argsort()
    ranks = np.empty(len(s))
    ranks[order] = np.arange(1, len(s) + 1)
    for v in np.unique(s):
        m = s == v
        ranks[m] = ranks[m].mean()
    npos, nneg = int(y.sum()), int((1 - y).sum())
    return float((ranks[y == 1].sum() - npos * (npos + 1) / 2) / (npos * nneg))


def _metrics(y: np.ndarray, p: np.ndarray, thr: float) -> dict:
    pred = (p >= thr).astype(int)
    tp = int(((pred == 1) & (y == 1)).sum())
    fp = int(((pred == 1) & (y == 0)).sum())
    fn = int(((pred == 0) & (y == 1)).sum())
    tn = int(((pred == 0) & (y == 0)).sum())
    prec = tp / max(tp + fp, 1)
    rec = tp / max(tp + fn, 1)
    return {"threshold": round(thr, 4), "accuracy": round((tp + tn) / len(y), 4),
            "precision": round(prec, 4), "recall": round(rec, 4),
            "f1": round(2 * prec * rec / max(prec + rec, 1e-9), 4),
            "tp": tp, "fp": fp, "fn": fn, "tn": tn}


def run_head(name: str, models: Path, data: Path, thr: float) -> dict:
    from ai_edge_litert.interpreter import Interpreter
    cfg = HEADS[name]
    it = Interpreter(model_path=str(models / cfg["model"]), num_threads=1)
    it.allocate_tensors()
    i_idx = it.get_input_details()[0]["index"]
    o_idx = it.get_output_details()[0]["index"]
    ys, ps, lat = [], [], []
    for label, cls in ((1, cfg["pos"]), (0, cfg["neg"])):
        for f in _files(data, cls):
            img = cv2.imread(str(f), cv2.IMREAD_GRAYSCALE if cfg["gray"] else cv2.IMREAD_COLOR)
            if img is None:
                continue
            x = cv2.resize(img, cfg["size"]).astype(np.float32) / 255.0
            x = x[None, ..., None] if cfg["gray"] else x[None]
            it.set_tensor(i_idx, x)
            t0 = time.perf_counter()
            it.invoke()
            lat.append((time.perf_counter() - t0) * 1e3)
            ps.append(float(it.get_tensor(o_idx).ravel()[0]))
            ys.append(label)
    y, p = np.asarray(ys), np.asarray(ps)
    if p.min() < 0.0 or p.max() > 1.0:           # logits -> probability
        p = 1.0 / (1.0 + np.exp(-p))
    return {"n": int(len(y)), "positives": int(y.sum()),
            "roc_auc": round(_auc(y, p), 4),
            "at_shipped_threshold": _metrics(y, p, thr),
            "latency_ms_host_1thread": {"p50": round(float(np.percentile(lat, 50)), 3),
                                         "p95": round(float(np.percentile(lat, 95)), 3)}}


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--models", type=Path, required=True)
    ap.add_argument("--metrics", type=Path, required=True)
    ap.add_argument("--data", type=Path, required=True)
    a = ap.parse_args()
    m = json.loads(a.metrics.read_text())
    out = {h: run_head(h, a.models, a.data, float(m[h]["int8_threshold_from_val"]))
           for h in HEADS}
    print(json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
