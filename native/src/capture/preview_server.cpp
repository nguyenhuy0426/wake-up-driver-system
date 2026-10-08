// native/src/capture/preview_server.cpp
#include "dms/preview_server.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <string>
#include <cstdio>
#include <cerrno>

namespace dms {
namespace {

constexpr int kDstW = 640;
constexpr int kDstH = 360;
constexpr int kHeaderSize = 54;
constexpr int kImgBytes = kDstW * kDstH * 3;
constexpr int kTotalSize = kHeaderSize + kImgBytes;

void WriteUint16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}

void WriteUint32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFF);
  p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
  p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

void WriteBmpHeader(uint8_t* out) {
  std::memset(out, 0, kHeaderSize);
  // BITMAPFILEHEADER (14 bytes)
  out[0] = 'B';
  out[1] = 'M';
  WriteUint32(out + 2, kTotalSize);
  WriteUint32(out + 10, kHeaderSize);

  // BITMAPINFOHEADER (40 bytes)
  WriteUint32(out + 14, 40);
  WriteUint32(out + 18, kDstW);
  WriteUint32(out + 22, kDstH);  // Bottom-up (chuẩn tương thích 100%)
  WriteUint16(out + 26, 1);     // Planes
  WriteUint16(out + 28, 24);    // 24 bpp BGR
  WriteUint32(out + 30, 0);     // BI_RGB uncompressed
  WriteUint32(out + 34, kImgBytes);
  WriteUint32(out + 38, 2835);  // 72 DPI
  WriteUint32(out + 42, 2835);
}

}  // namespace

PreviewServer::PreviewServer(int port) : port_(port) {
  latest_bmp_.resize(kTotalSize, 0);
  WriteBmpHeader(latest_bmp_.data());
}

PreviewServer::~PreviewServer() {
  Stop();
}

bool PreviewServer::Start() {
  if (running_) return true;

  server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd_ < 0) return false;

  int opt = 1;
  setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  // Non-blocking để accept có thể ngắt gọn gàng
  int flags = fcntl(server_fd_, F_GETFL, 0);
  fcntl(server_fd_, F_SETFL, flags | O_NONBLOCK);

  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port_);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // camera stays on-device; debug via adb forward

  if (bind(server_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
    close(server_fd_);
    server_fd_ = -1;
    return false;
  }

  if (listen(server_fd_, 4) < 0) {
    close(server_fd_);
    server_fd_ = -1;
    return false;
  }

  socklen_t addr_len = sizeof(addr);
  if (getsockname(server_fd_, reinterpret_cast<sockaddr*>(&addr), &addr_len) == 0)
    port_ = ntohs(addr.sin_port);
  running_ = true;
  worker_ = std::thread(&PreviewServer::Run, this);
  return true;
}

void PreviewServer::Stop() {
  if (!running_) return;
  running_ = false;
  if (worker_.joinable()) worker_.join();
  if (server_fd_ >= 0) {
    close(server_fd_);
    server_fd_ = -1;
  }
}

