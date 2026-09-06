// native/include/dms/model_thresholds.h
#pragma once
#include <string>

namespace dms {

// Ngưỡng quyết định của hai head phân loại, đọc từ `metrics.json` ship kèm
// model. Đây là `int8_threshold_from_val` — ngưỡng chọn trên tập val của
// chính bản INT8 — CHỨ KHÔNG PHẢI 0,5. Hai giá trị thực tế là 0,2527 và
// 0,1360; hard-code 0,5 trong C++ sẽ lệch âm thầm và không hề báo lỗi.
struct ModelThresholds {
  float eye_state = -1.0f;
  float yawn = -1.0f;
  bool valid = false;      // false => KHÔNG được chạy suy luận với giá trị này
};

ModelThresholds ParseModelThresholds(const std::string& json);
ModelThresholds LoadModelThresholds(const std::string& metrics_json_path);

}  // namespace dms
