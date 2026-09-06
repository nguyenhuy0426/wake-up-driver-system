// native/src/main.cpp — điểm vào của dmsd (/system/bin/dmsd).
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

#include "dms/can_codec.h"
#include "dms/fake_engine.h"
#include "dms/interfaces.h"
#include "dms/model_thresholds.h"
#include "dms/pacing.h"
#include "dms/pipeline.h"
#include "dms/socketcan_sink.h"
#include "dms/synthetic_source.h"
#include "dms/thresholds.h"
#if defined(DMS_WITH_TFLITE)
#include "dms/engine.h"
#endif

namespace {

volatile std::sig_atomic_t g_stop = 0;
void OnSignal(int) { g_stop = 1; }

struct Options {
  std::string iface = "can0";      // "none" => không mở CAN, chỉ chạy khô
  std::string models = "/system/etc/dms/models";
  std::string engine = "tflite";   // hoặc "fake"
  int fps = 15;
  int frames = 0;                  // 0 = chạy đến khi bị dừng
  int detect_every = 5;
  int threads = 2;
};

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

void Usage(const char* argv0) {
  std::fprintf(stderr,
               "dùng: %s [--iface can0|none] [--models DIR] [--engine tflite|fake]\n"
               "        [--fps N] [--frames N] [--detect-every N] [--threads N]\n",
               argv0);
}

bool ParseArgs(int argc, char** argv, Options* o) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const bool has_value = i + 1 < argc;
    if (a == "--help" || a == "-h") return false;
    if (!has_value) { std::fprintf(stderr, "dmsd: thiếu giá trị cho %s\n", a.c_str()); return false; }
    const std::string v = argv[++i];
    if (a == "--iface") o->iface = v;
    else if (a == "--models") o->models = v;
    else if (a == "--engine") o->engine = v;
    else if (a == "--fps") o->fps = std::atoi(v.c_str());
    else if (a == "--frames") o->frames = std::atoi(v.c_str());
    else if (a == "--detect-every") o->detect_every = std::atoi(v.c_str());
    else if (a == "--threads") o->threads = std::atoi(v.c_str());
    else { std::fprintf(stderr, "dmsd: tuỳ chọn lạ %s\n", a.c_str()); return false; }
  }
  return o->fps > 0 && o->detect_every > 0 && o->threads > 0;
}

// Sink rỗng cho chạy khô trên máy không có CAN. Đếm để log không nói dối
// rằng frame đã lên bus.
class NullCanSink : public dms::ICanSink {
 public:
  bool Open() override { return true; }
  bool Send(uint32_t, const uint8_t*) override { ++sent_; return true; }
  void Close() override {}
  uint64_t sent() const { return sent_; }
 private:
  uint64_t sent_ = 0;
};

// H14: ESP32 báo "mất frame > 1 s" bằng 3 tiếng bíp. Mở camera mất vài giây,
// nên phát một heartbeat kCalibrating NGAY khi socket CAN lên, trước khi
// pipeline khởi động. Đây mới chỉ là một nửa; nửa còn lại là khoảng ân hạn
// sau khi ESP32 tự boot, thuộc firmware Phase 4.
void SendBootHeartbeat(dms::ICanSink* sink, uint32_t can_id) {
  dms::DmsPayload p;
  p.state = dms::DriverState::kCalibrating;
  p.seq = 0;
  uint8_t buf[8];
  dms::Encode(p, can_id, buf);
  sink->Send(can_id, buf);
}

// Mesh giả hợp lý: mắt mở (EAR 0,30), miệng khép (MAR 0,10), đầu chính diện.
// Mesh phẳng sẽ làm EAR suy biến và hiệu chuẩn không bao giờ xong, nên chạy
// khô sẽ không đi qua được đường thật.
std::vector<float> ScriptedMesh() {
  std::vector<float> p(468 * 3, 0.0f);
  auto set = [&p](int i, float x, float y) { p[i * 3] = x; p[i * 3 + 1] = y; };
  set(10, 0.50f, 0.15f);  set(152, 0.50f, 0.85f);  set(1, 0.50f, 0.55f);
  set(33, 0.30f, 0.400f); set(133, 0.40f, 0.400f);            // mắt trái
  set(160, 0.33f, 0.385f); set(144, 0.33f, 0.415f);
  set(158, 0.37f, 0.385f); set(153, 0.37f, 0.415f);
  set(362, 0.60f, 0.400f); set(263, 0.70f, 0.400f);           // mắt phải
  set(385, 0.63f, 0.385f); set(380, 0.63f, 0.415f);
  set(387, 0.67f, 0.385f); set(373, 0.67f, 0.415f);
  set(61, 0.42f, 0.720f); set(291, 0.58f, 0.720f);            // miệng
  set(13, 0.50f, 0.712f); set(14, 0.50f, 0.728f);
  return p;
}

