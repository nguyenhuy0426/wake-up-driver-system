import torch, torch.nn as nn
from .metrics import best_f1_threshold
import numpy as np

def train_one_epoch(model, loader, opt, device, smoothing=0.05) -> float:
    model.train()
    crit = nn.BCEWithLogitsLoss()
    total, n = 0.0, 0
    for x, y in loader:
        x, y = x.to(device), y.to(device).float().unsqueeze(1)
        y = y * (1 - smoothing) + 0.5 * smoothing        # label smoothing
        opt.zero_grad(set_to_none=True)
        loss = crit(model(x), y)
        loss.backward(); opt.step()
        total += loss.item() * x.size(0); n += x.size(0)
    return total / max(n, 1)

@torch.no_grad()
def evaluate(model, loader, device, threshold: float | None = None,
             plateau_tol: float = 0.01) -> dict:
    """Đo model trên `loader`.

    `threshold=None`: tự quét ngưỡng tối ưu TRÊN CHÍNH tập này — chỉ dùng cho
    fold val (chọn ngưỡng, early stop). Con số F1 thu được đã được tối ưu trên
    tập đang đo nên lạc quan hơn thực tế; không được báo cáo nó như hiệu năng
    cuối cùng.

    `threshold=<số>`: áp ngưỡng đã chốt từ val lên fold test. Đây mới là con số
    dùng để báo cáo và để cổng chất lượng gác.

    `plateau_tol` mặc định 0.01, KHÔNG phải 0. Đường F1 theo ngưỡng của head
    yawn gần như phẳng ở đỉnh, nên argmax rơi vào mép vùng phẳng và ngưỡng nhảy
    loạn giữa các epoch (0.216 -> 0.719 trong khi val F1 chỉ nhúc nhích
    0.965 -> 0.975). Chốt giữa vùng phẳng thì điểm vận hành không nằm trên vách.
    Đo lại trên chính probs của lần chạy đó (crops_v2, MobileNetV2), độ tụt F1
    test khi lượng tử hoá:

        tol=0.0   : 0.9263 -> 0.8911   tụt 0.0352
        tol=0.01  : 0.9263 -> 0.9133   tụt 0.0131   <- mặc định
        tol=0.05  : 0.9288 -> 0.8633   tụt 0.0655

    tol quá rộng lại phản tác dụng: vùng phẳng nuốt cả những ngưỡng thật sự tệ
    hơn, và trung vị bị kéo ra khỏi đỉnh.
    """
    model.eval()
    probs, labels = [], []
    for x, y in loader:
        probs.append(torch.sigmoid(model(x.to(device))).cpu().numpy().ravel())
        labels.append(y.numpy().ravel())
    if not probs:
        raise ValueError("evaluate() nhận loader rỗng — không có gì để đo")
    p, y = np.concatenate(probs), np.concatenate(labels)
    if threshold is None:
        thr, f1 = best_f1_threshold(y, p, plateau_tol=plateau_tol)
    else:
        thr = float(threshold)
        pred_ = (p >= thr).astype(int)
        tp_ = float(((pred_ == 1) & (y == 1)).sum())
        denom = pred_.sum() + (y == 1).sum()
        f1 = float(2.0 * tp_ / denom) if denom else 0.0
    pred = (p >= thr).astype(int)
    tp = int(((pred == 1) & (y == 1)).sum()); fp = int(((pred == 1) & (y == 0)).sum())
    fn = int(((pred == 0) & (y == 1)).sum())
    return {"f1": f1, "threshold": thr,
            "precision": tp / max(tp + fp, 1), "recall": tp / max(tp + fn, 1)}
