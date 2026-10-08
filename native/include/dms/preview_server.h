// native/include/dms/preview_server.h
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>
#include <string>
#include <chrono>
#include "dms/fsm.h"

#include "dms/frame.h"
#include "dms/geometry.h"
#include "dms/types.h"

namespace dms {

// Server phát khung hình xem trước (preview) phục vụ ứng dụng Android Dashboard.
// Chạy trên luồng riêng, lắng nghe 127.0.0.1:port (mặc định 8888).
// Khung hình thu nhỏ xuống 320x180 định dạng BMP 24-bit kèm bounding box tracking.
class PreviewServer {
 public:
  explicit PreviewServer(int port = 8888);
  ~PreviewServer();

  bool Start();
  void Stop();

  void UpdateFrame(const Frame& f, const Rect& face, bool has_face, DriverState state,
                   const Signals& signals = {});
  int port() const { return port_; }

 private:
  void Run();
  void EncodeBmp(const Frame& f, const Rect& face, bool has_face, DriverState state,
                 const Signals& signals);
  void Serve(int client_fd);

  int port_;
  int server_fd_ = -1;
  std::atomic<bool> running_{false};
  std::thread worker_;
  std::mutex mutex_;
  std::vector<uint8_t> latest_bmp_;
  std::string metadata_;
  uint64_t sequence_ = 0;
  std::chrono::steady_clock::time_point updated_{};
};

}  // namespace dms
