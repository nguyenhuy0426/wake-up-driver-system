import pytest
import torch
import torch.nn as nn

from dms_ml.training.loop import evaluate, train_one_epoch

SMOOTHING = 0.05


def _fixed_linear(weight: float, bias: float) -> nn.Linear:
    """Linear(1,1) với tham số cố định: logit = weight * x + bias."""
    m = nn.Linear(1, 1)
    with torch.no_grad():
        m.weight.fill_(weight)
        m.bias.fill_(bias)
    return m


def _batch(xs: list[float], ys: list[int]):
    return torch.tensor(xs).unsqueeze(1), torch.tensor(ys)


def test_epoch_loss_weights_by_sample_not_by_batch():
    # Batch to (3 mẫu, dự đoán đúng) và batch nhỏ (1 mẫu, sai bét). Trung bình
    # theo batch sẽ cho mẫu lẻ loi kia sức nặng ngang ba mẫu kia gộp lại và
    # thổi phồng loss báo cáo; trung bình theo mẫu mới là con số thật.
    model = _fixed_linear(1.0, 0.0)
    loader = [_batch([10.0, 10.0, 10.0], [1, 1, 1]), _batch([-10.0], [1])]
    frozen = torch.optim.SGD(model.parameters(), lr=0.0)  # tham số không đổi

    reported = train_one_epoch(model, loader, frozen, "cpu", smoothing=SMOOTHING)

    target = 1.0 * (1 - SMOOTHING) + 0.5 * SMOOTHING
    per_sample = nn.BCEWithLogitsLoss()
    easy = per_sample(torch.tensor([[10.0]]), torch.tensor([[target]])).item()
    hard = per_sample(torch.tensor([[-10.0]]), torch.tensor([[target]])).item()

    assert reported == pytest.approx((3 * easy + hard) / 4, rel=1e-5)
    assert reported != pytest.approx((easy + hard) / 2, rel=1e-3)


def test_gradient_step_actually_lowers_the_loss():
    torch.manual_seed(0)
    model = _fixed_linear(0.0, 0.0)
    loader = [_batch([2.0, 2.0, -2.0, -2.0], [1, 1, 0, 0])]
    opt = torch.optim.SGD(model.parameters(), lr=0.5)

    first = train_one_epoch(model, loader, opt, "cpu")
    second = train_one_epoch(model, loader, opt, "cpu")

    assert second < first


def test_evaluate_reports_metrics_at_the_threshold_it_chose():
    model = _fixed_linear(1.0, 0.0)          # logit = x, tách được hoàn toàn
    loader = [_batch([4.0, 3.0, -3.0, -4.0], [1, 1, 0, 0])]

    m = evaluate(model, loader, "cpu")

    assert m["f1"] == pytest.approx(1.0)
    assert m["precision"] == pytest.approx(1.0)
    assert m["recall"] == pytest.approx(1.0)
    assert 0.0 < m["threshold"] < 1.0


def test_evaluate_surfaces_a_broken_val_set_instead_of_inventing_a_threshold():
    # Model hằng số -> mọi xác suất bằng nhau -> không có điểm vận hành hợp lệ.
    # Trước đây best_f1_threshold lặng lẽ trả 0.5, nên evaluate() báo cáo một
    # ngưỡng chưa từng được đo trên tập val này.
    model = _fixed_linear(0.0, 0.0)
    loader = [_batch([1.0, 2.0, 3.0], [0, 1, 1])]

    with pytest.raises(ValueError):
        evaluate(model, loader, "cpu")


def test_evaluate_honours_a_threshold_chosen_elsewhere():
    # Ngưỡng phải chọn trên val rồi ÁP vào test. Nếu evaluate() luôn tự quét lại
    # trên chính tập đang đo, F1 báo cáo là con số đã được tối ưu trên tập đó —
    # lạc quan hơn thực tế, và cổng chất lượng gác trên một số ảo.
    model = _fixed_linear(1.0, 0.0)
    loader = [_batch([4.0, 3.0, -3.0, -4.0], [1, 1, 0, 0])]

    swept = evaluate(model, loader, "cpu")
    fixed = evaluate(model, loader, "cpu", threshold=0.98)

    assert fixed["threshold"] == pytest.approx(0.98)
    assert fixed["f1"] < swept["f1"], "ngưỡng cố định phải thực sự được dùng"
    # sigmoid(4)=0.982 vượt ngưỡng, sigmoid(3)=0.953 thì không -> bắt được 1/2.
    assert fixed["recall"] == pytest.approx(0.5)


def test_evaluate_with_a_fixed_threshold_works_on_a_val_set_with_no_positives():
    # Fold test có thể không có mẫu dương (chia theo subject). Với ngưỡng đã
    # chốt từ val thì vẫn đo được precision/recall, không cần quét gì cả.
    model = _fixed_linear(1.0, 0.0)
    loader = [_batch([-4.0, -3.0], [0, 0])]

    m = evaluate(model, loader, "cpu", threshold=0.5)

    assert m["f1"] == 0.0 and m["threshold"] == pytest.approx(0.5)
