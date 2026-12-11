// native/tools/bench_engine.cpp — chạy TRÊN THIẾT BỊ, không phải host
// Dùng: bench_engine <model.tflite> <n_threads> <n_iters>
// In ra p50/p95 ms. PHẢI chạy cả bản FP32 lẫn INT8 rồi so sánh (H2).
// Nếu INT8 không nhanh hơn FP32 đáng kể, ĐỪNG dùng INT8 — A72 không có SDOT.
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>
#include <unistd.h>
#include "dms/engine.h"

namespace {

constexpr int kWarmupIters = 10;      // governor/allocator cần ổn định
constexpr long kMaxThreads = 16;
constexpr long kMaxIters = 1'000'000;

double NowMs() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

// Số nguyên dương trong [1, max]; atoi() cũ biến "abc" thành 0 và n_iters=0
// làm chỉ số p50/p95 đọc ngoài mảng.
bool ParsePositive(const char* s, long max, long* out) {
  errno = 0;
  char* end = nullptr;
  const long v = std::strtol(s, &end, 10);
  if (errno != 0 || end == s || *end != '\0' || v < 1 || v > max) return false;
  *out = v;
  return true;
}

void PrintCpuInfo() {
  long n = sysconf(_SC_NPROCESSORS_ONLN);
  printf("nproc: %ld\n", n);
  FILE* f = fopen("/proc/cpuinfo", "r");
  if (!f) return;
  char line[512];
  while (fgets(line, sizeof(line), f)) {
    // MHz cuối cùng của mỗi core là đủ để biết big.LITTLE đang chạy mức nào
    if (char* m = strstr(line, "cpu MHz")) printf("%s", m);
  }
  fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
  long num_threads = 0, n_iters = 0;
  if (argc < 4 || !ParsePositive(argv[2], kMaxThreads, &num_threads) ||
      !ParsePositive(argv[3], kMaxIters, &n_iters)) {
    fprintf(stderr, "Dùng: %s <model.tflite> <n_threads 1..%ld> <n_iters 1..%ld>\n",
            argv[0], kMaxThreads, kMaxIters);
    return 2;
  }
  const std::string model_path = argv[1];

  dms::TfliteEngine engine;
  if (!engine.Load(model_path, static_cast<int>(num_threads))) {
    fprintf(stderr, "Load(%s, %ld) thất bại\n", model_path.c_str(), num_threads);
    return 1;
  }

  // Cỡ buffer lấy từ chính model (tensor vào 0 / ra 0). Invoke() chỉ đọc
  // tensor ra 0, đủ để đo thời gian cả với model hai đầu ra (BlazeFace, mesh).
  std::vector<float> in(engine.input_elems(), 0.5f), out(engine.output_elems());
  if (in.empty() || out.empty() ||
      !engine.Invoke(in.data(), in.size(), out.data(), out.size())) {
    fprintf(stderr, "Invoke đầu tiên thất bại — kiểm tra io shape model\n");
    return 1;
  }

  for (int i = 0; i < kWarmupIters; ++i)
    if (!engine.Invoke(in.data(), in.size(), out.data(), out.size())) return 1;

  std::vector<double> ms(static_cast<size_t>(n_iters));
  for (size_t i = 0; i < ms.size(); ++i) {
    double t0 = NowMs();
    if (!engine.Invoke(in.data(), in.size(), out.data(), out.size())) return 1;
    ms[i] = NowMs() - t0;
  }
  std::sort(ms.begin(), ms.end());
  const double p50 = ms[(ms.size() - 1) / 2];
  const double p95 = ms[(ms.size() - 1) * 95 / 100];

  printf("model=%s threads=%ld iters=%ld in=%zu out0=%zu\n", model_path.c_str(),
         num_threads, n_iters, in.size(), out.size());
  printf("p50=%.3f ms p95=%.3f ms\n", p50, p95);
  PrintCpuInfo();
  return 0;
}
