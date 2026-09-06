// native/include/dms/head_pose.h
#pragma once

namespace dms {

struct HeadPose {
  float pitch_deg = 0.0f;   // dương = cúi xuống
  float yaw_deg = 0.0f;     // dương = mũi lệch về phía mắt phải (index 263)
  bool valid = false;
};

// Ước lượng hướng đầu từ 468 landmark Face Mesh (mảng phẳng x,y,z).
//
// Đây là phép xấp xỉ HÌNH HỌC, không phải solvePnP: dự án không có OpenCV
// trên thiết bị và một bộ giải PnP đầy đủ là việc riêng. Yaw suy từ độ lệch
// của chóp mũi so với trung điểm hai đuôi mắt — đối xứng nên không phụ thuộc
// người. Pitch suy từ tỉ lệ đoạn trán–mắt trên đoạn mắt–cằm, so với một
// TỈ LỆ TRUNG BÌNH DÂN SỐ; giá trị độ vì thế chỉ đúng tương đối và cần hiệu
// chuẩn theo tài xế trên xe thật (Task 4.4) trước khi tin vào con số tuyệt đối.
//
// Landmark suy biến trả valid=false. Trả 0° cho mesh hỏng sẽ nói dối FSM
// rằng đầu đang thẳng, che mất đúng trạng thái head_down cần báo.
HeadPose EstimateHeadPose(const float* pts);

}  // namespace dms
