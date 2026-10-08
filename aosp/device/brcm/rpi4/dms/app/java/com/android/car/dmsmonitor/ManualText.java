// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/ManualText.java
package com.android.car.dmsmonitor;

/**
 * Bản sổ tay rút gọn ở dạng thuần văn bản.
 *
 * Tồn tại vì ManualScreen phải đọc được cả khi image không có provider
 * WebView. Giữ ngắn có chủ ý: đây là bản cứu hộ, không phải bản đầy đủ —
 * bản đầy đủ nằm ở assets/manual.html.
 */
final class ManualText {

    private ManualText() { }

    static final String PLAIN =
            "HƯỚNG DẪN SỬ DỤNG — VIGIL DMS\n"
            + "\n"
            + "1. HỆ THỐNG LÀM GÌ\n"
            + "Camera trong cabin quan sát mắt và đầu của tài xế. Phần mềm tính "
            + "PERCLOS (tỉ lệ thời gian mắt nhắm) và mức tỉnh táo theo thang KSS "
            + "1–9. Khi mức chạm ngưỡng nguy hiểm, hệ thống gửi khung CAN sang bo "
            + "ESP32-C3 để kêu còi và bật đèn cảnh báo.\n"
            + "\n"
            + "2. AI CHẠY CÁI GÌ\n"
            + "Việc phát hiện do tiến trình nền dmsd làm, KHÔNG phải app này. App "
            + "chỉ hiển thị những gì dmsd công bố qua VHAL.\n"
            + "\n"
            + "3. TẮT APP CÓ TẮT CAMERA KHÔNG — KHÔNG\n"
            + "  • Chuyển sang app khác: camera VẪN chạy.\n"
            + "  • Đóng hẳn app khỏi danh sách gần đây: camera VẪN chạy.\n"
            + "  • Tắt nguồn xe (ngắt điện Raspberry Pi 4): toàn bộ mới dừng.\n"
            + "Bật lại nguồn xe thì dmsd tự chạy lại và app tự mở (có thể tắt ở "
            + "Cài đặt → Khởi động).\n"
            + "\n"
            + "4. ĐỌC BẢNG ĐIỀU KHIỂN\n"
            + "  • Trạng thái: mức KSS hiện tại. Đỏ = nguy hiểm.\n"
            + "  • Cảnh báo: dmsd có đang phát cảnh báo hay không.\n"
            + "  • Camera / Suy luận / CAN / Hiệu chuẩn: sức khoẻ từng khối.\n"
            + "  • PERCLOS: % thời gian mắt nhắm trong cửa sổ đo.\n"
            + "  • KHÔNG BIẾT không phải là 0. Nó nghĩa là số liệu đã quá hạn "
            + "hoặc chưa từng tới — đừng đọc nó thành 'bình thường'.\n"
            + "\n"
            + "5. HIỆU CHUẨN\n"
            + "Sau khi nổ máy, hệ thống cần khoảng vài chục giây nhìn tài xế ở "
            + "trạng thái tỉnh táo bình thường để lấy đường nền. Trong lúc đó ô "
            + "Hiệu chuẩn hiện màu vàng. Đó là bình thường, không phải lỗi.\n"
            + "\n"
            + "6. BẢN ĐỒ\n"
            + "Bản đồ dùng OpenStreetMap và cần mạng để tải ô bản đồ. Không có "
            + "mạng thì bản đồ trống — việc phát hiện buồn ngủ KHÔNG bị ảnh hưởng.\n"
            + "\n"
            + "7. TRỢ LÝ\n"
            + "Trợ lý cần mạng và cần khoá API nhập ở Cài đặt. Không có mạng thì "
            + "không trả lời được; mọi thứ khác vẫn chạy.\n"
            + "\n"
            + "8. XỬ LÝ SỰ CỐ\n"
            + "  • Camera HỎNG: kiểm tra cáp CSI và nguồn.\n"
            + "  • CAN MẤT KẾT NỐI: kiểm tra bo MCP2515, dây CAN-H/CAN-L, điện "
            + "trở đầu cuối 120 ohm.\n"
            + "  • Tất cả ô đều KHÔNG BIẾT: dmsd không chạy hoặc CarService chưa "
            + "sẵn sàng. Tắt/bật nguồn xe.\n"
            + "\n"
            + "9. GIỚI HẠN AN TOÀN\n"
            + "Đây là hệ thống HỖ TRỢ. Nó không lái thay và không thay thế việc "
            + "nghỉ ngơi. Buồn ngủ thì dừng xe.\n";
}
