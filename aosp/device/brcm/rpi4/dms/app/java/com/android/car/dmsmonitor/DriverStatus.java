// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/DriverStatus.java
package com.android.car.dmsmonitor;

/**
 * Trạng thái tài xế nói bằng lời của người lái, không phải của kỹ sư.
 *
 * DmsProps giữ nhãn kỹ thuật ("KSS 5 — …", "MẤT QUAN SÁT") cho màn hình chẩn
 * đoán. Lớp này là bản dịch cho màn hình chính: một câu tiêu đề, một câu
 * hướng dẫn việc cần làm, và một mức để tô màu. Không có android.* ở đây để
 * test chạy bằng JVM thường (tests/DriverStatusTest.java).
 *
 * Luật cũ vẫn giữ: không biết thì nói là không biết. Mọi giá trị ngoài dải
 * KSS 1–9 đều ra UNKNOWN và không có điểm, không bao giờ ra "tỉnh táo".
 */
final class DriverStatus {

    enum Level { GOOD, LEARNING, CAUTION, ALERT, UNKNOWN }

    final Level level;
    final String title;
    final String detail;
    /** Độ tỉnh táo 0..100 suy từ thang KSS 1..9; -1 khi không có số để vẽ. */
    final int alertness;

    private DriverStatus(Level level, String title, String detail, int alertness) {
        this.level = level;
        this.title = title;
        this.detail = detail;
        this.alertness = alertness;
    }

    private static DriverStatus unknown(String title, String detail) {
        return new DriverStatus(Level.UNKNOWN, title, detail, -1);
    }

    /**
     * @param daemonAlive có mẫu sức khoẻ còn tươi (VhalClient.isDaemonAlive)
     * @param kss DRIVER_DROWSINESS_ATTENTION_STATE còn hạn, hoặc null
     * @param health DMS_STATUS đã giải mã, hoặc null khi không đọc được
     */
    static DriverStatus of(boolean daemonAlive, Integer kss, HealthVector health) {
        if (!daemonAlive) {
            return unknown("Hệ thống giám sát chưa chạy",
                    "Camera giám sát sẽ tự bật lại trong giây lát.");
        }
        if (kss == null) {
            return unknown("Đang khởi động",
                    "Đang chờ những hình ảnh đầu tiên từ camera.");
        }
        final int v = kss;
        if (v == DmsProps.ERR_POOR_VISIBILITY) {
            return unknown("Không nhìn thấy khuôn mặt",
                    "Hãy ngồi ngay ngắn và nhìn về phía trước để camera thấy rõ bạn.");
        }
        if (v == DmsProps.ERR_DISABLED) {
            return unknown("Giám sát đang tắt",
                    "Hệ thống tạm ngừng theo dõi tài xế.");
        }
        if (v == DmsProps.ERR_OTHER && health != null && !health.calibrated) {
            // dmsd công bố ERR_OTHER trong suốt pha hiệu chuẩn (native/src/vhal/
            // kss.cpp). Đó là một pha bình thường lúc khởi động, không phải lỗi.
            return new DriverStatus(Level.LEARNING, "Đang làm quen với bạn",
                    "Nhìn thẳng về phía trước vài giây để hệ thống học dáng mắt của bạn.",
                    -1);
        }
        if (v < 1 || v > 9) {
            return unknown("Chưa đánh giá được",
                    "Hệ thống đang thu thập thêm dữ liệu.");
        }
        final int score = Math.round((9 - v) * 100f / 8f);
        if (v <= 4) {
            return new DriverStatus(Level.GOOD, "Bạn đang tỉnh táo",
                    "Mọi thứ ổn. Chúc bạn thượng lộ bình an.", score);
        }
        if (v == 5) {
            return new DriverStatus(Level.CAUTION, "Hãy chú ý quan sát",
                    "Mắt bạn đang rời khỏi đường hoặc hơi lim dim.", score);
        }
        if (v == 6) {
            return new DriverStatus(Level.CAUTION, "Có dấu hiệu mệt mỏi",
                    "Hãy nghỉ ngơi ở trạm dừng gần nhất.", score);
        }
        if (v == 7) {
            return new DriverStatus(Level.ALERT, "Bạn đang buồn ngủ",
                    "Hãy tìm chỗ an toàn để dừng xe và nghỉ ngơi.", score);
        }
        return new DriverStatus(Level.ALERT, "Nguy hiểm: bạn đang ngủ gật",
                "Dừng xe ngay khi an toàn và nghỉ ngơi.", score);
    }

    static String cameraLabel(HealthVector h) {
        if (h == null) return "Camera chưa rõ";
        return h.cameraOk ? "Camera hoạt động" : "Camera mất hình";
    }

    /**
     * Bit CAN là đường xuống ESP32-C3 — với người lái, đó là cái còi. Nhãn
     * ngắn có chủ đích: chip trên thẻ tài xế chỉ rộng khoảng 190dp.
     */
    static String alarmLabel(HealthVector h) {
        if (h == null) return "Còi chưa rõ";
        return h.canOk ? "Còi sẵn sàng" : "Còi chưa kết nối";
    }
}
