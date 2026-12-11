// native/src/pipeline/pipeline.cpp
#include "dms/pipeline.h"

#include <algorithm>
#include <cmath>

#include "dms/can_codec.h"
#include "dms/features.h"
#include "dms/head_pose.h"
#include "dms/preprocess.h"

namespace dms {
namespace {

constexpr size_t kMeshPoints = 468;
constexpr size_t kDetOutputs = 5;   // {score, x, y, w, h}

int8_t SaturateDeg(float deg) {
  return static_cast<int8_t>(std::clamp(deg, -128.0f, 127.0f));
}

// NaN/Inf lọt qua mọi phép so sánh mà không kích hoạt nhánh nào, nên phải
// chặn tường minh chứ không dựa vào `> 0.0f`.
inline bool Usable(float v) { return std::isfinite(v) && v > 0.0f; }

}  // namespace

Pipeline::Pipeline(IFrameSource* src, IInferenceEngine* det, IInferenceEngine* mesh,
                   ICanSink* sink, Thresholds t, PipelineConfig cfg)
    : src_(src), det_(det), mesh_(mesh), sink_(sink), t_(t), cfg_(cfg),
      calib_(cfg.calib_window_us, cfg.calib_min_samples,
             Calibrator::kDefaultStaleUs, cfg.calib_max_freeze_us),
      perclos_(cfg.perclos_window_us),
      fsm_(t),
      seq_(cfg.seq_start) {
  det_in_.resize(static_cast<size_t>(cfg_.det_size) * cfg_.det_size * 3);
  mesh_in_.resize(static_cast<size_t>(cfg_.mesh_size) * cfg_.mesh_size * 3);
  mesh_out_.resize(kMeshPoints * 3);
  if (cfg_.preview_port > 0) {
    preview_server_ = std::make_unique<PreviewServer>(cfg_.preview_port);
  }
}

bool Pipeline::Start() {
  if (!src_ || !det_ || !mesh_ || !sink_) return false;
  if (!det_->Load(cfg_.det_model_path, cfg_.num_threads)) return false;
  if (!mesh_->Load(cfg_.mesh_model_path, cfg_.num_threads)) return false;
  if (!src_->Open()) return false;
  if (!sink_->Open()) return false;
  if (preview_server_) {
    preview_server_->Start();
  }
  return true;
}

void Pipeline::Stop() {
  if (preview_server_) {
    preview_server_->Stop();
  }
  // Khai "không biết" TRƯỚC khi đóng: nếu không, giá trị KSS cuối cùng nằm
  // lại trong property store và cụm đồng hồ hiển thị nó mãi mãi.
  if (vhal_.sink() != nullptr) vhal_.PublishUnknown(prev_ts_us_ < 0 ? 0 : prev_ts_us_);
  src_->Close();
  sink_->Close();
}

void Pipeline::UpdateFps(int64_t ts_us) {
  if (prev_ts_us_ >= 0 && ts_us > prev_ts_us_) {
    const float inst = 1e6f / static_cast<float>(ts_us - prev_ts_us_);
    stats_.fps = stats_.fps <= 0.0f ? inst : 0.8f * stats_.fps + 0.2f * inst;
  }
  prev_ts_us_ = ts_us;
}

void Pipeline::MaybeDetect(const Frame& f) {
  // Mất bám thì dò LẠI NGAY mỗi frame; đợi tới nhịp thứ N sẽ mù thêm N-1
  // frame mỗi lần tài xế quay đầu lại.
  const bool due = !has_face_ || ((stats_.frames - 1) % cfg_.detect_every_n) == 0;
  if (!due) return;

  ++stats_.detector_runs;
  LetterboxToRgb(f, cfg_.det_size, det_in_.data());
  float out[kDetOutputs] = {0, 0, 0, 0, 0};
  if (!det_->Invoke(det_in_.data(), det_in_.size(), out, kDetOutputs) ||
      out[0] < cfg_.det_score_min) {
    has_face_ = false;
    return;
  }
  // Crop PHẢI lấy từ frame gốc, nên bbox được đưa ngược về toạ độ full-res
  // trước khi nới rộng (H9).
  const LetterboxParams p = ComputeLetterbox(f.width, f.height, cfg_.det_size);
  const Rect boxed{out[1], out[2], out[3], out[4]};
  face_ = ExpandRect(MapToFullRes(boxed, p, f.width, f.height, cfg_.det_size),
                     cfg_.face_expand);
  has_face_ = true;
}

bool Pipeline::RunMesh(const Frame& f) {
  if (!CropToRgb(f, face_, cfg_.mesh_size, mesh_in_.data())) return false;
  // Mặt ngược sáng buổi tối chỉ chiếm vài mức xám: kéo dải theo chính ROI.
  NormalizeRoiContrast(mesh_in_.data(),
                       static_cast<size_t>(cfg_.mesh_size) * cfg_.mesh_size,
                       cfg_.mesh_roi_gamma);
  ++stats_.mesh_runs;
  return mesh_->Invoke(mesh_in_.data(), mesh_in_.size(), mesh_out_.data(),
                       mesh_out_.size());
}

Signals Pipeline::Measure(const Frame& f) {
  Signals s;
  s.face_found = has_face_;
  float ear = -1.0f;
  if (has_face_ && RunMesh(f)) {
    const float* p = mesh_out_.data();
    const float l = ComputeEAR(p, true), r = ComputeEAR(p, false);
    if (Usable(l) && Usable(r)) {
      const float raw_ear = 0.5f * (l + r);
      ear = ear_filter_.Filter(raw_ear);
    } else {
      ear_filter_.Reset();
    }
    const float mar = ComputeMAR(p);
    s.mar = std::isfinite(mar) ? std::max(mar, 0.0f) : 0.0f;
    const HeadPose hp = EstimateHeadPose(p);
    if (hp.valid && std::isfinite(hp.pitch_deg) && std::isfinite(hp.yaw_deg)) {
      s.pitch_deg = pitch_filter_.Filter(hp.pitch_deg);
      s.yaw_deg = yaw_filter_.Filter(hp.yaw_deg);
    } else {
      pitch_filter_.Reset();
      yaw_filter_.Reset();
    }
  } else {
    ear_filter_.Reset();
    pitch_filter_.Reset();
    yaw_filter_.Reset();
  }
  // Sức khoẻ PHÉP ĐO, không phải sức khoẻ bbox. Đây là điểm mà DMS-01 sinh ra:
  // mesh hỏng mà vẫn khai face_found thì FSM tưởng nó đang nhìn thấy tài xế.
  s.measurement_valid = Usable(ear);
  if (s.measurement_valid) ++stats_.faces;

  // Không học trong lúc báo động DO MẮT: EAR lúc đó chính là cái bất thường
  // vừa bị phát hiện, học nó vào baseline là tự tay tắt báo động (DMS-02).
  // Báo động do tư thế đầu thì không nói gì về mí mắt, nên vẫn được học.
  const bool freeze = IsAlarmingState(fsm_.state()) && eye_hot_;
  const bool was_ready = calib_.IsReady();
  calib_.Feed(ear, !freeze, f.ts_us);
  // Bỏ hiệu chuẩn thì các mốc "nhắm" đã chấm theo baseline cũ cũng vô nghĩa;
  // giữ chúng lại là kéo hệ thống về CRITICAL ngay sau khi học lại.
  if (was_ready && !calib_.IsReady()) perclos_.Reset();
  s.calibrated = calib_.IsReady();
  s.ear = ear;
  s.eye_closed_threshold = s.calibrated ? calib_.P80Threshold() : -1.0f;
  // Trước khi hiệu chuẩn xong, PERCLOS là KHÔNG BIẾT chứ không phải 0. Nạp
  // ear=-1 để Perclos ghi khoảng đó là chưa đo được thay vì "mắt mở".
  perclos_.Update(s.calibrated ? ear : -1.0f,
                  s.calibrated ? calib_.P80Threshold() : 0.0f, f.ts_us);
  s.perclos = perclos_.Value();
  s.longest_closure_s = perclos_.LongestClosureSec();
  eye_hot_ = EyeEvidenceAlarming(s, t_);
  return s;
}

void Pipeline::Publish(DriverState st, const Signals& s, int64_t ts_us) {
  DmsPayload p;
  p.state = st;
  p.perclos_pct = EncodePerclos(s.perclos);
  p.fps_x4 = EncodeFps(stats_.fps);
  p.seq = seq_++;
  p.flags = static_cast<uint8_t>((s.mar >= t_.mar_yawn ? 0x01 : 0) |
                                 (s.pitch_deg > t_.pitch_down_deg ? 0x02 : 0) |
                                 (std::fabs(s.yaw_deg) > t_.yaw_off_deg ? 0x04 : 0) |
                                 (s.calibrated ? 0x08 : 0));
  p.pitch_deg = SaturateDeg(s.pitch_deg);
  p.yaw_deg = SaturateDeg(s.yaw_deg);
  uint8_t buf[8];
  Encode(p, cfg_.can_id, buf);
  // Bus rớt không dừng vòng lặp: tài xế vẫn đang lái, và dmsd phải còn sống
  // để phát lại ngay khi bus lên.
  can_ok_ = sink_->Send(cfg_.can_id, buf);
  if (!can_ok_) ++stats_.send_failures;

  PublishVhal(st, s, ts_us);
}

// Song song với CAN: property chuẩn DDAW cho phần còn lại của xe (H15), cộng
// property vendor mang sức khoẻ cho ứng dụng (DMS-08). Không cắm sink thì
// không làm gì — đừng đếm đó là hỏng, vì trên host vốn không có VHAL.
void Pipeline::PublishVhal(DriverState st, const Signals& s, int64_t ts_us) {
  if (vhal_.sink() == nullptr) return;
  if (!vhal_.Publish(st, s.perclos, ts_us)) ++stats_.vhal_failures;

  DmsStatus h;
  // Đang ở trong Tick, ngay sau một NextFrame thành công: khung có về thật.
  h.camera_ok = true;
  // Sức khoẻ SUY LUẬN, không phải sức khoẻ bbox: mesh phải ra được EAR dùng
  // được thì chuỗi detector→mesh mới thực sự chạy (cùng lý lẽ với DMS-01).
  h.inference_ok = s.measurement_valid;
  h.can_ok = can_ok_;
  h.calibrated = s.calibrated;
  // Chưa hiệu chuẩn xong thì PERCLOS là KHÔNG BIẾT, không phải 0%.
  h.perclos = s.calibrated ? s.perclos : -1.0f;
  h.fps = stats_.fps;
  h.frames = stats_.frames;
  h.send_failures = stats_.send_failures;
  h.vhal_failures = stats_.vhal_failures;
  if (!vhal_.PublishStatus(h, ts_us)) ++stats_.vhal_failures;
}

bool Pipeline::Tick() {
  Frame f;
  if (!src_->NextFrame(&f)) return false;
  ++stats_.frames;
  UpdateFps(f.ts_us);
  MaybeDetect(f);
  const Signals s = Measure(f);
  stats_.state = fsm_.Step(s, f.ts_us);
  Publish(stats_.state, s, f.ts_us);
  if (preview_server_) {
    preview_server_->UpdateFrame(f, face_, has_face_, stats_.state, s);
  }
  if (observer_) observer_(f, s, stats_.state);
  return true;
}

}  // namespace dms
