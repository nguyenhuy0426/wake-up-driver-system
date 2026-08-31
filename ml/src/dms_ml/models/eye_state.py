import torch.nn as nn

class EyeStateNet(nn.Module):
    """CNN 4 tầng cho ảnh mắt xám 24x24. Nhỏ có chủ đích: ngân sách 2-5 ms
    trên Cortex-A72 (ARMv8.0, không SDOT, không FP16)."""
    def __init__(self, width: int = 16):
        super().__init__()
        def block(cin, cout, stride=1):
            return nn.Sequential(
                nn.Conv2d(cin, cout, 3, stride, 1, bias=False),
                nn.BatchNorm2d(cout), nn.ReLU(inplace=True))
        self.features = nn.Sequential(
            block(1, width), block(width, width * 2, 2),
            block(width * 2, width * 2), block(width * 2, width * 4, 2),
            nn.AdaptiveAvgPool2d(1))
        self.head = nn.Linear(width * 4, 1)

    def forward(self, x):
        return self.head(self.features(x).flatten(1))
