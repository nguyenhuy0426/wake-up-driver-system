// native/src/can/socketcan_sink.cpp
#include "dms/socketcan_sink.h"

#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>

namespace dms {
namespace {

// Mở socket CAN raw đã bind vào `iface`. Trả -1 nếu bất kỳ syscall nào hỏng —
// KHÔNG bỏ qua giá trị trả về của cái nào (M8).
int OpenCanSocket(const std::string& iface) {
  // strncpy vào ifr_name sẽ CẮT CỤT tên dài. Tên cắt cụt có thể trùng một
  // interface khác đang tồn tại, và frame sẽ lặng lẽ đi sai bus.
  if (iface.empty() || iface.size() >= IFNAMSIZ) return -1;

  const int fd = ::socket(PF_CAN, SOCK_RAW, CAN_RAW);
  if (fd < 0) return -1;

  struct ifreq ifr {};
  std::memcpy(ifr.ifr_name, iface.c_str(), iface.size() + 1);
  if (::ioctl(fd, SIOCGIFINDEX, &ifr) < 0) {
    ::close(fd);
    return -1;
  }

  struct sockaddr_can addr {};
  addr.can_family = AF_CAN;
  addr.can_ifindex = ifr.ifr_ifindex;
  if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
    ::close(fd);
    return -1;
  }
  return fd;
}

}  // namespace

bool SocketCanSink::Open() {
  Close();
  fd_ = OpenCanSocket(iface_);
  if (fd_ < 0) return false;
  // Sink chỉ phát. Bộ lọc rỗng bỏ mọi frame đến, nếu không hàng đợi nhận sẽ
  // đầy dần bằng lưu lượng của cả bus mà không ai đọc.
  const int filter_off = ::setsockopt(fd_, SOL_CAN_RAW, CAN_RAW_FILTER, nullptr, 0);
  if (filter_off < 0) {
    Close();
    return false;
  }
  return true;
}

bool SocketCanSink::Send(uint32_t id, const uint8_t payload[8]) {
  if (fd_ < 0) return false;
  struct can_frame f {};
  f.can_id = (id & CAN_EFF_MASK) | CAN_EFF_FLAG;   // 29 bit extended
  f.can_dlc = 8;
  std::memcpy(f.data, payload, 8);                 // dst trước, src sau (M8)
  // MSG_DONTWAIT: khi bus-off hoặc hàng đợi TX đầy, một `write` chặn sẽ treo
  // luôn vòng lặp frame. Thà báo hỏng một frame 10 Hz còn hơn dừng phát hiện.
  const ssize_t n = ::send(fd_, &f, sizeof(f), MSG_DONTWAIT);
  return n == static_cast<ssize_t>(sizeof(f));
}

void SocketCanSink::Close() {
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
}

SocketCanSink::~SocketCanSink() { Close(); }

bool SocketCanReader::Open() {
  Close();
  fd_ = OpenCanSocket(iface_);
  return fd_ >= 0;
}

bool SocketCanReader::Receive(uint32_t* id, uint8_t payload[8], int timeout_ms) {
  if (fd_ < 0) return false;
  struct pollfd pfd {};
  pfd.fd = fd_;
  pfd.events = POLLIN;
  if (::poll(&pfd, 1, timeout_ms) <= 0) return false;

  struct can_frame f {};
  const ssize_t n = ::recv(fd_, &f, sizeof(f), 0);
  if (n != static_cast<ssize_t>(sizeof(f)) || f.can_dlc != 8) return false;
  *id = f.can_id & CAN_EFF_MASK;
  std::memcpy(payload, f.data, 8);
  return true;
}

void SocketCanReader::Close() {
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
}

SocketCanReader::~SocketCanReader() { Close(); }

}  // namespace dms
