// native/include/dms/blazeface.h
//
// DMS-06: adapter giữa BlazeFace short-range (đồ hoạ chính thức của MediaPipe)
// và hợp đồng 5 float {score,x,y,w,h} mà Pipeline::MaybeDetect đọc.
//
// Model KHÔNG trả hộp. Nó trả 896 hộp thô neo theo anchor SSD, cùng 896 logit
// chưa qua sigmoid, trên input 128x128 miền [-1,1]. Mọi bước dịch nghĩa đó
// nằm ở đây, tách khỏi TFLite để chạy và kiểm được trên host.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "dms/interfaces.h"

namespace dms {

// Hằng số của đồ hoạ short-range. Đổi model là đổi cả bộ này, nên chúng phải
// hiện diện ở đây chứ không rải rác dưới dạng số ma thuật.
constexpr int kBlazeFaceInputSize = 128;
constexpr size_t kBlazeFaceNumBoxes = 896;
constexpr size_t kBlazeFaceNumCoords = 16;   // 4 hộp + 6 landmark (x,y)
constexpr float kBlazeFaceScoreClip = 100.0f;

// fixed_anchor_size = true nên bề rộng/cao anchor luôn là 1: chỉ tâm có nghĩa.
struct Anchor {
  float x_center = 0.0f;
  float y_center = 0.0f;
};

// Toạ độ chuẩn hoá [0,1] theo khung ĐÃ letterbox, đúng miền mà CropToRgb đọc.
struct BBox {
  float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

struct Detection {
  float score = 0.0f;
  BBox box;
};

// Dựng đúng bộ anchor của SsdAnchorsCalculator: strides {8,16,16,16}, hai
// anchor mỗi ô cho mỗi tầng, ba tầng stride 16 gộp thành 6 anchor mỗi ô.
std::vector<Anchor> MakeShortRangeAnchors(int input_size);

// regressors: kBlazeFaceNumBoxes * kBlazeFaceNumCoords, đơn vị PIXEL input.
// scores: kBlazeFaceNumBoxes logit thô.
std::vector<Detection> DecodeBlazeFace(const float* regressors,
                                       const float* scores,
                                       const std::vector<Anchor>& anchors,
                                       int input_size, float score_min);

std::vector<Detection> NonMaxSuppression(const std::vector<Detection>& in,
                                         float iou_threshold);

// Tài xế = khuôn mặt LỚN nhất (gần camera nhất), không phải điểm cao nhất.
// Trả nullptr khi rỗng. Con trỏ trỏ vào `in`, sống đúng bằng `in`.
const Detection* SelectDriverFace(const std::vector<Detection>& in);

// Bọc một engine thô nhiều tensor ra và phát ra hợp đồng 5 float.
// KHÔNG sở hữu engine: vòng đời do phía gọi giữ.
class BlazeFaceDetector : public IInferenceEngine {
 public:
  // Không sở hữu: vòng đời do phía gọi giữ (dùng trong test).
  explicit BlazeFaceDetector(IInferenceEngine* raw, float score_min = 0.5f,
                             float iou_threshold = 0.3f);
  // Sở hữu: main.cpp trả về đúng MỘT unique_ptr cho pipeline, nên engine thô
  // phải sống bên trong adapter chứ không có chỗ nào khác giữ nó hộ.
  explicit BlazeFaceDetector(std::unique_ptr<IInferenceEngine> raw,
                             float score_min = 0.5f,
                             float iou_threshold = 0.3f);

  bool Load(const std::string& model_path, int num_threads) override;
  bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) override;

 private:
  std::unique_ptr<IInferenceEngine> owned_;   // null khi không sở hữu
  IInferenceEngine* raw_;
  float score_min_;
  float iou_threshold_;
  std::vector<Anchor> anchors_;
  std::vector<float> scaled_;      // input đã đổi sang [-1,1]
  std::vector<float> regressors_;
  std::vector<float> scores_;
};

}  // namespace dms
