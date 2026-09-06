# tools/yawdd_make_crops.py — cắt ROI miệng từ video Mirror của YawDD thành bộ
# crop 2 lớp {open, yawn}/<subject>_<video>_<frame>.png cho head yawn của DMS.
#
# Nhãn được quyết định ở mức FRAME bằng MAR, không suy từ tên video. Lý do và
# phần logic thuần số học nằm ở dms_ml/datasets/yawdd.py — đó là chỗ có test.
# Bản trước gán nhãn theo tên file và khoảng 70% lớp `yawn` là nhãn rác.
#
# Chạy trong venv của ml (cần dms_ml, mediapipe, opencv):
#   ml/.venv/bin/python tools/yawdd_make_crops.py \
#       ml/datasets/yawdd/videos ml/datasets/yawdd/crops \
#       --model ml/datasets/yawdd/face_landmarker.task
#
# Video Dash bị loại: một video trộn cả ba trạng thái và tên file không nói
# frame nào là gì; MAR một mình không phân biệt được ngáp với ngáp-khi-nói.
#
# Nguồn YawDD: S. Abtahi et al., "YawDD: A Yawning Detection Dataset",
# ACM MMSys 2014 — chỉ dùng cho mục đích nghiên cứu phi thương mại.
from __future__ import annotations

import argparse
from pathlib import Path

import cv2
import mediapipe as mp
from mediapipe.tasks.python import vision

from dms_ml.datasets.yawdd import (action_of, closed_ceiling, mouth_aspect_ratio,
                                   mouth_bbox, pick_open_frames, pick_yawn_frames,
                                   subject_of, yawn_threshold)


def scan_video(video: Path, landmarker: vision.FaceLandmarker, stride: int
               ) -> tuple[dict[int, float], dict[int, "cv2.Mat"]]:
    """Quét một lượt, trả MAR và crop miệng của từng frame được lấy mẫu.

    Đọc tuần tự rồi bỏ frame thay vì `CAP_PROP_POS_FRAMES`: seek từng frame trên
    video nén tốn hơn giải mã tuần tự cả chục lần. Giữ luôn crop trong bộ nhớ
    (vài trăm ảnh nhỏ mỗi video) để khỏi phải mở lại file ở lượt chọn frame.
    """
    cap = cv2.VideoCapture(str(video))
    mars: dict[int, float] = {}
    crops: dict[int, object] = {}
    idx = 0
    while True:
        ok, frame = cap.read()
        if not ok:
            break
        if idx % stride == 0:
            h, w = frame.shape[:2]
            rgb = cv2.cvtColor(frame, cv2.COLOR_BGR2RGB)
            res = landmarker.detect(mp.Image(image_format=mp.ImageFormat.SRGB, data=rgb))
            if res.face_landmarks:
                lm = res.face_landmarks[0]
                ratio, box = mouth_aspect_ratio(lm), mouth_bbox(lm, w, h)
                if ratio is not None and box is not None:
                    x0, y0, x1, y1 = box
                    mars[idx] = ratio
                    crops[idx] = frame[y0:y1, x0:x1].copy()
        idx += 1
    cap.release()
    return mars, crops


def label_frames(action: str, mars: dict[int, float], cap: int
                 ) -> dict[str, list[int]]:
    """Chia frame đã quét thành hai lớp theo phân bố MAR của chính video này."""
    if action == "open":
        return {"open": pick_open_frames(mars, cap), "yawn": []}
    # Video Yawning: chỉ pha há miệng mới là `yawn`. Phần ngậm miệng của CHÍNH
    # video đó thành `open` — cùng người, cùng ánh sáng, có mặt ở cả hai lớp thì
    # model không thể lấy danh tính subject làm lối tắt thay cho trạng thái miệng.
    yawn = pick_yawn_frames(mars, yawn_threshold(mars), cap)
    ceiling = closed_ceiling(mars)
    return {"yawn": yawn,
            "open": pick_open_frames(mars, max(1, cap // 2), max_mar=ceiling)}


def write_crops(crops: dict, picks: dict[str, list[int]], out_dir: Path,
                subject: str, stem: str) -> dict[str, int]:
    written = {}
    for action, idxs in picks.items():
        dest = out_dir / action
        if idxs:
            dest.mkdir(parents=True, exist_ok=True)
        for i in idxs:
            cv2.imwrite(str(dest / f"{subject}_{stem}_{i:06d}.png"), crops[i])
        written[action] = len(idxs)
    return written


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("videos_dir", type=Path)
    p.add_argument("out_dir", type=Path)
    p.add_argument("--model", type=Path, required=True,
                   help="Đường dẫn face_landmarker.task của mediapipe")
    p.add_argument("--per-video", type=int, default=12,
                   help="Số crop tối đa mỗi lớp mỗi video (mặc định 12) — tránh "
                        "một video/subject lấn át tập dữ liệu")
    p.add_argument("--scan-stride", type=int, default=3,
                   help="Quét MAR mỗi N frame (mặc định 3, ~10 lần/giây ở 30fps). "
                        "Thưa hơn thì có thể trượt qua trọn một cái ngáp")
    p.add_argument("--limit", type=int, default=0,
                   help="Chỉ xử lý N video đầu — để thử nhanh")
    p.add_argument("--dry-run", action="store_true",
                   help="Chỉ thống kê nhãn, không ghi ảnh")
    args = p.parse_args()
    if args.scan_stride < 1:
        raise SystemExit("--scan-stride phải >= 1")

    base = mp.tasks.BaseOptions(model_asset_path=str(args.model))
    landmarker = vision.FaceLandmarker.create_from_options(
        vision.FaceLandmarkerOptions(base_options=base, num_faces=1,
                                     running_mode=vision.RunningMode.IMAGE))

    videos = sorted(args.videos_dir.rglob("*.avi"))
    if not videos:
        raise FileNotFoundError(f"Không có video .avi dưới {args.videos_dir}")
    usable = [v for v in videos if action_of(v.stem) is not None]
    print(f"{len(usable)} video có nhãn hành động dùng được, bỏ qua "
          f"{len(videos) - len(usable)} video (Dash trộn trạng thái, Mirror nhãn "
          f"ghép Talking&Yawning, file lệch tên).")
    if args.limit:
        usable = usable[:args.limit]
        print(f"  --limit: chỉ chạy {len(usable)} video đầu.")

    totals = {"open": 0, "yawn": 0}
    no_yawn = []
    for n, video in enumerate(usable, 1):
        action = action_of(video.stem)
        mars, crops = scan_video(video, landmarker, args.scan_stride)
        picks = label_frames(action, mars, args.per_video)
        if action == "yawn" and not picks["yawn"]:
            no_yawn.append(video.name)
        if not args.dry_run:
            write_crops(crops, picks, args.out_dir, subject_of(video.stem), video.stem)
        for k, v in picks.items():
            totals[k] += len(v)
        if n % 20 == 0 or n == len(usable):
            print(f"  [{n}/{len(usable)}] open={totals['open']} yawn={totals['yawn']}")
    landmarker.close()

    if no_yawn:
        # Không phát nhãn rác thay cho một cái ngáp không tìm thấy: báo tên video
        # để xem lại bằng mắt.
        print(f"{len(no_yawn)} video Yawning không tìm thấy pha há miệng nào: "
              f"{', '.join(no_yawn[:10])}{' ...' if len(no_yawn) > 10 else ''}")
    print(f"Xong — open={totals['open']} yawn={totals['yawn']} "
          f"{'(dry-run, chưa ghi gì)' if args.dry_run else f'tại {args.out_dir}'}")


if __name__ == "__main__":
    main()
