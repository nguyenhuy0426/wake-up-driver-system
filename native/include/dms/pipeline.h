// native/include/dms/pipeline.h
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "dms/blazeface.h"
#include "dms/calibration.h"
#include "dms/fsm.h"
#include "dms/geometry.h"
#include "dms/interfaces.h"
#include "dms/perclos.h"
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
  float face_expand = 1.25f;
  int64_t calib_window_us = 60'000'000;
  size_t calib_min_samples = 60;
  int64_t perclos_window_us = 30'000'000;
  uint8_t seq_start = 0;       // main.cpp phát heartbeat seq 0 trước khi mở camera
  std::string det_model_path;
  std::string mesh_model_path;
  int num_threads = 2;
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
  Calibrator calib_;
  Perclos perclos_;
  DrowsinessFsm fsm_;
  PipelineStats stats_;

  std::vector<float> det_in_, mesh_in_, mesh_out_;
  Rect face_{0, 0, 0, 0};
  bool has_face_ = false;
  // Sức khoẻ CAN là kết quả lần Send gần nhất, không phải "sink != null".
  bool can_ok_ = true;
  uint8_t seq_;
  int64_t prev_ts_us_ = -1;
};

}  // namespace dms
