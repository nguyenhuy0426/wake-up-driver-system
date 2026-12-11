// native/tools/eval/dms_eval_capi.cpp — host-only evaluation library.
//
// Exposes the REAL dms::Pipeline (letterbox/crop preprocessing, BlazeFace
// decode + NMS, FaceMesh presence gate, EAR/MAR/head pose, calibration,
// PERCLOS, FSM, CAN encoding) through a small C ABI so a Python script can
// feed it frames and run the TFLite models with LiteRT on a PC. The models
// are invoked through callbacks: the C++ side owns every decision, Python
// only executes the network. This is how the pipeline is tested without a
// Raspberry Pi or an AOSP tree. It is not built into dmsd.
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "dms/blazeface.h"
#include "dms/can_codec.h"
#include "dms/face_mesh.h"
#include "dms/interfaces.h"
#include "dms/memory_sink.h"
#include "dms/pipeline.h"
#include "dms/thresholds.h"

extern "C" {

// Runs one network. `outs[i]` has room for `out_lens[i]` floats, in the
// model's output-tensor order. Returns 1 on success, 0 on failure.
typedef int (*dms_invoke_fn)(void* ctx, const float* in, size_t in_len,
                             float* const* outs, const size_t* out_lens,
                             size_t n_outs);

struct dms_eval_config {
  int detect_every_n;   // 1 for independent still images, 5 on video
  int64_t calib_window_us;
  int64_t calib_min_samples;
};

struct dms_eval_result {
  int32_t state;            // dms::DriverState as int (0xFF = FAULT)
  int32_t face_found;
  int32_t measurement_valid;
  int32_t calibrated;
  float ear;
  float eye_closed_threshold;
  float mar;
  float pitch_deg;
  float yaw_deg;
  float perclos;
  float longest_closure_s;
  uint8_t can_payload[8];   // the frame dmsd would put on the bus
  int32_t can_crc_ok;
};

}  // extern "C"

namespace {

// IInferenceEngine whose Invoke is a C callback (LiteRT on the Python side).
class CallbackEngine : public dms::IInferenceEngine {
 public:
  CallbackEngine(dms_invoke_fn fn, void* ctx) : fn_(fn), ctx_(ctx) {}
  bool Load(const std::string&, int) override { return fn_ != nullptr; }
  bool Invoke(const float* in, size_t in_len, float* out, size_t out_len) override {
    const dms::OutputTensor t{out, out_len};
    return InvokeMulti(in, in_len, &t, 1);
  }
  bool InvokeMulti(const float* in, size_t in_len, const dms::OutputTensor* outs,
                   size_t n_outs) override {
    if (fn_ == nullptr || in == nullptr || outs == nullptr || n_outs == 0 ||
        n_outs > kMaxOuts)
      return false;
    float* ptrs[kMaxOuts];
    size_t lens[kMaxOuts];
    for (size_t i = 0; i < n_outs; ++i) {
      ptrs[i] = outs[i].data;
      lens[i] = outs[i].len;
    }
    return fn_(ctx_, in, in_len, ptrs, lens, n_outs) == 1;
  }

 private:
  static constexpr size_t kMaxOuts = 4;
  dms_invoke_fn fn_;
  void* ctx_;
};

// Holds exactly one caller-owned I420 frame per Tick.
class PushFrameSource : public dms::IFrameSource {
 public:
  bool Open() override { return true; }
  void Close() override {}
  bool NextFrame(dms::Frame* out) override {
    if (!pending_) return false;
    *out = frame_;
    pending_ = false;
    return true;
  }
  void Push(const dms::Frame& f) {
    frame_ = f;
    pending_ = true;
  }

 private:
  dms::Frame frame_;
  bool pending_ = false;
};

struct Evaluator {
  PushFrameSource src;
  std::unique_ptr<dms::BlazeFaceDetector> det;
  std::unique_ptr<dms::FaceMeshEstimator> mesh;
  dms::MemoryCanSink can;
  std::unique_ptr<dms::Pipeline> pipe;
  dms::Signals last_signals;
  dms::DriverState last_state = dms::DriverState::kCalibrating;
  uint32_t can_id = 0;
};

}  // namespace

