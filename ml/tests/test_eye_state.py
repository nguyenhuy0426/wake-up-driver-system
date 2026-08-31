import torch
from dms_ml.models.eye_state import EyeStateNet

def test_output_shape_is_single_logit_per_sample():
    net = EyeStateNet()
    out = net(torch.randn(8, 1, 24, 24))
    assert out.shape == (8, 1)

def test_param_count_fits_latency_budget():
    n = sum(p.numel() for p in EyeStateNet().parameters())
    assert n < 60_000, f"quá nặng cho ngân sách 2-5ms trên A72: {n} tham số"

def test_gradients_flow():
    net = EyeStateNet()
    loss = net(torch.randn(4, 1, 24, 24)).sum()
    loss.backward()
    assert all(p.grad is not None for p in net.parameters() if p.requires_grad)
