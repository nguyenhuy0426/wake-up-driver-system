# ml/src/dms_ml/models/yawn.py
"""Head ngáp: MobileNetV2 trên ROI miệng.

Trọng số ImageNet được huấn luyện trên ảnh RGB đã chuẩn hoá mean/std. Pipeline
của DMS lại đưa vào BGR chỉ chia 255 (cv2.imread, và native C++ cũng vậy). Lệch
miền đầu vào làm phần pretrained gần như vô dụng — đúng lúc tập ngáp chỉ có
vài nghìn ảnh và rất cần transfer learning.

Cách sửa ở đây là GẤP phép đảo kênh + chuẩn hoá thẳng vào conv đầu tiên, thay
vì thêm một lớp tiền xử lý:
  * không thêm op nào lúc chạy trên Cortex-A72,
  * không thêm op nào cho onnx2tf dịch sai (Gather trên trục kênh là đúng loại
    op hay hỏng khi đổi NCHW -> NHWC),
  * và giữ nguyên hợp đồng "BGR chia 255" mà native C++ đang theo.
"""
import torch
import torch.nn as nn
from torchvision.models import (MobileNet_V2_Weights, MobileNet_V3_Small_Weights,
                                mobilenet_v2, mobilenet_v3_small)

# Hằng số chuẩn hoá của torchvision cho trọng số ImageNet, theo thứ tự RGB.
IMAGENET_MEAN = (0.485, 0.456, 0.406)
IMAGENET_STD = (0.229, 0.224, 0.225)

# cv2.imread trả BGR; kênh i của đầu vào ứng với kênh RGB thứ _BGR_TO_RGB[i].
_BGR_TO_RGB = (2, 1, 0)

_FOLD_FLAG = "_dms_input_folded"


def fold_bgr_imagenet_into_stem(net: nn.Module) -> nn.Module:
    """Gấp "BGR -> RGB rồi (x - mean) / std" vào conv đầu của `net`, tại chỗ.

    Phép tiền xử lý là affine theo từng kênh nên hấp thụ trọn vẹn vào một conv:

        z[c]  = (x[perm[c]] - mean[c]) / std[c]
        W'[:, c'] = W[:, perm[c']] / std[perm[c']]
        b'[o]     = -Σ_{c'} mean[perm[c']] · Σ_{kh,kw} W'[o, c', kh, kw]

    Sai khác duy nhất so với việc chuẩn hoá tường minh nằm ở viền: conv đệm số 0,
    và số 0 trong miền đã chuẩn hoá là "xám trung bình" chứ không phải đen. Sau
    khi gấp, viền được đệm bằng đen thật. Ảnh hưởng giới hạn trong một pixel viền
    của feature map đầu tiên, và ROI miệng thì thông tin nằm ở giữa khung — xem
    `test_fold_only_differs_from_explicit_preprocessing_at_the_padded_border`.

    Raises:
        RuntimeError: khi `net` đã được gấp rồi. Gấp hai lần thì mean/std bị áp
            bình phương, model không báo lỗi mà chỉ lặng lẽ học sai miền.
        TypeError: khi conv đầu không phải Conv2d 3 kênh vào như mong đợi.
    """
    if getattr(net, _FOLD_FLAG, False):
        raise RuntimeError(
            "chuẩn hoá đầu vào đã được gấp vào model này rồi; gấp lần nữa sẽ "
            "áp mean/std hai lần"
        )
    stem = net.features[0][0]
    if not isinstance(stem, nn.Conv2d) or stem.in_channels != 3:
        raise TypeError(
            f"conv đầu phải là Conv2d 3 kênh vào, nhận {type(stem).__name__} "
            f"với in_channels={getattr(stem, 'in_channels', '?')}"
        )

    w = stem.weight.data
    dtype, device = w.dtype, w.device
    mean = torch.tensor(IMAGENET_MEAN, dtype=dtype, device=device)
    std = torch.tensor(IMAGENET_STD, dtype=dtype, device=device)
    perm = list(_BGR_TO_RGB)

    w_new = (w / std.view(1, 3, 1, 1))[:, perm]          # theo thứ tự kênh BGR
    mean_bgr = mean[perm].view(1, 3)                      # mean của kênh BGR
    b_new = -(w_new.sum(dim=(2, 3)) * mean_bgr).sum(dim=1)
    if stem.bias is not None:
        b_new = b_new + stem.bias.data

    folded = nn.Conv2d(3, stem.out_channels, stem.kernel_size, stem.stride,
                       stem.padding, stem.dilation, stem.groups, bias=True,
                       padding_mode=stem.padding_mode, dtype=dtype, device=device)
    folded.weight.data.copy_(w_new)
    folded.bias.data.copy_(b_new)
    net.features[0][0] = folded
    setattr(net, _FOLD_FLAG, True)
    return net


