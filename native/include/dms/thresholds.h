#pragma once
namespace dms {
// BẢNG NGƯỠNG DUY NHẤT. Bản kế hoạch gốc có hai bảng mâu thuẫn (§5.1 vs §8.2).
// Mọi thứ khác trong code phải tham chiếu về đây (H8).
struct Thresholds {
  // Leo thang PERCLOS (tỉ lệ thời gian nhắm trong cửa sổ 30 s)
  float perclos_attention = 0.10f;
  float perclos_warning   = 0.15f;
  float perclos_critical  = 0.30f;
  // SLA nhắm mắt tức thời, TÁCH khỏi PERCLOS (H7).
  // PERCLOS 30s cần >=4.5s nhắm mới đạt 15% nên không thể phản hồi trong 5s.
  float closure_warning_s  = 1.5f;
  float closure_critical_s = 2.5f;
  // Ngáp: MAR cao phải kéo dài >=1.2s. Bản gốc dùng 6 frame (~0.4s) nên
  // bắt nhầm cả nói chuyện và cười.
  float mar_yawn = 0.60f;
  float mar_min_duration_s = 1.2f;
  // Tư thế đầu
  float pitch_down_deg = 20.0f;
  float yaw_off_deg    = 30.0f;
  // Debounce leo thang: giữ liên tục ít nhất 0.5s trước khi kích hoạt Attention/Warning
  float escalate_debounce_s = 0.5f;
  // Hysteresis: hạ cấp cần tín hiệu phải nguội TỚI 70% ngưỡng và giữ trong 3s.
  float deescalate_ratio = 0.70f;
  float deescalate_hold_s = 3.0f;
  // Mất mặt lâu hơn mức này thì vào FAULT.
  float face_lost_fault_s = 2.0f;
  // Warm-up KHÔNG vô hạn. Thấy mặt, đo được, mà vẫn không hiệu chuẩn xong
  // trong ngần này giây thì bằng chứng mắt mở là không đáng tin (mắt nhắm
  // ngay từ đầu, EAR luôn dưới mức hợp lý) — phải báo FAULT chứ không được
  // phát kCalibrating vĩnh viễn.
  float warmup_fault_s = 30.0f;
};
}  // namespace dms
