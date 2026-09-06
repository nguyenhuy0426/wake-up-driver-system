// native/src/infer/model_thresholds.cpp
#include "dms/model_thresholds.h"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace dms {
namespace {

// Quét có mục tiêu, KHÔNG phải parser JSON tổng quát: daemon hệ thống chỉ
// cần đúng hai con số, và một parser đầy đủ ở đây là bề mặt lỗi thừa.
// Tìm từ vị trí của section head nên một khoá trùng tên ở `datasets` hay ở
// head kia không lấn sang được.
bool FindHeadThreshold(const std::string& j, const std::string& head, float* out) {
  const std::size_t sec = j.find('"' + head + '"');
  if (sec == std::string::npos) return false;
  const std::size_t key = j.find("\"int8_threshold_from_val\"", sec);
  if (key == std::string::npos) return false;
  const std::size_t colon = j.find(':', key);
  if (colon == std::string::npos) return false;

  const char* begin = j.c_str() + colon + 1;
  char* end = nullptr;
  const float v = std::strtof(begin, &end);
  // strtof trả 0.0 và không nhích con trỏ khi gặp `null` hay chuỗi rỗng.
  // Không kiểm tra end sẽ biến giá trị hỏng thành ngưỡng 0,0 — cho mọi thứ
  // qua cửa.
  if (end == begin || !std::isfinite(v)) return false;
  if (v <= 0.0f || v >= 1.0f) return false;   // ngưỡng là một xác suất
  *out = v;
  return true;
}

}  // namespace

ModelThresholds ParseModelThresholds(const std::string& json) {
  ModelThresholds t;
  float eye = 0.0f, yawn = 0.0f;
  if (!FindHeadThreshold(json, "eye_state", &eye)) return t;
  if (!FindHeadThreshold(json, "yawn", &yawn)) return t;
  t.eye_state = eye;
  t.yawn = yawn;
  t.valid = true;
  return t;
}

ModelThresholds LoadModelThresholds(const std::string& metrics_json_path) {
  std::ifstream f(metrics_json_path, std::ios::binary);
  if (!f) return {};
  std::ostringstream buf;
  buf << f.rdbuf();
  return ParseModelThresholds(buf.str());
}

}  // namespace dms