void PreviewServer::EncodeBmp(const Frame& f, const Rect& face, bool has_face, DriverState state, const Signals& signals) {
  if (f.width <= 0 || f.height <= 0 || !f.y || !f.u || !f.v) return;

  std::vector<uint8_t> bmp(kTotalSize);
  WriteBmpHeader(bmp.data());
  uint8_t* pixels = bmp.data() + kHeaderSize;

  const float sx_step = static_cast<float>(f.width) / kDstW;
  const float sy_step = static_cast<float>(f.height) / kDstH;
  const int y_stride = f.y_stride > 0 ? f.y_stride : f.width;
  const int uv_stride = f.uv_stride > 0 ? f.uv_stride : f.width / 2;
  const int uv_pixel_stride = f.uv_pixel_stride > 0 ? f.uv_pixel_stride : 1;

  // Bottom-up: hàng dy = 0 trong ảnh đích nằm ở đáy dữ liệu BMP
  for (int dy = 0; dy < kDstH; ++dy) {
    const int sy = std::clamp(static_cast<int>(dy * sy_step), 0, f.height - 1);
    const int bmp_row = (kDstH - 1 - dy);
    uint8_t* row_ptr = pixels + bmp_row * (kDstW * 3);

    for (int dx = 0; dx < kDstW; ++dx) {
      const int sx = std::clamp(static_cast<int>(dx * sx_step), 0, f.width - 1);
      const float yy = 1.164f * (f.y[sy * y_stride + sx] - 16.0f);
      const size_t ci = static_cast<size_t>(sy / 2) * uv_stride +
                        static_cast<size_t>(sx / 2) * uv_pixel_stride;
      const float cu = f.u[ci] - 128.0f;
      const float cv = f.v[ci] - 128.0f;

      const uint8_t r = static_cast<uint8_t>(std::clamp(yy + 1.596f * cv, 0.0f, 255.0f));
      const uint8_t g = static_cast<uint8_t>(std::clamp(yy - 0.813f * cv - 0.391f * cu, 0.0f, 255.0f));
      const uint8_t b = static_cast<uint8_t>(std::clamp(yy + 2.018f * cu, 0.0f, 255.0f));

      // BGR byte order trong BMP
      row_ptr[dx * 3 + 0] = b;
      row_ptr[dx * 3 + 1] = g;
      row_ptr[dx * 3 + 2] = r;
    }
  }

  // Vẽ bounding box tracking nếu phát hiện thấy mặt
  if (has_face && face.w > 0.01f && face.h > 0.01f) {
    const int bx = std::clamp(static_cast<int>(face.x * kDstW), 0, kDstW - 1);
    const int by = std::clamp(static_cast<int>(face.y * kDstH), 0, kDstH - 1);
    const int bw = std::clamp(static_cast<int>(face.w * kDstW), 1, kDstW - bx);
    const int bh = std::clamp(static_cast<int>(face.h * kDstH), 1, kDstH - by);

    // Màu khung tuỳ theo trạng thái:
    // kAttention: Vàng (B=0, G=255, R=255)
    // kWarning / kCritical: Đỏ (B=0, G=0, R=255)
    // kFault: Xanh dương (B=255, G=0, R=0)
    // Mặc định (kOk, kCalibrating): Xanh lá sáng (B=0, G=255, R=0)
    uint8_t ob = 0, og = 255, or_ = 0;
    if (state == DriverState::kAttention) {
      ob = 0; og = 255; or_ = 255;
    } else if (state == DriverState::kWarning || state == DriverState::kCritical) {
      ob = 0; og = 0; or_ = 255;
    } else if (state == DriverState::kFault) {
      ob = 255; og = 0; or_ = 0;
    }

    auto draw_pt = [&](int px, int py) {
      if (px < 0 || px >= kDstW || py < 0 || py >= kDstH) return;
      const int r = (kDstH - 1 - py);
      uint8_t* p = pixels + (r * kDstW + px) * 3;
      p[0] = ob; p[1] = og; p[2] = or_;
    };

    // Vẽ viền dày 2 pixel
    for (int t = 0; t <= 1; ++t) {
      for (int x = bx; x < bx + bw; ++x) {
        draw_pt(x, by + t);
        draw_pt(x, by + bh - 1 - t);
      }
      for (int y = by; y < by + bh; ++y) {
        draw_pt(bx + t, y);
        draw_pt(bx + bw - 1 - t, y);
      }
    }
  }

  std::lock_guard<std::mutex> lock(mutex_);
  latest_bmp_ = std::move(bmp);
  updated_ = std::chrono::steady_clock::now();
  ++sequence_;
  char metadata[768];
  std::snprintf(metadata, sizeof(metadata),
      "{\"sequence\":%llu,\"timestamp_us\":%lld,\"state\":%u,"
      "\"face\":%s,\"valid\":%s,\"calibrated\":%s,\"ear\":%.4f,"
      "\"threshold\":%.4f,\"mar\":%.4f,\"perclos\":%.4f,"
      "\"closure_s\":%.3f,\"pitch\":%.2f,\"yaw\":%.2f}",
      static_cast<unsigned long long>(sequence_), static_cast<long long>(f.ts_us),
      static_cast<unsigned>(state), has_face ? "true" : "false",
      signals.measurement_valid ? "true" : "false", signals.calibrated ? "true" : "false",
      signals.ear, signals.eye_closed_threshold, signals.mar, signals.perclos,
      signals.longest_closure_s, signals.pitch_deg, signals.yaw_deg);
  metadata_ = metadata;
}

void PreviewServer::UpdateFrame(const Frame& f, const Rect& face, bool has_face, DriverState state, const Signals& signals) {
  EncodeBmp(f, face, has_face, state, signals);
}

void PreviewServer::Run() {
  while (running_) {
    pollfd pfd{};
    pfd.fd = server_fd_;
    pfd.events = POLLIN;

    int ret = poll(&pfd, 1, 200);  // 200ms timeout
    if (ret <= 0) continue;

    sockaddr_in client_addr{};
    socklen_t client_len = sizeof(client_addr);
    int client_fd = accept(server_fd_, reinterpret_cast<sockaddr*>(&client_addr), &client_len);
    if (client_fd < 0) continue;

    timeval timeout{0, 250000};
    setsockopt(client_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(client_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    Serve(client_fd);
    close(client_fd);
  }
}

namespace {
bool SendAll(int fd, const void* data, size_t size) {
  const char* p = static_cast<const char*>(data);
  while (size) {
    ssize_t n = send(fd, p, size, MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    p += n;
    size -= static_cast<size_t>(n);
  }
  return true;
}
}

void PreviewServer::Serve(int fd) {
  std::string request;
  char buf[512];
  while (request.find("\r\n") == std::string::npos && request.size() < 2048) {
    ssize_t n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0) return;
    request.append(buf, n);
  }
  const bool image = request.rfind("GET /preview.bmp HTTP/", 0) == 0;
  const bool json = request.rfind("GET /status.json HTTP/", 0) == 0;
  std::vector<uint8_t> payload;
  std::string metadata;
  uint64_t seq;
  bool fresh;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    seq = sequence_;
    fresh = seq && std::chrono::steady_clock::now() - updated_ < std::chrono::milliseconds(1500);
    metadata = metadata_;
    if (image && fresh) payload = latest_bmp_;
  }
  const std::string status = !image && !json ? "404 Not Found" : fresh ? "200 OK" : "503 Service Unavailable";
  if (!image || !fresh) {
    std::string body = fresh && json ? metadata : "{\"error\":\"no fresh frame or unknown path\"}";
    payload.assign(body.begin(), body.end());
  }
  const std::string header = "HTTP/1.1 " + status + "\r\nContent-Type: " +
      (image && fresh ? "image/bmp" : "application/json") +
      "\r\nCache-Control: no-store\r\nX-Dms-Sequence: " + std::to_string(seq) +
      "\r\nX-Dms-Metadata: " + metadata +
      "\r\nContent-Length: " + std::to_string(payload.size()) +
      "\r\nConnection: close\r\n\r\n";
  if (SendAll(fd, header.data(), header.size())) SendAll(fd, payload.data(), payload.size());
}

}  // namespace dms