extern "C" {

void* dms_eval_create(const dms_eval_config* cfg, dms_invoke_fn det_fn,
                      void* det_ctx, dms_invoke_fn mesh_fn, void* mesh_ctx) {
  if (cfg == nullptr || det_fn == nullptr || mesh_fn == nullptr) return nullptr;
  if (cfg->detect_every_n < 1 || cfg->calib_window_us <= 0 ||
      cfg->calib_min_samples < 1)
    return nullptr;
  auto ev = std::make_unique<Evaluator>();
  ev->det = std::make_unique<dms::BlazeFaceDetector>(
      std::make_unique<CallbackEngine>(det_fn, det_ctx));
  ev->mesh = std::make_unique<dms::FaceMeshEstimator>(
      std::make_unique<CallbackEngine>(mesh_fn, mesh_ctx));
  dms::PipelineConfig pc;
  pc.detect_every_n = cfg->detect_every_n;
  pc.calib_window_us = cfg->calib_window_us;
  pc.calib_min_samples = static_cast<size_t>(cfg->calib_min_samples);
  ev->can_id = pc.can_id;
  ev->pipe = std::make_unique<dms::Pipeline>(&ev->src, ev->det.get(),
                                             ev->mesh.get(), &ev->can,
                                             dms::Thresholds{}, pc);
  Evaluator* raw = ev.get();
  ev->pipe->SetObserver([raw](const dms::Frame&, const dms::Signals& s,
                              dms::DriverState st) {
    raw->last_signals = s;
    raw->last_state = st;
  });
  if (!ev->pipe->Start()) return nullptr;
  return ev.release();
}

// I420 planar frame, timestamps in microseconds (monotonic, caller-owned).
// Returns 1 when the frame was processed and `out` is filled.
int dms_eval_push_i420(void* handle, const uint8_t* y, const uint8_t* u,
                       const uint8_t* v, int width, int height, int y_stride,
                       int uv_stride, int64_t ts_us, dms_eval_result* out) {
  auto* ev = static_cast<Evaluator*>(handle);
  if (ev == nullptr || y == nullptr || u == nullptr || v == nullptr ||
      out == nullptr || width < 2 || height < 2 || y_stride < width ||
      uv_stride < (width + 1) / 2)
    return 0;
  dms::Frame f;
  f.ts_us = ts_us;
  f.width = width;
  f.height = height;
  f.y = y;
  f.u = u;
  f.v = v;
  f.y_stride = y_stride;
  f.uv_stride = uv_stride;
  f.uv_pixel_stride = 1;
  ev->src.Push(f);
  ev->can.Clear();
  if (!ev->pipe->Tick() || ev->can.sent().empty()) return 0;

  const dms::Signals& s = ev->last_signals;
  out->state = static_cast<int32_t>(ev->last_state);
  out->face_found = s.face_found ? 1 : 0;
  out->measurement_valid = s.measurement_valid ? 1 : 0;
  out->calibrated = s.calibrated ? 1 : 0;
  out->ear = s.ear;
  out->eye_closed_threshold = s.eye_closed_threshold;
  out->mar = s.mar;
  out->pitch_deg = s.pitch_deg;
  out->yaw_deg = s.yaw_deg;
  out->perclos = s.perclos;
  out->longest_closure_s = s.longest_closure_s;
  std::memcpy(out->can_payload, ev->can.sent().back().payload, 8);
  dms::DmsPayload decoded;
  out->can_crc_ok = dms::Decode(out->can_payload, ev->can_id, &decoded) ? 1 : 0;
  return 1;
}

void dms_eval_destroy(void* handle) {
  auto* ev = static_cast<Evaluator*>(handle);
  if (ev == nullptr) return;
  ev->pipe->Stop();
  delete ev;
}

size_t dms_eval_result_size(void) { return sizeof(dms_eval_result); }

}  // extern "C"
