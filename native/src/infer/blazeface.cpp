// native/src/infer/blazeface.cpp — xem dms/blazeface.h cho bối cảnh DMS-06.
#include "dms/blazeface.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <cstddef>

namespace dms {
namespace {

// Đồ hoạ short-range: bốn tầng, ba tầng cuối cùng stride 16 nên bị gộp.
constexpr int kStrides[] = {8, 16, 16, 16};
constexpr size_t kNumLayers = sizeof(kStrides) / sizeof(kStrides[0]);
// aspect_ratios {1.0} cộng interpolated_scale_aspect_ratio 1.0 = 2 anchor/ô.
constexpr int kAnchorsPerCellPerLayer = 2;
constexpr float kAnchorOffset = 0.5f;

float Sigmoid(float logit) {
  const float z = std::max(-kBlazeFaceScoreClip,
                           std::min(kBlazeFaceScoreClip, logit));
  return 1.0f / (1.0f + std::exp(-z));
}

float IoU(const BBox& a, const BBox& b) {
  const float x1 = std::max(a.x, b.x);
  const float y1 = std::max(a.y, b.y);
  const float x2 = std::min(a.x + a.w, b.x + b.w);
  const float y2 = std::min(a.y + a.h, b.y + b.h);
  const float iw = x2 - x1, ih = y2 - y1;
  if (iw <= 0.0f || ih <= 0.0f) return 0.0f;
  const float inter = iw * ih;
  const float uni = a.w * a.h + b.w * b.h - inter;
  return uni > 0.0f ? inter / uni : 0.0f;
}

}  // namespace

std::vector<Anchor> MakeShortRangeAnchors(int input_size) {
  std::vector<Anchor> out;
  out.reserve(kBlazeFaceNumBoxes);
  size_t layer = 0;
  while (layer < kNumLayers) {
    // Gộp các tầng liền kề cùng stride: chúng chia nhau một feature map và
    // chồng anchor lên cùng những ô đó.
    size_t last = layer;
    while (last < kNumLayers && kStrides[last] == kStrides[layer]) ++last;
    const int stride = kStrides[layer];
    const int per_cell =
        static_cast<int>(last - layer) * kAnchorsPerCellPerLayer;
    const int fm = (input_size + stride - 1) / stride;   // ceil
    for (int y = 0; y < fm; ++y) {
      for (int x = 0; x < fm; ++x) {
        const Anchor a{(static_cast<float>(x) + kAnchorOffset) / fm,
                       (static_cast<float>(y) + kAnchorOffset) / fm};
        for (int k = 0; k < per_cell; ++k) out.push_back(a);
      }
    }
    layer = last;
  }
  return out;
}

std::vector<Detection> DecodeBlazeFace(const float* regressors,
                                       const float* scores,
                                       const std::vector<Anchor>& anchors,
                                       int input_size, float score_min) {
  std::vector<Detection> out;
  if (regressors == nullptr || scores == nullptr || input_size <= 0) return out;
  const float scale = static_cast<float>(input_size);

  for (size_t i = 0; i < anchors.size(); ++i) {
    const float score = Sigmoid(scores[i]);
    if (score < score_min) continue;

    // reverse_output_order = true: thứ tự là (dx, dy, w, h), KHÔNG phải
    // (dy, dx, h, w) như quy ước TFLite Detection mặc định.
    const float* b = regressors + i * kBlazeFaceNumCoords;
    const float w = b[2] / scale;
    const float h = b[3] / scale;
    // Hộp suy biến làm CropToRgb trả false mãi; chặn ngay tại nguồn.
    if (!(w > 0.0f) || !(h > 0.0f)) continue;

    const float cx = b[0] / scale + anchors[i].x_center;
    const float cy = b[1] / scale + anchors[i].y_center;
    out.push_back(Detection{score, BBox{cx - w * 0.5f, cy - h * 0.5f, w, h}});
  }
  return out;
}

std::vector<Detection> NonMaxSuppression(const std::vector<Detection>& in,
                                         float iou_threshold) {
  std::vector<const Detection*> order;
  order.reserve(in.size());
  for (const auto& d : in) order.push_back(&d);
  std::stable_sort(order.begin(), order.end(),
                   [](const Detection* a, const Detection* b) {
                     return a->score > b->score;
                   });

  std::vector<Detection> kept;
  for (const Detection* cand : order) {
    bool covered = false;
    for (const auto& k : kept) {
      if (IoU(cand->box, k.box) > iou_threshold) { covered = true; break; }
    }
    if (!covered) kept.push_back(*cand);
  }
  return kept;
}

const Detection* SelectDriverFace(const std::vector<Detection>& in) {
  const Detection* best = nullptr;
  float best_area = 0.0f;
  for (const auto& d : in) {
    const float area = d.box.w * d.box.h;
    if (best == nullptr || area > best_area) { best = &d; best_area = area; }
  }
  return best;
}

BlazeFaceDetector::BlazeFaceDetector(std::unique_ptr<IInferenceEngine> raw,
                                     float score_min, float iou_threshold)
    : BlazeFaceDetector(raw.get(), score_min, iou_threshold) {
  owned_ = std::move(raw);
}

BlazeFaceDetector::BlazeFaceDetector(IInferenceEngine* raw, float score_min,
                                     float iou_threshold)
    : raw_(raw),
      score_min_(score_min),
      iou_threshold_(iou_threshold),
      anchors_(MakeShortRangeAnchors(kBlazeFaceInputSize)),
      scaled_(static_cast<size_t>(kBlazeFaceInputSize) * kBlazeFaceInputSize * 3),
      regressors_(kBlazeFaceNumBoxes * kBlazeFaceNumCoords),
      scores_(kBlazeFaceNumBoxes) {}

bool BlazeFaceDetector::Load(const std::string& model_path, int num_threads) {
  return raw_ != nullptr && raw_->Load(model_path, num_threads);
}

bool BlazeFaceDetector::Invoke(const float* in, size_t in_len, float* out,
                               size_t out_len) {
  // Hợp đồng thượng nguồn là 5 float; nhận khác đi là gọi sai, không phải
  // "không thấy mặt".
  if (raw_ == nullptr || in == nullptr || out == nullptr || out_len != 5)
    return false;
  // PipelineConfig mặc định det_size = 192. Đưa 192x192 vào model 128x128 là
  // đọc lệch tensor: phải hỏng to, không được bịa ra khuôn mặt.
  if (in_len != scaled_.size()) return false;

  // Đồ hoạ chính thức huấn luyện trên [-1,1]; tiền xử lý của pipeline ra [0,1].
  for (size_t i = 0; i < in_len; ++i) scaled_[i] = in[i] * 2.0f - 1.0f;

  const OutputTensor outs[2] = {{regressors_.data(), regressors_.size()},
                                {scores_.data(), scores_.size()}};
  if (!raw_->InvokeMulti(scaled_.data(), scaled_.size(), outs, 2)) return false;

  const auto dets = DecodeBlazeFace(regressors_.data(), scores_.data(),
                                    anchors_, kBlazeFaceInputSize, score_min_);
  const auto kept = NonMaxSuppression(dets, iou_threshold_);
  const Detection* driver = SelectDriverFace(kept);

  // Không có mặt trong khung là chuyện thường, không phải lỗi engine: báo
  // score 0 để pipeline tự đặt has_face_ = false.
  if (driver == nullptr) {
    for (size_t i = 0; i < out_len; ++i) out[i] = 0.0f;
    return true;
  }
  out[0] = driver->score;
  out[1] = driver->box.x;
  out[2] = driver->box.y;
  out[3] = driver->box.w;
  out[4] = driver->box.h;
  return true;
}

}  // namespace dms