# Backbone khả dụng: (hàm dựng, enum trọng số ImageNet).
#
# Mặc định là MobileNetV2 vì head này BẮT BUỘC phải qua PTQ INT8 (Task 1.4), và
# đó là ràng buộc thiết kế chứ không phải bước hậu kỳ. Đo trên crops_v2, cùng
# seed, cùng recipe, mô phỏng đúng scheme của TFLite (trọng số int8 per-channel,
# kích hoạt per-tensor, hiệu chuẩn bằng 300 ảnh train thật):
#
#   backbone              test F1 FP32   test F1 INT8   tụt
#   MobileNetV3-Small         0.925          0.483      0.442   <- cổng chặn
#   MobileNetV2               0.934          0.930      0.005   <- qua cổng
#
# MobileNetV3-Small hỏng vì hai thứ nó có mà V2 không có: hard-swish (miền
# không chặn trên, nên một outlier kéo giãn scale per-tensor của cả tensor) và
# khối squeeze-excite (nhân hai tensor có dải hoàn toàn khác nhau, kết quả phải
# lượng tử hoá lại). Chín khối như vậy nối tiếp thì sai số dồn đến mức logit
# mất hết thứ tự. Đây là hạn chế đã biết của MobileNetV3 với PTQ — Google cũng
# chỉ phát hành bản INT8 của nó qua QAT.
#
# Trên Cortex-A72 (ARMv8.0-A, không có SDOT) V2 cũng không thiệt: ở 64x64 cả hai
# đều chỉ vài chục MFLOPs, còn hard-swish/SE thì thêm op mà không thêm gì.
_BACKBONES = {
    "mobilenet_v2": (mobilenet_v2, MobileNet_V2_Weights.IMAGENET1K_V1),
    "mobilenet_v3_small": (mobilenet_v3_small, MobileNet_V3_Small_Weights.IMAGENET1K_V1),
}
DEFAULT_BACKBONE = "mobilenet_v2"


def build_yawn_model(pretrained: bool = True,
                     backbone: str = DEFAULT_BACKBONE) -> nn.Module:
    """MobileNetV2 @64x64 trên ROI miệng do landmark mesh cắt ra.

    Nhận BGR đã chia 255 — cùng hợp đồng với native C++; phần đảo kênh và chuẩn
    hoá ImageNet đã nằm sẵn trong trọng số conv đầu.

    Lý do dùng CNN thay vì chỉ MAR: ngưỡng MAR phụ thuộc hình học camera (H8).
    Lý do dùng MobileNetV2 chứ không phải V3-Small: xem bảng đo ở `_BACKBONES`.
    `backbone="mobilenet_v3_small"` vẫn dùng được cho thí nghiệm, nhưng bản INT8
    của nó KHÔNG qua nổi cổng chất lượng.

    Raises:
        ValueError: khi `backbone` không nằm trong `_BACKBONES`.
    """
    if backbone not in _BACKBONES:
        raise ValueError(
            f"backbone {backbone!r} không hỗ trợ; chọn một trong "
            f"{sorted(_BACKBONES)}")
    ctor, weights = _BACKBONES[backbone]
    net = ctor(weights=weights if pretrained else None)
    in_f = net.classifier[-1].in_features
    net.classifier[-1] = nn.Linear(in_f, 1)
    return fold_bgr_imagenet_into_stem(net)


YawnNet = build_yawn_model
