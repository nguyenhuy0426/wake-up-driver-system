// native/include/dms/reconnecting_sink.h
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "dms/interfaces.h"

namespace dms {

// Sink bọc một ICanSink thật và TỰ NỐI LẠI sau `retry_us` khi bus chưa mở
// được (module MCP2515 chưa cắm → spi0.0 không bind → không có can0; hoặc
// bring-up của init chậm hơn dmsd). Hợp đồng thiết kế: THIẾU CAN KHÔNG
// ĐƯỢC CHẾT DAEMON — phát hiện buồn ngủ là chức năng an toàn, CAN chỉ là
// kênh cảnh báo; thiếu kênh thì cảnh báo hỏng, KHÔNG phải dừng giám sát.
//
// Reconnect LƯỜI (lazy): thử mở lại trong Send() khi đến hạn, KHÔNG có
// thread nền. Send() của Pipeline chạy đều ở tốc độ frame, nên tới hạn là
// thử được ngay — and one thread less means zero race, zero leak.
//
// Ý nghĩa kết quả Send:
//   * chưa nối và chưa đến hạn → false (PipelineStats đếm là frame chưa
//     lên bus — đúng sự thật, không nói dối);
//   * chưa nối và đến hạn → thử Open; nối được thì gửi luôn frame đó;
//   * đã nối → forward kết quả của inner. Send hỏng (ENOBUFS/bus-off)
//     KHÔNG đánh mất trạng thái đã nối: bus-off phục hồi ở tầng link
//     (restart-ms), còn socket thì còn dùng được.
class ReconnectingCanSink : public ICanSink {
 public:
  // Microsecond monotonic; tiêm vào cho test (không sleep trong test).
  using NowFn = std::function<int64_t()>;

  ReconnectingCanSink(std::unique_ptr<ICanSink> inner, int64_t retry_us,
                      NowFn now = nullptr);
  ~ReconnectingCanSink() override;
  ReconnectingCanSink(const ReconnectingCanSink&) = delete;
  ReconnectingCanSink& operator=(const ReconnectingCanSink&) = delete;

  // Trả true LUÔN — kể cả khi inner mở thất bại (chế độ degraded). Lỗi thật
  // của lần thử đầu được báo qua connected(); caller phải log khi false.
  bool Open() override;
  bool Send(uint32_t id, const uint8_t payload[8]) override;
  void Close() override;

  bool connected() const { return inner_open_; }

 private:
  bool TryConnect();

  std::unique_ptr<ICanSink> inner_;
  int64_t retry_us_;
  NowFn now_;
  bool inner_open_ = false;
  // Mốc thời gian (us, cùng domain với now_) từ đó việc retry được phép;
  // 0 = đến hạn ngay. Sau Close() phải trở về 0 — Close là "chưa có bus".
  int64_t next_retry_at_ = 0;
};

}  // namespace dms
