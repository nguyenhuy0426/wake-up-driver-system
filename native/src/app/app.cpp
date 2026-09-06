// native/src/app/app.cpp
#include "dms/app.h"

#include <cstdio>
#include <cstdlib>

#include "dms/can_codec.h"

namespace dms {

std::string UsageText(const std::string& argv0) {
  return "dùng: " + argv0 +
         " [--iface can0|none] [--models DIR] [--engine tflite|fake]\n"
         "        [--fps N] [--frames N] [--detect-every N] [--threads N]\n";
}

bool ParseArgs(int argc, char** argv, Options* o) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--help" || a == "-h") return false;
    if (i + 1 >= argc) {
      std::fprintf(stderr, "dmsd: thiếu giá trị cho %s\n", a.c_str());
      return false;
    }
    const std::string v = argv[++i];
    if (a == "--iface") o->iface = v;
    else if (a == "--models") o->models = v;
    else if (a == "--engine") o->engine = v;
    else if (a == "--fps") o->fps = std::atoi(v.c_str());
    else if (a == "--frames") o->frames = std::atoi(v.c_str());
    else if (a == "--detect-every") o->detect_every = std::atoi(v.c_str());
    else if (a == "--threads") o->threads = std::atoi(v.c_str());
    else {
      // Tuỳ chọn gõ sai mà bị bỏ qua nghĩa là dmsd chạy với cấu hình KHÁC
      // cái người vận hành nghĩ mình đã đặt — im lặng và sai.
      std::fprintf(stderr, "dmsd: tuỳ chọn lạ %s\n", a.c_str());
      return false;
    }
  }
  // fps = 0 làm DropLatePacer chia cho 0; detect_every = 0 làm chia dư cho 0.
  return o->fps > 0 && o->detect_every > 0 && o->threads > 0;
}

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

bool SendBootHeartbeat(ICanSink* sink, uint32_t can_id) {
  DmsPayload p;
  p.state = DriverState::kCalibrating;
  p.seq = 0;
  uint8_t buf[8];
  Encode(p, can_id, buf);
  return sink->Send(can_id, buf);
}

}  // namespace dms
