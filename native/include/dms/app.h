// native/include/dms/app.h
// Phần thuần logic của dmsd, tách khỏi main.cpp để kiểm thử được.
//
// main() không kiểm thử được: nó cắm tín hiệu, mở socket thật và ngủ. Mọi thứ
// KHÔNG cần hệ điều hành nằm ở đây, nên main.cpp chỉ còn phần nối dây.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "dms/interfaces.h"

namespace dms {

struct Options {
  std::string iface = "can0";      // "none" => không mở CAN, chỉ chạy khô
  std::string models = "/system/etc/dms/models";
  std::string engine = "tflite";   // hoặc "fake"
  int fps = 15;
  int frames = 0;                  // 0 = chạy đến khi bị dừng
  int detect_every = 5;
  int threads = 2;
};

// false = không chạy tiếp được (thiếu giá trị, tuỳ chọn lạ, số không dương,
// hoặc người dùng hỏi --help). Người gọi in UsageText rồi thoát.
bool ParseArgs(int argc, char** argv, Options* o);

std::string UsageText(const std::string& argv0);

// Mesh giả hợp lý: mắt mở, miệng khép, đầu chính diện. Mesh phẳng làm EAR suy
// biến và hiệu chuẩn không bao giờ xong, nên chạy khô sẽ không đi qua được
// đường thật.
std::vector<float> ScriptedMesh();

// H14: ESP32 báo "mất frame > 1 s" bằng 3 tiếng bíp. Mở camera mất vài giây,
// nên phát một heartbeat kCalibrating NGAY khi socket CAN lên, trước khi
// pipeline khởi động. Đây mới chỉ là một nửa; nửa còn lại là khoảng ân hạn
// sau khi ESP32 tự boot, thuộc firmware Phase 4.
bool SendBootHeartbeat(ICanSink* sink, uint32_t can_id);

}  // namespace dms
