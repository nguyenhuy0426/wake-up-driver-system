# ml/tests/test_yawn.py
import torch
from dms_ml.models.yawn import build_yawn_model

def test_yawn_accepts_rgb_64_and_returns_logit():
    net = build_yawn_model(pretrained=False)
    assert net(torch.randn(4, 3, 64, 64)).shape == (4, 1)

def test_yawn_head_replaced_for_binary_task():
    net = build_yawn_model(pretrained=False)
    last = [m for m in net.modules() if isinstance(m, torch.nn.Linear)][-1]
    assert last.out_features == 1, "head ImageNet 1000 lớp chưa được thay"
