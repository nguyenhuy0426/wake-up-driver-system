// native/src/main.cpp — điểm vào của dmsd (/system/bin/dmsd).
//
// File này CHỈ nối dây với hệ điều hành: tín hiệu, đồng hồ, giấc ngủ, socket
// CAN thật. Phần thuần logic (tham số, mesh kịch bản, heartbeat khởi động)
// nằm ở dms/app.h vì main() không kiểm thử được.
#include <csignal>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "dms/app.h"
#include "dms/blazeface.h"
#include "dms/fake_engine.h"
#include "dms/interfaces.h"
#include "dms/model_thresholds.h"
#include "dms/pacing.h"
#include "dms/pipeline.h"
#include "dms/socketcan_sink.h"
#include "dms/synthetic_source.h"
#include "dms/thresholds.h"
#include "dms/vehicle_aidl_sink.h"
#if defined(DMS_WITH_TFLITE)
#include "dms/engine.h"
#endif

namespace {

volatile std::sig_atomic_t g_stop = 0;
void OnSignal(int) { g_stop = 1; }

int64_t MonotonicUs() {
  struct timespec ts {};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1'000'000 + ts.tv_nsec / 1000;
}

void SleepUs(int64_t us) {
  if (us <= 0) return;
  struct timespec ts {};
  ts.tv_sec = us / 1'000'000;
  ts.tv_nsec = (us % 1'000'000) * 1000;
  nanosleep(&ts, nullptr);
}

// Sink rỗng cho chạy khô trên máy không có CAN. Số frame đã "gửi" không đếm
// ở đây: PipelineStats::frames là con số duy nhất, và một bộ đếm thứ hai
// không ai đọc chỉ tạo cảm giác sai rằng có gì đó đã lên bus.
class NullCanSink : public dms::ICanSink {
 public:
  bool Open() override { return true; }
  bool Send(uint32_t, const uint8_t*) override { return true; }
  void Close() override {}
};

enum class Role { kDetector, kMesh };

std::unique_ptr<dms::IInferenceEngine> MakeEngine(const dms::Options& o, Role role) {
  if (o.engine == "fake") {
    // Chạy khô: bbox giữa khung + mesh kịch bản hoá. Kiểm chứng CAN, pacing,
    // hiệu chuẩn và FSM trên máy chưa có model.
    if (role == Role::kDetector)
      return std::make_unique<dms::FakeEngine>(
          std::vector<float>{0.9f, 0.35f, 0.30f, 0.30f, 0.40f});
    return std::make_unique<dms::FakeEngine>(dms::ScriptedMesh());
  }
#if defined(DMS_WITH_TFLITE)
  // DMS-06: detector KHÔNG phải là TfliteEngine trần. BlazeFace trả hai tensor
  // thô (hộp neo anchor + logit); đọc thẳng output 0 làm 5 float {score,x,y,w,h}
  // cho ra một khuôn mặt trông hoàn toàn hợp lệ ở toạ độ ngẫu nhiên — hỏng im
  // lặng đúng nghĩa. Adapter sở hữu engine thô vì đây là con trỏ duy nhất.
  if (role == Role::kDetector)
    return std::make_unique<dms::BlazeFaceDetector>(
        std::make_unique<dms::TfliteEngine>());
  return std::make_unique<dms::TfliteEngine>();
#else
  (void)role;
  std::fprintf(stderr, "dmsd: bản build này không có TFLite, dùng --engine fake\n");
  return nullptr;
#endif
}

// Ngưỡng triển khai LUÔN đọc từ metrics.json cạnh model. Thiếu file thì
// dừng hẳn: chạy tiếp với 0,5 mặc định sẽ bỏ sót phần lớn mắt nhắm mà
// không có một dòng lỗi nào.
bool ReportThresholds(const dms::Options& o) {
  const std::string metrics = o.models + "/metrics.json";
  const dms::ModelThresholds mt = dms::LoadModelThresholds(metrics);
  if (o.engine != "fake" && !mt.valid) {
    std::fprintf(stderr, "dmsd: không đọc được ngưỡng từ %s — dừng\n", metrics.c_str());
    return false;
  }
  if (mt.valid)
    std::fprintf(stderr, "dmsd: ngưỡng eye_state=%.4f yawn=%.4f (từ %s)\n",
                 mt.eye_state, mt.yawn, metrics.c_str());
  return true;
}

dms::PipelineConfig MakeConfig(const dms::Options& o) {
  dms::PipelineConfig cfg;
  cfg.detect_every_n = o.detect_every;
  cfg.num_threads = o.threads;
  cfg.det_model_path = o.models + "/blazeface.tflite";
  cfg.mesh_model_path = o.models + "/face_mesh.tflite";
  cfg.seq_start = 1;   // seq 0 đã dùng cho heartbeat khởi động
  return cfg;
}

void RunLoop(dms::Pipeline* pipe, dms::DropLatePacer* pacer) {
  while (!g_stop) {
    pacer->BeginTick(MonotonicUs());
    if (!pipe->Tick()) break;
    SleepUs(pacer->NextSleepUs(MonotonicUs()));
  }
}

void LogExit(const dms::PipelineStats& s, uint64_t dropped) {
  std::fprintf(stderr,
               "dmsd: thoát — frames=%llu det=%llu mesh=%llu faces=%llu "
               "send_fail=%llu vhal_fail=%llu dropped=%llu fps=%.1f state=%u\n",
               static_cast<unsigned long long>(s.frames),
               static_cast<unsigned long long>(s.detector_runs),
               static_cast<unsigned long long>(s.mesh_runs),
               static_cast<unsigned long long>(s.faces),
               static_cast<unsigned long long>(s.send_failures),
               static_cast<unsigned long long>(s.vhal_failures),
               static_cast<unsigned long long>(dropped), s.fps,
               static_cast<unsigned>(s.state));
}

int Run(const dms::Options& o) {
  if (!ReportThresholds(o)) return 2;
  const dms::PipelineConfig cfg = MakeConfig(o);

  NullCanSink null_sink;
  dms::SocketCanSink can_sink(o.iface);
  dms::ICanSink* sink =
      (o.iface == "none") ? static_cast<dms::ICanSink*>(&null_sink) : &can_sink;
  if (!sink->Open()) {
    std::fprintf(stderr, "dmsd: không mở được CAN '%s'\n", o.iface.c_str());
    return 3;
  }
  // Bus hỏng ngay lúc boot phải vào log: im lặng ở đây là mất luôn manh mối
  // duy nhất giải thích vì sao ESP32 kêu 3 tiếng lúc khởi động.
  if (!dms::SendBootHeartbeat(sink, cfg.can_id))
    std::fprintf(stderr, "dmsd: heartbeat khởi động không gửi được lên '%s'\n",
                 o.iface.c_str());

  auto det = MakeEngine(o, Role::kDetector);
  auto mesh = MakeEngine(o, Role::kMesh);
  if (!det || !mesh) { sink->Close(); return 4; }

  // TODO(Task 4.1): thay bằng CameraFrameSource (NDK AImageReader). Nguồn
  // tổng hợp cho phép dmsd chạy end-to-end và phát CAN thật trước khi có
  // camera, đúng phần "lát cắt dọc" của Task 2.9.
  dms::SyntheticFrameSource src(o.frames > 0 ? o.frames : 1 << 30, o.fps);
  dms::Pipeline pipe(&src, det.get(), mesh.get(), sink, dms::Thresholds{}, cfg);
  if (!pipe.Start()) {
    std::fprintf(stderr, "dmsd: pipeline không khởi động được\n");
    sink->Close();
    return 5;
  }

  // DMS-08: nối VHAL nếu có. Không có thì chạy tiếp ở chế độ chỉ CAN —
  // nhưng phải nói ra, vì "im lặng và vẫn chạy" chính là cách một cụm đồng
  // hồ trống trơn trông giống hệt một hệ thống khoẻ mạnh.
  dms::VehicleAidlSink vhal;
  if (vhal.Connect()) {
    pipe.SetVhalSink(&vhal);
    std::fprintf(stderr, "dmsd: đã nối VHAL, công bố DDAW + DMS_STATUS\n");
  } else {
    std::fprintf(stderr, "dmsd: không nối được VHAL — chỉ phát CAN\n");
  }

  dms::DropLatePacer pacer(o.fps);
  RunLoop(&pipe, &pacer);
  pipe.Stop();
  LogExit(pipe.stats(), pacer.dropped());
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  dms::Options o;
  if (!dms::ParseArgs(argc, argv, &o)) {
    std::fputs(dms::UsageText(argv[0]).c_str(), stderr);
    return 1;
  }
  std::signal(SIGINT, OnSignal);
  std::signal(SIGTERM, OnSignal);
  return Run(o);
}
