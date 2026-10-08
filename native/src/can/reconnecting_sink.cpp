// native/src/can/reconnecting_sink.cpp
#include "dms/reconnecting_sink.h"

#include <cerrno>
#include <cstdio>
#include <ctime>

namespace dms {
namespace {

// Dùng monotonic của hệ điều hành làm mặc định — cùng domain với ts_us của
// frame trong pipeline, và CLOCK_MONOTONIC không nhảy khi người dùng đổi giờ.
int64_t DefaultNow() {
  struct timespec ts {};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1'000'000 + ts.tv_nsec / 1000;
}

}  // namespace

ReconnectingCanSink::ReconnectingCanSink(std::unique_ptr<ICanSink> inner,
                                         int64_t retry_us, NowFn now)
    : inner_(std::move(inner)), retry_us_(retry_us), now_(now ? std::move(now) : DefaultNow) {}

ReconnectingCanSink::~ReconnectingCanSink() = default;

bool ReconnectingCanSink::TryConnect() {
  // SocketCanSink::Open() tự close fd cũ trước khi mở lại, nên gọi lặp lại
  // là an toàn. In ra MỘT dòng mỗi lần chuyển trạng thái: im lặng ở đây là
  // mất manh mối duy nhất giải thích vì sao ESP32 im mà không có gì lên bus.
  const bool was_open = inner_open_;
  inner_open_ = inner_->Open();
  if (inner_open_ && !was_open) {
    std::fprintf(stderr, "dmsd: CAN đã nối\n");
  }
  return inner_open_;
}

bool ReconnectingCanSink::Open() {
  next_retry_at_ = 0;  // Open() của daemon là lần khởi động: thử ngay.
  TryConnect();
  if (!inner_open_) {
    next_retry_at_ = now_() + retry_us_;
    // KHÔNG return false. Người gọi hiểu qua connected(): degraded là
    // trạng thái hợp lệ, không phải lỗi chết.
  }
  return true;
}

bool ReconnectingCanSink::Send(uint32_t id, const uint8_t payload[8]) {
  if (!inner_open_) {
    if (now_() < next_retry_at_) return false;  // chưa đến hạn, thành thật
    if (!TryConnect()) {
      next_retry_at_ = now_() + retry_us_;
      return false;
    }
  }
  // Đã nối: kết quả là kết quả của inner. Send hỏng không làm mất trạng
  // thái đã nối — xem hợp đồng trong header.
  return inner_->Send(id, payload);
}

void ReconnectingCanSink::Close() {
  if (inner_open_) inner_->Close();
  inner_open_ = false;
  next_retry_at_ = 0;  // kế lần Send kế tiếp sẽ thử lại ngay (đến hạn)
}

}  // namespace dms
