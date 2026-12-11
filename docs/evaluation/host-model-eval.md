# Host model evaluation (no Raspberry Pi needed)

Date: 2026-12-11. Everything below ran on a Linux x86-64 PC. Host latency is
**not** Raspberry Pi 4 latency (Cortex-A72, no SDOT/FP16): use
`native/tools/bench_engine.cpp` on the Pi for that.

## How it works

`libdms_eval.so` (`native/tools/eval/dms_eval_capi.cpp`, built by default on
the host) exposes the real `dms::Pipeline` through a C ABI. The Python scripts
in `tools/eval/` run BlazeFace and FaceMesh with LiteRT and return the outputs
through callbacks, so every preprocessing step, decoder, gate, filter,
calibration, PERCLOS window, FSM transition and CAN frame is the C++ code that
ships as `/system/bin/dmsd`.

```bash
cmake -S native -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
pip install ai-edge-litert opencv-python numpy
# still frames, video file or webcam (index 0)
python tools/eval/run_pipeline.py --lib build/libdms_eval.so --models native/models images DIR
python tools/eval/run_pipeline.py --lib build/libdms_eval.so --models native/models video 0 --show
# robustness and soak
python tools/eval/run_pipeline.py --lib build/libdms_eval.so --models native/models stress --frames 30000
# the two auxiliary INT8 heads on any Open_Eyes/Closed_Eyes/Yawn/No_yawn folders
python tools/eval/eval_aux_classifiers.py --models native/models \
    --metrics native/models/metrics.json --data DATA_ROOT
```

`blazeface.tflite` (MediaPipe face detection short range) and
`face_mesh.tflite` (MediaPipe face landmark, 468 points) are not in git; put
them in `native/models/`. The INT8 heads are produced by
`ml/notebooks/kaggle_p100_train.ipynb` (hashes in `SHA256SUMS.json`).

## Results

### 1. Geometric pipeline on real RPi4 camera frames

147 frames captured from the Pi's CSI camera through the preview server (one
driver, two sessions, strong green colour cast, 640x360), labelled by eye:
6 closed, 141 open (one half-closed frame excluded).

| Check | Result |
|---|---|
| Face found (BlazeFace + NMS) | 100% of frames |
| FaceMesh accepted (presence logit > 0) | 100% of frames |
| CAN frame CRC-8 valid | 100% of frames |
| Closed-eye EAR | 0.137 - 0.166 |
| Open-eye EAR | 0.215 - 0.400 (lowest when looking down) |

Closed-eye decision = EAR below `ratio x open baseline` (85th percentile of
open-eye EAR from calibration):

| ratio | false "closed" on open eyes | missed closed eyes |
|---|---|---|
| 0.80 (old) | **17 / 141 (12%)** | 0 / 6 |
| 0.70 | 0 / 141 | 0 / 6 |
| **0.65 (new)** | **0 / 141** | **0 / 6** |
| 0.60 | 0 / 141 | 0 / 6 |

With 0.8, glancing down at the dashboard counted as a closure, which explains
the CRITICAL state logged on the Pi with the eyes open. The ratio is now
`Calibrator::kClosedEarRatio = 0.65`, the middle of the error-free band, with a
regression test (`Calibrator.DownwardGlanceIsNotAClosedEye`).

Limitation: one driver, daylight, 6 closed-eye frames. This shows the failure
and the margin; it is not a population accuracy figure.

### 2. Robustness and stability

| Scenario (5 s at 15 fps) | Result |
|---|---|
| Black, white, random noise, flat grey frames | FAULT after exactly 2.0 s (`face_lost_fault_s`); never OK |
| Soak: 30,000 frames (~33 min at 15 fps), real frames mixed with noise/black | 0 failed frames, 0 inference errors, peak RSS flat at 150.5 MB |
| C++ unit tests under ASan + UBSan | 227 tests: 224 passed, 3 skipped (need `vcan0`) |

### 3. Auxiliary INT8 heads, cross-dataset

External Kaggle set (`hoangtung719/drowsiness-dataset`, eye and mouth crops),
decisions at the shipped `int8_threshold_from_val`:

| Head | Split | n | ROC-AUC | Accuracy | F1 |
|---|---|---|---|---|---|
| eye_state (P(open)) | Test | 547 | 0.997 | 95.3% | 0.934 |
| eye_state | Val | 672 | 0.999 | 98.1% | 0.981 |
| yawn (P(yawn)) | Test | 917 | 0.887 | 81.8% | 0.817 |
| yawn | Val | 882 | 0.872 | 79.1% | 0.795 |

The eye crops look like MRL Eye (the training set), so overlap is possible and
the eye numbers may be optimistic. The yawn head drops from F1 0.926 in-domain
to ~0.81 on differently cropped mouths: a real domain gap. Neither head is in
`dmsd`'s decision path today (BlazeFace + FaceMesh + EAR/MAR geometry is).
