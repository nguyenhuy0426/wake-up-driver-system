// native/include/dms/socketcan_sink.h
#pragma once
#include <cstdint>
#include <string>
#include "dms/interfaces.h"

namespace dms {

// ICanSink trên SocketCAN thật. Cùng một lớp chạy được trên `vcan0` của host
// lẫn `can0` (MCP2515) của RPi4 — SocketCAN không phân biệt, nên toàn bộ
// đường đi từ payload tới bus test được trên host trước khi có phần cứng.
class SocketCanSink : public ICanSink {
 public:
  explicit SocketCanSink(std::string iface) : iface_(std::move(iface)) {}
  ~SocketCanSink() override;
  SocketCanSink(const SocketCanSink&) = delete;
  SocketCanSink& operator=(const SocketCanSink&) = delete;

  bool Open() override;
  bool Send(uint32_t id, const uint8_t payload[8]) override;
  void Close() override;

  bool is_open() const { return fd_ >= 0; }

 private:
  std::string iface_;
  int fd_ = -1;
};

// Đối xứng của sink, chỉ để KIỂM CHỨNG: test round-trip trên vcan0 và bước
// HIL Task 4.4 (đọc lại frame ở đầu RPi4). Không nằm trên đường chạy của
// daemon — dmsd chỉ phát, không nhận.
class SocketCanReader {
 public:
  explicit SocketCanReader(std::string iface) : iface_(std::move(iface)) {}
  ~SocketCanReader();
  SocketCanReader(const SocketCanReader&) = delete;
  SocketCanReader& operator=(const SocketCanReader&) = delete;

  bool Open();
  // Chờ tối đa timeout_ms. Trả false khi hết giờ hoặc lỗi — người gọi phân
  // biệt được bằng việc test đã tự biết mình mong đợi gì.
  bool Receive(uint32_t* id, uint8_t payload[8], int timeout_ms);
  void Close();

 private:
  std::string iface_;
  int fd_ = -1;
};

}  // namespace dms
