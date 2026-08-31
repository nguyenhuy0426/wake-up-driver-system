// native/tools/bench_engine.cpp — chạy TRÊN THIẾT BỊ, không phải host
// Dùng: bench_engine <model.tflite> <n_threads> <n_iters>
// In ra p50/p95 ms. PHẢI chạy cả bản FP32 lẫn INT8 rồi so sánh (H2).
// Nếu INT8 không nhanh hơn FP32 đáng kể, ĐỪNG dùng INT8 — A72 không có SDOT.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>
#include <unistd.h>
#include "dms/engine.h"

namespace {

double NowMs() {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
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
  if (argc < 4) {
    fprintf(stderr, "Dùng: %s <model.tflite> <n_threads> <n_iters>\n", argv[0]);
    return 2;
  }
  const std::string model_path = argv[1];
  const int num_threads = atoi(argv[2]);
  const int n_iters = atoi(argv[3]);

  dms::TfliteEngine engine;
  if (!engine.Load(model_path, num_threads)) {
    fprintf(stderr, "Load(%s, %d) thất bại\n", model_path.c_str(), num_threads);
    return 1;
  }

  // Input size từ chính interpreter là không truy cập được qua IInferenceEngine;
  // bench dùng buffer 1K float và out 1K float — model BlazeFace/mesh 192²
  // nhỏ hơn nhiều nên không vượt. Lỗi được phát hiện qua return false.
  std::vector<float> in(1024, 0.5f), out(1024);
  if (!engine.Invoke(in.data(), in.size(), out.data(), out.size())) {
    fprintf(stderr, "Invoke đầu tiên thất bại — kiểm tra io shape model\n");
    return 1;
  }

  for (int i = 0; i < 10; ++i)  // warm-up: governor/allocator cần ổn định
    if (!engine.Invoke(in.data(), in.size(), out.data(), out.size())) return 1;

  std::vector<double> ms(static_cast<size_t>(n_iters));
  for (int i = 0; i < n_iters; ++i) {
    double t0 = NowMs();
    if (!engine.Invoke(in.data(), in.size(), out.data(), out.size())) return 1;
    ms[i] = NowMs() - t0;
  }
  std::sort(ms.begin(), ms.end());
  double p50 = ms[static_cast<size_t>(n_iters * 0.5)];
  double p95 = ms[static_cast<size_t>(n_iters * 0.95)];

  printf("model=%s threads=%d iters=%d\n", model_path.c_str(), num_threads, n_iters);
  printf("p50=%.3f ms p95=%.3f ms\n", p50, p95);
  PrintCpuInfo();
  return 0;
}
