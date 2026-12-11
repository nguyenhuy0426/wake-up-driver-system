#!/usr/bin/env python3
"""Drive the real dmsd pipeline on a PC with frames from disk, a video or a webcam.

    # still images (detection every frame, one JSON line per image)
    python tools/eval/run_pipeline.py images DIR --lib build/libdms_eval.so --models native/models
    # video file or webcam: full temporal behaviour (calibration, PERCLOS, FSM)
    python tools/eval/run_pipeline.py video clip.mp4 --fps 15 ...
    python tools/eval/run_pipeline.py video 0 --show ...          # laptop webcam
    # robustness + soak: black/noise/overexposed/no-face, memory growth
    python tools/eval/run_pipeline.py stress --frames 20000 ...

Prints a JSON summary on stdout; --csv writes per-frame rows.
"""
from __future__ import annotations

import argparse
import csv
import json
import resource
import sys
from collections import Counter
from pathlib import Path

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from dms_eval import DmsEvaluator, latency_summary  # noqa: E402

IMG_EXT = {".bmp", ".png", ".jpg", ".jpeg"}


def _summary(rows: list[dict], ev: DmsEvaluator) -> dict:
    n = len(rows)
    valid = [r for r in rows if r["measurement_valid"]]
    ears = np.asarray([r["ear"] for r in valid]) if valid else np.zeros(0)
    return {
        "frames": n,
        "face_found_rate": round(sum(r["face_found"] for r in rows) / max(n, 1), 4),
        "measurement_valid_rate": round(len(valid) / max(n, 1), 4),
        "can_crc_ok_rate": round(sum(r["can_crc_ok"] for r in rows) / max(n, 1), 4),
        "ear": ({"mean": round(float(ears.mean()), 4), "std": round(float(ears.std()), 4),
                 "p5": round(float(np.percentile(ears, 5)), 4),
                 "p95": round(float(np.percentile(ears, 95)), 4)} if ears.size else None),
        "states": dict(Counter(r["state"] for r in rows)),
        "detector_latency": latency_summary(ev.detector.latencies_ms),
        "mesh_latency": latency_summary(ev.mesh.latencies_ms),
        "callback_errors": ev.detector.errors + ev.mesh.errors,
    }


def _write_csv(path: str | None, rows: list[dict]) -> None:
    if not path or not rows:
        return
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)


def cmd_images(a) -> dict:
    files = sorted((p for p in Path(a.source).iterdir() if p.suffix.lower() in IMG_EXT),
                   key=lambda p: (len(p.stem), p.stem))
    rows = []
    with DmsEvaluator(a.lib, a.models, detect_every_n=1, threads=a.threads) as ev:
        for i, p in enumerate(files):
            img = cv2.imread(str(p))
            if img is None:
                continue
            res = ev.push_bgr(img, ts_us=i * 66_667)
            if res is not None:
                rows.append({"file": p.name, **res.as_dict()})
        out = _summary(rows, ev)
    _write_csv(a.csv, rows)
    return out


