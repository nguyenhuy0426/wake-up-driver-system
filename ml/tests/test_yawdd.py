# ml/tests/test_yawdd.py
"""Nhãn mức-FRAME cho YawDD.

Bản đầu gán nhãn theo TÊN VIDEO: mọi frame lấy từ `...-Yawning.avi` đều thành
`yawn`. Nhưng một video Yawning dài 400-800 frame chỉ ngáp vài giây. Đo trực
tiếp trên 4 video Yawning đầu tiên (MAR dày, bước 5 frame): trong 12 frame mà
`sample_positions` lấy đều, chỉ 1-6 frame thực sự há miệng rộng — tức khoảng
70% lớp `yawn` bị dán nhãn sai. Đó là lý do head ngáp về đúng mức đoán mò
(F1 0.5192 trên val).

Các test dưới đây chốt cách chọn frame theo MAR thay cho cách suy từ tên file.
"""
import pytest

from dms_ml.datasets.yawdd import (LIPS_IDX, action_of, closed_ceiling,
                                   mouth_aspect_ratio, mouth_bbox,
                                   pick_open_frames, pick_yawn_frames,
                                   subject_of, yawn_threshold)


class _P:
    """Landmark tối giản: chỉ cần .x/.y như mediapipe trả về."""
    __slots__ = ("x", "y")

    def __init__(self, x, y):
        self.x, self.y = x, y


def _mouth(gap: float, width: float = 0.20, scale: float = 1.0):
    """Bộ landmark giả với khẩu độ dọc `gap` và bề ngang `width`."""
    pts = [_P(0.0, 0.0) for _ in range(478)]
    for top, bot in ((13, 14), (81, 178), (311, 402)):
        pts[top] = _P(0.5 * scale, (0.5 - gap / 2) * scale)
        pts[bot] = _P(0.5 * scale, (0.5 + gap / 2) * scale)
    pts[78] = _P((0.5 - width / 2) * scale, 0.5 * scale)
    pts[308] = _P((0.5 + width / 2) * scale, 0.5 * scale)
    return pts


def test_mar_separates_an_open_mouth_from_a_closed_one():
    assert mouth_aspect_ratio(_mouth(0.01)) < mouth_aspect_ratio(_mouth(0.30))


def test_mar_is_scale_invariant():
    """Ảnh chụp gần hay xa thì tỉ lệ phải như nhau — nếu không, ngưỡng nào cũng
    chỉ đúng cho đúng một khoảng cách camera."""
    assert mouth_aspect_ratio(_mouth(0.2, scale=1.0)) == pytest.approx(
        mouth_aspect_ratio(_mouth(0.2, scale=3.0)))


def test_mar_refuses_a_degenerate_mouth_width():
    # Chia cho 0 sẽ lặng lẽ cho inf rồi trở thành "frame ngáp rộng nhất video".
    pts = _mouth(0.2)
    pts[308] = _P(pts[78].x, pts[78].y)
    assert mouth_aspect_ratio(pts) is None


def _yawning_video(n=400, burst=(180, 210), low=0.10, high=0.85):
    """MAR của một video Yawning điển hình: miệng đóng gần hết thời lượng,
    một đợt há rộng ngắn ở giữa."""
    return {i: (high if burst[0] <= i < burst[1] else low) for i in range(0, n, 5)}


def test_threshold_lands_between_the_closed_and_the_open_level():
    mars = _yawning_video()
    thr = yawn_threshold(mars)
    assert 0.10 < thr < 0.85


def test_threshold_is_per_video_so_camera_geometry_cannot_shift_it():
    """MAR tuyệt đối khác hẳn giữa người: đo được med 0.028 ở subject 1 và
    med 0.235 ở subject 10. Một ngưỡng cứng chung sẽ hoặc bỏ sót toàn bộ
    subject này hoặc nhận nhầm toàn bộ subject kia (H8)."""
    tight = yawn_threshold(_yawning_video(low=0.03, high=0.40))
    wide = yawn_threshold(_yawning_video(low=0.24, high=0.61))
    assert tight < 0.40 and wide > 0.24 and tight < wide


def test_threshold_is_none_when_the_mouth_never_opens():
    # Landmark hỏng cả video, hoặc video bị gán nhãn sai. Không có gì để chọn.
    assert yawn_threshold({i: 0.12 for i in range(0, 400, 5)}) is None


