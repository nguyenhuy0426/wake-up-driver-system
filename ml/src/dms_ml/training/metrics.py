import numpy as np

def best_f1_threshold(y_true: np.ndarray, y_prob: np.ndarray,
                      plateau_tol: float = 0.0) -> tuple[float, float]:
    """Quét ngưỡng trên tập val. Dùng 0.5 cứng là sai khi lớp mất cân bằng.

    Quét vector hoá thay cho vòng lặp Python: hàm này chạy mỗi epoch cho mỗi
    head, và trên tập val ~17k ảnh thì bản cũ (một lần `f1_score` cho MỖI xác
    suất phân biệt) mất ~45 giây một lần gọi — cỡ 40 phút trong ngân sách 9 giờ
    của Kaggle, tiêu vào việc đo chứ không phải học.

    Ứng viên ngưỡng là các giá trị phân biệt của `y_prob`, so bằng `>=`. Điểm
    suy biến "mọi mẫu đều dương" bị loại. Khi nhiều ngưỡng cùng F1 cao nhất thì
    lấy ngưỡng NHỎ NHẤT — thiên về recall, đúng hướng cho cảnh báo buồn ngủ.

    `plateau_tol` (mặc định 0.0 = giữ nguyên hành vi cũ) chống lại việc argmax
    rơi vào MÉP của vùng phẳng. Gần đỉnh, đường cong F1-theo-ngưỡng gần như
    nằm ngang nên argmax do nhiễu quyết định: trên Kaggle, ngưỡng val tốt nhất
    của head yawn nhảy 0.216 -> 0.719 qua các epoch trong khi val F1 chỉ đi từ
    0.965 đến 0.975. Ngưỡng ở mép dưới cho test recall = 1.0000 kèm 23 dương
    tính giả, và chỉ cần lượng tử hoá dịch logit một chút là thêm ~12 âm tính
    biên vượt qua — đủ để cổng chất lượng FAIL vì một thứ không phải lỗi model.

    Với `plateau_tol > 0`, ứng viên là mọi ngưỡng có F1 >= max - tol (vùng
    phẳng) và hàm trả về ngưỡng ở GIỮA vùng đó. Đổi lại tối đa `tol` F1 trên
    val, ta được một điểm vận hành không nằm sát vách — ổn định qua epoch, qua
    fold, và qua lượng tử hoá. F1 trả về là F1 THẬT tại ngưỡng đã chọn, không
    phải F1 cực đại.

    Raises:
        ValueError: khi phép quét không tìm được điểm vận hành hợp lệ nào —
            tập rỗng, xác suất hằng số, hoặc val không có mẫu dương. Trả về
            0.5 trong những trường hợp đó là tệ hơn hẳn: 0.5 chưa từng được
            thử trên dữ liệu này, nên model sẽ được triển khai với một ngưỡng
            tuỳ tiện mà không ai biết.
    """
    if not 0.0 <= float(plateau_tol) <= 1.0:
        raise ValueError(f"plateau_tol phải trong [0, 1], nhận {plateau_tol}")
    y_true = np.asarray(y_true).ravel()
    y_prob = np.asarray(y_prob, dtype=np.float64).ravel()
    if y_true.size == 0 or y_prob.size == 0:
        raise ValueError("best_f1_threshold cần tập val khác rỗng")
    if y_true.size != y_prob.size:
        raise ValueError(f"lệch độ dài: {y_true.size} nhãn vs {y_prob.size} xác suất")
    pos = (y_true == 1)
    n_pos = int(pos.sum())
    if n_pos == 0:
        # Không có mẫu dương thì F1 bằng 0 ở MỌI ngưỡng: phép quét không mang
        # thông tin nào. Đây luôn là lỗi tập dữ liệu (chia nhầm fold, sai đường
        # dẫn), không phải một model tồi — phải chặn thay vì bịa ra ngưỡng.
        raise ValueError(
            "tập val không có mẫu dương nào — mọi ngưỡng đều cho F1 = 0. "
            "Kiểm tra lại việc chia fold theo subject và đường dẫn dataset.")

    order = np.argsort(-y_prob, kind="stable")       # giảm dần, giữ thứ tự gốc
    p_sorted, y_sorted = y_prob[order], pos[order]
    # Ứng viên = ranh giới cuối của mỗi cụm xác suất bằng nhau; các mẫu bằng
    # nhau phải cùng vào hoặc cùng ra, đó chính là ngữ nghĩa của `>=`.
    last = np.flatnonzero(np.diff(p_sorted))
    cut = np.concatenate([last, [p_sorted.size - 1]])
    cut = cut[cut < p_sorted.size - 1]               # bỏ điểm suy biến toàn-dương
    if cut.size == 0:
        raise ValueError(
            "không có ngưỡng nào cho điểm vận hành hợp lệ; kiểm tra lại tập val "
            "(xác suất hằng số, hoặc không có mẫu dương nào)"
        )
    n_pred = cut + 1                                  # số mẫu được dự đoán dương
    tp = np.cumsum(y_sorted)[cut]
    f1 = 2.0 * tp / (n_pred + n_pos)
    # `cut` đi theo ngưỡng GIẢM dần, nên ứng viên cuối cùng đạt max chính là
    # ngưỡng nhỏ nhất trong số các ngưỡng hoà nhau.
    best_i = int(f1.size - 1 - np.argmax(f1[::-1]))
    if plateau_tol > 0.0:
        # Trung vị theo CHỈ SỐ của vùng phẳng, không phải trung vị giá trị
        # ngưỡng: các ứng viên thưa không đều nhau (dồn cục ở chỗ nhiều mẫu),
        # nên trung vị giá trị sẽ bị kéo về phía cụm dày. Trung vị chỉ số cho
        # điểm cân bằng về SỐ MẪU ở hai bên, đúng thứ ta muốn ổn định.
        on_plateau = np.flatnonzero(f1 >= f1[best_i] - plateau_tol)
        best_i = int(on_plateau[on_plateau.size // 2])
    return float(p_sorted[cut[best_i]]), float(f1[best_i])