def cmd_video(a) -> dict:
    src = int(a.source) if a.source.isdigit() else a.source
    cap = cv2.VideoCapture(src)
    if not cap.isOpened():
        raise SystemExit(f"cannot open {a.source}")
    fps = a.fps or cap.get(cv2.CAP_PROP_FPS) or 15.0
    step_us = int(1e6 / fps)
    rows, i = [], 0
    with DmsEvaluator(a.lib, a.models, detect_every_n=5,
                      calib_window_s=a.calib_window_s,
                      calib_min_samples=a.calib_min_samples,
                      threads=a.threads) as ev:
        while a.max_frames <= 0 or i < a.max_frames:
            ok, frame = cap.read()
            if not ok:
                break
            res = ev.push_bgr(frame, ts_us=i * step_us)
            i += 1
            if res is None:
                continue
            d = {"frame": i, "t_s": round(i * step_us / 1e6, 3), **res.as_dict()}
            rows.append(d)
            if a.show:
                txt = f"{d['state']} EAR {d['ear']:.3f} PERCLOS {d['perclos']:.2f}"
                cv2.putText(frame, txt, (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 0.8,
                            (0, 0, 255), 2)
                cv2.imshow("dms_eval", frame)
                if cv2.waitKey(1) & 0xFF == 27:
                    break
        out = _summary(rows, ev)
    cap.release()
    _write_csv(a.csv, rows)
    return out


def _rss_mb() -> float:
    return resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1024.0


def cmd_stress(a) -> dict:
    """Degraded inputs must end in FAULT, never in OK; long runs must not grow."""
    rng = np.random.default_rng(0)
    h, w = 360, 640
    scenarios = {
        "black": lambda: np.zeros((h, w, 3), np.uint8),
        "white": lambda: np.full((h, w, 3), 255, np.uint8),
        "noise": lambda: rng.integers(0, 256, (h, w, 3), dtype=np.uint8),
        "flat_grey": lambda: np.full((h, w, 3), 128, np.uint8),
    }
    report = {}
    step_us = 66_667   # 15 fps
    for name, make in scenarios.items():
        with DmsEvaluator(a.lib, a.models, detect_every_n=5, threads=a.threads) as ev:
            states = []
            for i in range(int(5 * 15)):          # 5 s of video
                res = ev.push_bgr(make(), ts_us=i * step_us)
                states.append(res.as_dict()["state"] if res else "NO_RESULT")
            report[name] = {"final_state": states[-1],
                            "ever_ok": "OK" in states,
                            "first_fault_s": (round(states.index("FAULT") * step_us / 1e6, 2)
                                              if "FAULT" in states else None)}
    # Soak: alternate real frames (if given) and degraded frames, watch RSS.
    real = []
    if a.images:
        real = [cv2.imread(str(p)) for p in sorted(Path(a.images).iterdir())
                if p.suffix.lower() in IMG_EXT][:50]
        real = [r for r in real if r is not None]
    pool = real + [scenarios["noise"](), scenarios["black"]()]
    with DmsEvaluator(a.lib, a.models, detect_every_n=5, threads=a.threads) as ev:
        rss_start = None
        none_results = 0
        for i in range(a.frames):
            res = ev.push_bgr(pool[i % len(pool)], ts_us=i * step_us)
            none_results += res is None
            if i == 500:
                rss_start = _rss_mb()
        rss_end = _rss_mb()
        report["soak"] = {"frames": a.frames, "no_result_frames": none_results,
                          "max_rss_mb_after_500": rss_start,
                          "max_rss_mb_end": rss_end,
                          "callback_errors": ev.detector.errors + ev.mesh.errors,
                          "detector_latency": latency_summary(ev.detector.latencies_ms),
                          "mesh_latency": latency_summary(ev.mesh.latencies_ms)}
    return report


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--lib", required=True, type=Path, help="path to libdms_eval.so")
    p.add_argument("--models", required=True, type=Path,
                   help="dir with blazeface.tflite and face_mesh.tflite")
    p.add_argument("--threads", type=int, default=2)
    p.add_argument("--csv")
    sub = p.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("images")
    s.add_argument("source")
    s = sub.add_parser("video")
    s.add_argument("source", help="video file or webcam index")
    s.add_argument("--fps", type=float, default=0.0)
    s.add_argument("--max-frames", type=int, default=0)
    s.add_argument("--calib-window-s", type=float, default=60.0)
    s.add_argument("--calib-min-samples", type=int, default=60)
    s.add_argument("--show", action="store_true")
    s = sub.add_parser("stress")
    s.add_argument("--frames", type=int, default=20000)
    s.add_argument("--images", help="optional dir of real frames mixed into the soak")
    a = p.parse_args()
    out = {"images": cmd_images, "video": cmd_video, "stress": cmd_stress}[a.cmd](a)
    print(json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