def test_picks_only_the_frames_where_the_mouth_is_actually_open():
    """ĐÂY là lỗi gốc. Lấy đều toàn video thì phần lớn frame `yawn` là miệng
    đóng; nhãn nhiễu tới mức head không học được gì."""
    mars = _yawning_video()
    picked = pick_yawn_frames(mars, yawn_threshold(mars), cap=12)
    assert picked, "phải chọn được frame trong đợt ngáp"
    assert all(180 <= i < 210 for i in picked), \
        f"chọn cả frame ngoài đợt ngáp: {sorted(set(picked) - set(range(180, 210)))}"


def test_picks_nothing_rather_than_noise_when_no_frame_qualifies():
    assert pick_yawn_frames({i: 0.12 for i in range(0, 400, 5)}, None, cap=12) == []


def test_picked_yawn_frames_spread_across_the_open_phase():
    """Lấy top-K theo MAR sẽ dồn hết vào đúng đỉnh ngáp. Trải đều theo THỜI GIAN
    trong đoạn há miệng cho model thấy cả pha mở, đỉnh và pha khép."""
    mars = {i: (0.1 + 0.02 * i if i < 40 else 0.9) for i in range(0, 100, 2)}
    picked = pick_yawn_frames(mars, 0.5, cap=5)
    assert len(picked) == 5 and picked == sorted(picked)
    assert picked[-1] - picked[0] > 20


def test_open_frames_span_the_whole_mar_range_to_keep_hard_negatives():
    """Video Talking có cả frame ngậm miệng lẫn frame há khá rộng. Nếu chỉ giữ
    frame ngậm miệng, model sẽ gọi MỌI cái miệng mở là ngáp — kể cả tài xế đang
    nói chuyện, tức báo động giả ngay trong tình huống phổ biến nhất."""
    mars = {i: i / 100.0 for i in range(0, 100, 2)}
    picked = pick_open_frames(mars, cap=10)
    vals = [mars[i] for i in picked]
    assert len(picked) == 10
    assert min(vals) < 0.1 and max(vals) > 0.8


def test_open_frames_can_be_capped_below_a_mar_ceiling():
    """Dùng cho phần miệng-đóng của chính video Yawning: cùng người, cùng ánh
    sáng, ở cả hai lớp — chặn model học nhận diện subject thay vì trạng thái
    miệng. Frame trong pha ngáp phải bị loại khỏi lớp `open`."""
    mars = _yawning_video()
    picked = pick_open_frames(mars, cap=10, max_mar=0.5)
    assert picked and all(mars[i] < 0.5 for i in picked)


def test_open_frames_returns_nothing_below_an_impossible_ceiling():
    assert pick_open_frames(_yawning_video(), cap=10, max_mar=0.0) == []


@pytest.mark.parametrize("stem,want", [
    ("34-MaleNoGlasses-Yawning", "yawn"),
    ("43-MaleNoGlasses-Normal", "open"),
    ("17-MaleNoGlasses-Talking", "open"),
    ("30-MaleGlasses-Talking&Yawning", None),   # nhãn ghép, không tách được
])
def test_action_of(stem, want):
    assert action_of(stem) == want


@pytest.mark.parametrize("stem,want", [
    ("34-MaleNoGlasses-Yawning", "M34"),
    ("1-FemaleNoGlasses-Yawning", "F01"),
])
def test_subject_of(stem, want):
    assert subject_of(stem) == want


def test_closed_ceiling_is_the_videos_own_neutral_level():
    assert closed_ceiling(_yawning_video(low=0.10, high=0.85)) == pytest.approx(0.10)


def test_closed_ceiling_is_none_without_usable_frames():
    assert closed_ceiling({}) is None


def _face(cx=0.5, cy=0.5, half=0.05):
    pts = [_P(cx, cy) for _ in range(478)]
    for k, i in enumerate(LIPS_IDX):
        pts[i] = _P(cx + (half if k % 2 else -half), cy + (half if k < 10 else -half))
    return pts


def test_mouth_bbox_pads_around_the_lips():
    box = mouth_bbox(_face(), 640, 480)
    x0, y0, x1, y1 = box
    # môi rộng 0.1*640 = 64px, nới 50% mỗi phía -> ~128px
    assert 120 <= x1 - x0 <= 136 and 0 <= x0 < x1 <= 640


def test_mouth_bbox_is_clipped_to_the_frame():
    x0, y0, x1, y1 = mouth_bbox(_face(cx=0.02, cy=0.02), 640, 480)
    assert x0 == 0 and y0 == 0


def test_mouth_bbox_refuses_a_crop_too_small_to_carry_information():
    # Landmark hỏng dồn cả miệng vào vài pixel; resize lên 64x64 chỉ ra nhiễu.
    assert mouth_bbox(_face(half=0.001), 64, 48) is None
