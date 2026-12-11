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


import copy

import pytest
from torchvision.models import mobilenet_v3_small

from dms_ml.models.yawn import (IMAGENET_MEAN, IMAGENET_STD,
                                fold_bgr_imagenet_into_stem)


def _reference_preprocess(x_bgr: torch.Tensor) -> torch.Tensor:
    mean = torch.tensor(IMAGENET_MEAN).view(1, 3, 1, 1)
    std = torch.tensor(IMAGENET_STD).view(1, 3, 1, 1)
    return (x_bgr.flip(1) - mean) / std          # BGR -> RGB rồi chuẩn hoá


def _stem_pair(size: int = 64):
    """conv đầu của model gốc (ăn đầu vào đã chuẩn hoá) và của model đã gấp."""
    torch.manual_seed(0)
    base = mobilenet_v3_small(weights=None).eval()
    folded = fold_bgr_imagenet_into_stem(copy.deepcopy(base)).eval()
    x_bgr = torch.rand(2, 3, size, size)
    with torch.no_grad():
        return (folded.features[0][0](x_bgr),
                base.features[0][0](_reference_preprocess(x_bgr)))


def test_stem_fold_reproduces_explicit_preprocessing_exactly():
    """Trọng số ImageNet mong đợi RGB đã chuẩn hoá mean/std; pipeline lại đưa
    vào BGR chỉ chia 255. Lệch miền đầu vào làm pretrained gần như vô dụng —
    đúng lúc dataset chỉ có vài nghìn ảnh và rất cần transfer learning.

    Sửa bằng cách GẤP phép đảo kênh + chuẩn hoá vào conv đầu tiên: không thêm op
    lúc chạy, không phải sửa hợp đồng "/255 BGR" mà native C++ đang theo, và
    không thêm rủi ro cho onnx2tf. Test này chốt phép gấp là chính xác ở mọi vị
    trí mà cửa sổ conv nằm trọn trong ảnh.
    """
    got, want = _stem_pair()
    inner = (slice(None), slice(None), slice(1, -1), slice(1, -1))
    assert torch.allclose(got[inner], want[inner], atol=1e-5, rtol=1e-4)


def test_fold_only_differs_from_explicit_preprocessing_at_the_padded_border():
    """Sai khác duy nhất, và nó có chủ đích.

    Conv đệm số 0. Trong miền đã chuẩn hoá, số 0 nghĩa là "xám trung bình";
    sau khi gấp, viền được đệm bằng đen thật. Không thể vừa gấp vừa giữ nguyên
    ngữ nghĩa đệm bằng một conv duy nhất, và cũng không đáng: sai khác gói gọn
    trong đúng một pixel viền của feature map đầu tiên, còn ROI miệng thì thông
    tin nằm giữa khung. Test này ghim phạm vi đó lại để không ai tưởng phép gấp
    sai ở chỗ khác.
    """
    got, want = _stem_pair()
    diff = (got - want).abs()
    border = torch.ones_like(diff, dtype=torch.bool)
    border[:, :, 1:-1, 1:-1] = False
    assert diff[border].max() > 1e-3, "khác biệt phải nằm ở viền, không phải không có"
    assert diff[~border].max() < 1e-3


def test_folding_twice_is_refused():
    # Gấp hai lần thì mean/std bị áp bình phương và model câm lặng học sai miền.
    torch.manual_seed(0)
    net = fold_bgr_imagenet_into_stem(mobilenet_v3_small(weights=None))
    with pytest.raises(RuntimeError, match="đã được gấp"):
        fold_bgr_imagenet_into_stem(net)


def test_folding_refuses_a_backbone_whose_stem_is_not_a_3_channel_conv():
    net = mobilenet_v3_small(weights=None)
    net.features[0][0] = torch.nn.Identity()
    with pytest.raises(TypeError, match="Conv2d"):
        fold_bgr_imagenet_into_stem(net)


def test_built_model_carries_the_fold():
    net = build_yawn_model(pretrained=False)
    assert getattr(net, "_dms_input_folded", False), \
        "build_yawn_model phải gấp sẵn chuẩn hoá đầu vào"


def test_exports_to_onnx_without_extra_preprocessing_ops():
    """`dynamo` mặc định đã lật sang True ở torch >= 2.9; đường xuất cũ mà
    onnx2tf hiểu được là TorchScript, nên phải ghi rõ dynamo=False."""
    pytest.importorskip("onnx")   # chỉ có khi cài extra `export`
    import io
    net = build_yawn_model(pretrained=False).eval()
    buf = io.BytesIO()
    torch.onnx.export(net, torch.zeros(1, 3, 64, 64), buf, opset_version=13,
                      input_names=["input"], output_names=["logits"], dynamo=False)
    onnx = pytest.importorskip("onnx")
    model = onnx.load_from_string(buf.getvalue())
    onnx.checker.check_model(model)
    # Identity của trọng số có thể đứng trước Conv; chỉ xét đường đầu vào ảnh.
    input_ops = [node.op_type for node in model.graph.node
                 if model.graph.input[0].name in node.input]
    assert input_ops == ["Conv"], \
        f"đầu vào ảnh phải đi thẳng vào Conv, nhận {input_ops}"


# --- Chọn backbone: PTQ INT8 là ràng buộc thiết kế, không phải bước hậu kỳ ---

_HARD_ACTS = (torch.nn.Hardswish, torch.nn.Hardsigmoid)


def test_default_backbone_survives_int8_quantization():
    """Mặc định phải là backbone chỉ dùng ReLU6 — không hard-swish, không SE.

    Đo thật trên crops_v2 (cùng seed, cùng recipe, mô phỏng PTQ per-channel
    weight + per-tensor activation đúng scheme TFLite):

        MobileNetV3-Small: test F1 0.925 FP32 -> 0.483 INT8  (tụt 0.44)
        MobileNetV2      : test F1 0.934 FP32 -> 0.930 INT8  (tụt 0.005)

    Cổng chất lượng cho phép tụt tối đa 0.02, nên MobileNetV3-Small không thể
    xuất xưởng qua đường PTQ. Thủ phạm là hard-swish (miền không chặn trên) và
    khối squeeze-excite (nhân hai tensor, mỗi cái một dải riêng): mỗi lần
    lượng tử hoá lại là một lần dồn sai số, nhân lên qua 9 khối.
    """
    net = build_yawn_model(pretrained=False)
    bad = [type(m).__name__ for m in net.modules() if isinstance(m, _HARD_ACTS)]
    assert not bad, (f"backbone mặc định chứa {sorted(set(bad))} — PTQ INT8 sẽ "
                     f"làm F1 sụp; xem số đo trong docstring")


def test_backbone_is_selectable_for_experiments():
    net = build_yawn_model(pretrained=False, backbone="mobilenet_v3_small")
    assert any(isinstance(m, _HARD_ACTS) for m in net.modules())
    assert net(torch.randn(2, 3, 64, 64)).shape == (2, 1)


def test_unknown_backbone_is_refused():
    with pytest.raises(ValueError, match="backbone"):
        build_yawn_model(pretrained=False, backbone="resnet50")