enum class Role { kDetector, kMesh };

std::unique_ptr<dms::IInferenceEngine> MakeEngine(const Options& o, Role role) {
  if (o.engine == "fake") {
    // Chạy khô: bbox giữa khung + mesh kịch bản hoá. Kiểm chứng CAN, pacing,
    // hiệu chuẩn và FSM trên máy chưa có model.
    if (role == Role::kDetector)
      return std::make_unique<dms::FakeEngine>(
          std::vector<float>{0.9f, 0.35f, 0.30f, 0.30f, 0.40f});
    return std::make_unique<dms::FakeEngine>(ScriptedMesh());
  }
#if defined(DMS_WITH_TFLITE)
  (void)role;
  return std::make_unique<dms::TfliteEngine>();
#else
  (void)role;
  std::fprintf(stderr, "dmsd: bản build này không có TFLite, dùng --engine fake\n");
  return nullptr;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  Options o;
  if (!ParseArgs(argc, argv, &o)) { Usage(argv[0]); return 1; }
  std::signal(SIGINT, OnSignal);
  std::signal(SIGTERM, OnSignal);

  // Ngưỡng triển khai LUÔN đọc từ metrics.json cạnh model. Thiếu file thì
  // dừng hẳn: chạy tiếp với 0,5 mặc định sẽ bỏ sót phần lớn mắt nhắm mà
  // không có một dòng lỗi nào.
  const std::string metrics = o.models + "/metrics.json";
  const dms::ModelThresholds mt = dms::LoadModelThresholds(metrics);
  if (o.engine != "fake" && !mt.valid) {
    std::fprintf(stderr, "dmsd: không đọc được ngưỡng từ %s — dừng\n", metrics.c_str());
    return 2;
  }
  if (mt.valid)
    std::fprintf(stderr, "dmsd: ngưỡng eye_state=%.4f yawn=%.4f (từ %s)\n",
                 mt.eye_state, mt.yawn, metrics.c_str());

  dms::PipelineConfig cfg;
  cfg.detect_every_n = o.detect_every;
  cfg.num_threads = o.threads;
  cfg.det_model_path = o.models + "/blazeface.tflite";
  cfg.mesh_model_path = o.models + "/face_mesh.tflite";
  cfg.seq_start = 1;   // seq 0 đã dùng cho heartbeat khởi động

  NullCanSink null_sink;
  dms::SocketCanSink can_sink(o.iface);
  dms::ICanSink* sink =
      (o.iface == "none") ? static_cast<dms::ICanSink*>(&null_sink) : &can_sink;
  if (!sink->Open()) {
    std::fprintf(stderr, "dmsd: không mở được CAN '%s'\n", o.iface.c_str());
    return 3;
  }
  SendBootHeartbeat(sink, cfg.can_id);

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

  dms::DropLatePacer pacer(o.fps);
  while (!g_stop) {
    pacer.BeginTick(MonotonicUs());
    if (!pipe.Tick()) break;
    SleepUs(pacer.NextSleepUs(MonotonicUs()));
  }

  pipe.Stop();
  const dms::PipelineStats& s = pipe.stats();
  std::fprintf(stderr,
               "dmsd: thoát — frames=%llu det=%llu mesh=%llu faces=%llu "
               "send_fail=%llu dropped=%llu fps=%.1f state=%u\n",
               static_cast<unsigned long long>(s.frames),
               static_cast<unsigned long long>(s.detector_runs),
               static_cast<unsigned long long>(s.mesh_runs),
               static_cast<unsigned long long>(s.faces),
               static_cast<unsigned long long>(s.send_failures),
               static_cast<unsigned long long>(pacer.dropped()), s.fps,
               static_cast<unsigned>(s.state));
  return 0;
}
