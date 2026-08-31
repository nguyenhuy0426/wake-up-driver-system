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
def evaluate(model, loader, device) -> dict:
    model.eval()
    probs, labels = [], []
    for x, y in loader:
        probs.append(torch.sigmoid(model(x.to(device))).cpu().numpy().ravel())
        labels.append(y.numpy().ravel())
    p, y = np.concatenate(probs), np.concatenate(labels)
    thr, f1 = best_f1_threshold(y, p)
    pred = (p >= thr).astype(int)
    tp = int(((pred == 1) & (y == 1)).sum()); fp = int(((pred == 1) & (y == 0)).sum())
    fn = int(((pred == 0) & (y == 1)).sum())
    return {"f1": f1, "threshold": thr,
            "precision": tp / max(tp + fp, 1), "recall": tp / max(tp + fn, 1)}
