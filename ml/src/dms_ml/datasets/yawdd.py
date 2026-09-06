# ml/src/dms_ml/datasets/yawdd.py
"""Chọn frame và gán nhãn cho YawDD ở mức FRAME, không phải mức video.

YawDD chỉ nói hành động trong tên video (`...-Normal/Talking/Yawning.avi`).
Suy thẳng nhãn đó cho mọi frame là sai: một video Yawning dài 400-800 frame chỉ
ngáp vài giây. Đo trên 4 video Yawning đầu tiên (MAR dày, bước 5 frame): trong
12 frame lấy đều toàn video chỉ có 1-6 frame thật sự há miệng rộng — khoảng 70%
lớp `yawn` là nhãn rác, đủ để head ngáp đứng yên ở mức đoán mò (F1 0.5192).

Cách làm ở đây: quét MAR (mouth aspect ratio) dày trên từng video, rồi chọn
frame theo chính phân bố MAR của video đó. Ngưỡng là TƯƠNG ĐỐI trong từng
video nên không phụ thuộc hình học camera hay khuôn mặt từng người (H8): đo
được median MAR 0.028 ở subject 1 nhưng 0.235 ở subject 10, một ngưỡng cứng
chung không thể đúng cho cả hai.

Module này thuần tuý số học để test được không cần video lẫn mediapipe;
`tools/yawdd_make_crops.py` là phần lái I/O.
"""
from __future__ import annotations

import re
from collections.abc import Mapping, Sequence

import numpy as np

# Chỉ số landmark FaceLandmarker (478 điểm, topology FaceMesh).
LIPS_IDX = [
    61, 146, 91, 181, 84, 17, 314, 405, 321, 375, 291,
    409, 270, 269, 267, 0, 37, 39, 40, 185,
]
# Ba cặp môi trong (trên, dưới) và hai khoé miệng trong.
_MAR_VERTICAL = ((13, 14), (81, 178), (311, 402))
_MAR_HORIZONTAL = (78, 308)

# Đỉnh MAR phải cao hơn mức nền bấy nhiêu lần thì mới coi là có ngáp thật.
# Dưới mức đó, "đỉnh" chỉ là nhiễu landmark và ngưỡng sinh ra sẽ cho qua nửa
# video — đúng loại nhãn rác đang phải sửa.
_MIN_OPEN_RATIO = 1.5


def mouth_aspect_ratio(landmarks: Sequence) -> float | None:
    """Khẩu độ dọc / bề ngang miệng. Trả None khi hình học suy biến.

    Là một TỈ LỆ nên bất biến với khoảng cách camera; nếu không thì mọi ngưỡng
    chỉ đúng cho đúng một cự ly chụp. Chia cho 0 sẽ lặng lẽ thành `inf` rồi
    thắng luôn ngôi "frame ngáp rộng nhất video", nên chặn thẳng.
    """
    def dist(a: int, b: int) -> float:
        return float(np.hypot(landmarks[a].x - landmarks[b].x,
                              landmarks[a].y - landmarks[b].y))

    width = dist(*_MAR_HORIZONTAL)
    if width <= 1e-9:
        return None
    return sum(dist(t, b) for t, b in _MAR_VERTICAL) / (len(_MAR_VERTICAL) * width)


def action_of(stem: str) -> str | None:
    """'yawn', 'open', hoặc None theo tên video Mirror.

    'Talking&Yawning' là nhãn ghép ở mức video — nhưng ở mức frame thì MAR tự
    tách được. Vẫn bỏ qua trong v1 để không trộn thêm một nguồn bất định vào
    lúc chưa đo được gì; xem ghi chú trong tools/yawdd_make_crops.py.
    """
    s = stem.lower()
    if "yawning" in s:
        return None if "talking" in s else "yawn"
    if "normal" in s or "talking" in s:
        return "open"
    return None


def subject_of(stem: str) -> str:
    """Subject = giới tính + số participant, vd 'F10'/'M03'.

    Không chứa `_`, `-` hay `.` để hàm tách subject của manifest lấy đúng token
    đầu tiên; một người luôn về cùng một subject dù quay Dash hay Mirror.
    """
    m = re.match(r"(\d+)-(Male|Female)", stem, re.IGNORECASE)
    if not m:
        return stem.replace(" ", "")
    return f"{m.group(2)[0].upper()}{int(m.group(1)):02d}"


