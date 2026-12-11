// native/include/dms/pipeline.h
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dms/blazeface.h"
#include "dms/calibration.h"
#include "dms/fsm.h"
#include "dms/geometry.h"
#include "dms/interfaces.h"
#include "dms/perclos.h"
#include "dms/preview_server.h"
#include "dms/thresholds.h"
#include "dms/types.h"
#include "dms/vhal_publisher.h"

namespace dms {

struct PipelineConfig {
  uint32_t can_id = 0x18FFD010;
  int detect_every_n = 5;      // chỉ áp dụng KHI đang bám được mặt
  // DMS-06: detector là BlazeFace short-range, input CỐ ĐỊNH 128x128. Con số
  // này quyết định cỡ đệm mà tiền xử lý đưa thẳng cho engine, nên lệch nó là
  // mọi Invoke trả false — và trên host với FakeEngine (bỏ qua in_len) thì
  // không có gì đỏ để báo.
  int det_size = kBlazeFaceInputSize;
  int mesh_size = 192;
  float det_score_min = 0.5f;  // ngưỡng điểm tin cậy của BlazeFace
  // ROI cho mesh = bbox detector nới x1.5, đúng tỉ lệ face_landmark được huấn
  // luyện. Đo trên 317 khung thật: x1.25 tách mở/nhắm +0.034, x1.5 +0.085.
  float face_expand = 1.5f;
  // Gamma sau khi kéo dải độ sáng ROI cho mesh (xem NormalizeRoiContrast).
  float mesh_roi_gamma = 0.8f;
  int64_t calib_window_us = 60'000'000;
  size_t calib_min_samples = 60;
  int64_t calib_max_freeze_us = Calibrator::kDefaultMaxFreezeUs;
  int64_t perclos_window_us = 30'000'000;
  uint8_t seq_start = 0;       // main.cpp phát heartbeat seq 0 trước khi mở camera
  std::string det_model_path;
  std::string mesh_model_path;
  int num_threads = 2;
  int preview_port = 0;        // > 0 để bật HTTP Preview Server (e.g. 8888)
};

struct PipelineStats {
  uint64_t frames = 0;
  uint64_t detector_runs = 0;
  uint64_t mesh_runs = 0;
  uint64_t faces = 0;
  uint64_t send_failures = 0;
  uint64_t vhal_failures = 0;
  float fps = 0.0f;
  DriverState state = DriverState::kCalibrating;
};

// Ghép nguồn khung, hai engine suy luận và sink CAN thành một vòng lặp.
// Pipeline KHÔNG sở hữu con trỏ nào được truyền vào và không tự pacing —
// nhịp do người gọi giữ (xem DropLatePacer), nhờ vậy test chạy được ở thời
// gian ảo mà không phải ngủ thật.
class Pipeline {
 public:
  Pipeline(IFrameSource* src, IInferenceEngine* det, IInferenceEngine* mesh,
           ICanSink* sink, Thresholds t, PipelineConfig cfg = {});

  // VHAL chỉ tồn tại trên thiết bị, nên nó là tuỳ chọn: không cắm thì
  // pipeline vẫn chạy và chỉ phát CAN.
  void SetVhalSink(IVhalSink* sink) { vhal_ = VhalPublisher(sink); }
  void SetPreviewServer(std::unique_ptr<PreviewServer> s) { preview_server_ = std::move(s); }

  // Called once per Tick with the measured signals and the FSM decision.
  // Used by host evaluation tools (native/tools/eval) to log per-frame
  // EAR/MAR/pose without parsing CAN frames. Optional; empty by default.
  using Observer = std::function<void(const Frame&, const Signals&, DriverState)>;
  void SetObserver(Observer obs) { observer_ = std::move(obs); }

  bool Start();
  bool Tick();   // false khi nguồn khung cạn
  void Stop();
  const PipelineStats& stats() const { return stats_; }

 private:
  void UpdateFps(int64_t ts_us);
  void MaybeDetect(const Frame& f);
  bool RunMesh(const Frame& f);
  Signals Measure(const Frame& f);
  void Publish(DriverState st, const Signals& s, int64_t ts_us);
  void PublishVhal(DriverState st, const Signals& s, int64_t ts_us);

  IFrameSource* src_;
  IInferenceEngine* det_;
  IInferenceEngine* mesh_;
  ICanSink* sink_;
  Thresholds t_;
  PipelineConfig cfg_;

  VhalPublisher vhal_{nullptr};
  std::unique_ptr<PreviewServer> preview_server_;
  Observer observer_;
  Calibrator calib_;
  Perclos perclos_;
  DrowsinessFsm fsm_;
  PipelineStats stats_;

  std::vector<float> det_in_, mesh_in_, mesh_out_;
  Rect face_{0, 0, 0, 0};
  bool has_face_ = false;
  // Khung trước có bằng chứng MẮT ở mức báo động không — chỉ khi đó việc học
  // baseline mới bị khoá (xem EyeEvidenceAlarming).
  bool eye_hot_ = false;
  // Sức khoẻ CAN là kết quả lần Send gần nhất, không phải "sink != null".
  bool can_ok_ = true;
  uint8_t seq_;
  int64_t prev_ts_us_ = -1;

  struct EmaFilter {
    float alpha = 0.5f;
    float val = 0.0f;
    bool initialized = false;
    float Filter(float in) {
      if (!initialized) { val = in; initialized = true; }
      else { val = alpha * in + (1.0f - alpha) * val; }
      return val;
    }
    void Reset() { initialized = false; }
  };
  EmaFilter pitch_filter_{0.4f, 0.0f, false};
  EmaFilter yaw_filter_{0.4f, 0.0f, false};
  EmaFilter ear_filter_{0.7f, 0.0f, false};
};

}  // namespace dms
