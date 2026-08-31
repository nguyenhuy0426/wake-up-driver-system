# ml/src/dms_ml/models/yawn.py
import torch.nn as nn
from torchvision.models import mobilenet_v3_small, MobileNet_V3_Small_Weights

def build_yawn_model(pretrained: bool = True) -> nn.Module:
    """MobileNetV3-Small @64x64 RGB trên ROI miệng do landmark mesh cắt ra.
    Lý do dùng CNN thay vì chỉ MAR: ngưỡng MAR phụ thuộc hình học camera (H8)."""
    weights = MobileNet_V3_Small_Weights.IMAGENET1K_V1 if pretrained else None
    net = mobilenet_v3_small(weights=weights)
    in_f = net.classifier[-1].in_features
    net.classifier[-1] = nn.Linear(in_f, 1)
    return net

YawnNet = build_yawn_model