def yawn_threshold(mars: Mapping[int, float], frac: float = 0.5,
                   base_pct: float = 50.0, peak_pct: float = 95.0) -> float | None:
    """Ngưỡng "miệng đang há rộng" cho RIÊNG video này.

    Nền = phân vị `base_pct` (mức ngậm miệng của chính người này ở chính góc
    máy này), đỉnh = phân vị `peak_pct` chứ không phải max — một frame landmark
    hỏng đủ sức kéo max lên và làm lệch cả thang đo. Ngưỡng nằm giữa hai mức.

    Trả None khi video không có pha há miệng nào đáng kể; khi đó không lấy frame
    `yawn` nào từ video này còn hơn phát ra nhãn rác.
    """
    values = np.asarray([v for v in mars.values() if v is not None], dtype=float)
    if values.size == 0:
        return None
    base = float(np.percentile(values, base_pct))
    peak = float(np.percentile(values, peak_pct))
    if peak <= base or peak < base * _MIN_OPEN_RATIO:
        return None
    return base + frac * (peak - base)


def _spread(items: Sequence[int], cap: int) -> list[int]:
    """Lấy `cap` phần tử trải đều trên `items`, luôn giữ hai đầu."""
    if cap <= 0 or not items:
        return []
    if len(items) <= cap:
        return list(items)
    if cap == 1:
        return [items[len(items) // 2]]
    idx = np.linspace(0, len(items) - 1, cap).round().astype(int)
    return [items[i] for i in dict.fromkeys(idx.tolist())]


def pick_yawn_frames(mars: Mapping[int, float], threshold: float | None,
                     cap: int) -> list[int]:
    """Frame để gán nhãn `yawn`: những frame vượt ngưỡng, trải đều theo THỜI GIAN.

    Trải theo thời gian chứ không lấy top-K theo MAR: top-K dồn hết vào đúng
    đỉnh ngáp và model chỉ thấy một tư thế duy nhất. Trải đều cho cả pha mở,
    đỉnh và pha khép của cùng một cái ngáp.
    """
    if threshold is None:
        return []
    hit = sorted(i for i, v in mars.items() if v is not None and v >= threshold)
    return _spread(hit, cap)


def pick_open_frames(mars: Mapping[int, float], cap: int,
                     max_mar: float | None = None) -> list[int]:
    """Frame để gán nhãn `open`, trải đều trên DẢI MAR chứ không theo thời gian.

    Video Talking có cả frame ngậm miệng lẫn frame há khá rộng. Nếu lớp `open`
    chỉ toàn miệng ngậm thì model sẽ gọi mọi cái miệng mở là ngáp — báo động giả
    ngay khi tài xế nói chuyện, tình huống phổ biến nhất trong xe. Trải trên dải
    MAR giữ lại đúng những negative khó đó.

    `max_mar` dùng cho phần miệng-đóng của chính video Yawning: cùng người, cùng
    ánh sáng, xuất hiện ở cả hai lớp thì model không thể lấy danh tính subject
    làm lối tắt thay cho trạng thái miệng.
    """
    usable = [(v, i) for i, v in mars.items()
              if v is not None and (max_mar is None or v < max_mar)]
    if not usable:
        return []
    by_mar = [i for _, i in sorted(usable)]
    return sorted(_spread(by_mar, cap))


def closed_ceiling(mars: Mapping[int, float], pct: float = 50.0) -> float | None:
    """Mức MAR mà dưới đó coi như miệng đang ngậm, cho RIÊNG video này."""
    values = [v for v in mars.values() if v is not None]
    return float(np.percentile(values, pct)) if values else None


def mouth_bbox(landmarks: Sequence, width: int, height: int,
               pad: float = 0.5, min_side: int = 8) -> tuple[int, int, int, int] | None:
    """Khung cắt quanh môi, nới `pad` mỗi phía theo kích thước miệng.

    Nới rộng để crop còn thấy cằm và rãnh mũi-môi — hai chỗ biến dạng rõ khi
    ngáp mà bản thân đường viền môi không kể hết. Trả None khi khung quá nhỏ
    (landmark hỏng, hoặc mặt ở rìa khung hình): resize một dải vài pixel lên
    64x64 chỉ tạo ra một mẫu huấn luyện toàn nhiễu.
    """
    xs = [landmarks[i].x * width for i in LIPS_IDX]
    ys = [landmarks[i].y * height for i in LIPS_IDX]
    pad_x, pad_y = int(pad * (max(xs) - min(xs))), int(pad * (max(ys) - min(ys)))
    x0, x1 = max(int(min(xs)) - pad_x, 0), min(int(max(xs)) + pad_x, width)
    y0, y1 = max(int(min(ys)) - pad_y, 0), min(int(max(ys)) + pad_y, height)
    if x1 - x0 <= min_side or y1 - y0 <= min_side:
        return None
    return x0, y0, x1, y1
