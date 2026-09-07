// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/DmsProps.java
package com.android.car.dmsmonitor;

/**
 * Định danh property và cách đọc chúng — bản sao phía Java của
 * native/include/dms/{vhal_publisher,dms_status}.h.
 *
 * Số được viết thẳng chứ không lấy từ VehiclePropertyIds: hằng của
 * android.car chỉ có cho property CHUẨN, còn DMS_STATUS là vendor nên
 * không có tên nào để mượn. Viết cả ba cùng một kiểu thì lệch một chỗ là
 * thấy ngay.
 */
final class DmsProps {

    /** DRIVER_DROWSINESS_ATTENTION_STATE = 0x1140101A. */
    static final int DROWSINESS_STATE = 289411098;
    /** DRIVER_DROWSINESS_ATTENTION_WARNING = 0x1140101C. */
    static final int DROWSINESS_WARNING = 289411100;
    /** VENDOR|GLOBAL|INT32_VEC|0x0F00 = 0x21410F00. */
    static final int DMS_STATUS = 557911808;

    static final int AREA_GLOBAL = 0;

    /**
     * dmsd đập lại giá trị không đổi mỗi 3 s (nhịp tim DDAW) và đẩy
     * DMS_STATUS 1 Hz. 6 s là hai nhịp tim lỡ — đủ để một lần trễ lịch không
     * bị gọi là chết, nhưng vẫn phát hiện dmsd tắt trong vòng một hơi thở.
     */
    static final long STALE_AFTER_MS = 6_000L;

    // ErrorState.aidl — giá trị ÂM nghĩa là "không kết luận được".
    static final int ERR_OTHER = -1;
    static final int ERR_DISABLED = -2;
    static final int ERR_POOR_VISIBILITY = -5;

    // DriverDrowsinessAttentionWarning.aidl
    static final int WARNING_OTHER = 0;
    static final int WARNING_NO = 1;
    static final int WARNING_YES = 2;

    private DmsProps() {}

    /** Nhãn cho DRIVER_DROWSINESS_ATTENTION_STATE. */
    static String stateLabel(int v) {
        switch (v) {
            case ERR_OTHER: return "KHÔNG XÁC ĐỊNH";
            case ERR_DISABLED: return "ĐÃ TẮT";
            case ERR_POOR_VISIBILITY: return "MẤT QUAN SÁT";
            case 1: return "KSS 1 — cực kỳ tỉnh táo";
            case 2: return "KSS 2 — rất tỉnh táo";
            case 3: return "KSS 3 — tỉnh táo";
            case 4: return "KSS 4 — khá tỉnh táo";
            case 5: return "KSS 5 — không tỉnh cũng không buồn ngủ";
            case 6: return "KSS 6 — có dấu hiệu buồn ngủ";
            case 7: return "KSS 7 — buồn ngủ, không gắng thức";
            case 8: return "KSS 8 — buồn ngủ, phải gắng thức";
            case 9: return "KSS 9 — rất buồn ngủ, đang chống lại cơn ngủ";
            default: return "GIÁ TRỊ LẠ (" + v + ")";
        }
    }

    /** Nhãn cho DRIVER_DROWSINESS_ATTENTION_WARNING. */
    static String warningLabel(int v) {
        switch (v) {
            case ERR_OTHER: return "KHÔNG XÁC ĐỊNH";
            case ERR_DISABLED: return "ĐÃ TẮT";
            case ERR_POOR_VISIBILITY: return "MẤT QUAN SÁT";
            case WARNING_OTHER: return "KHÁC";
            case WARNING_NO: return "không cảnh báo";
            case WARNING_YES: return "ĐANG CẢNH BÁO";
            default: return "GIÁ TRỊ LẠ (" + v + ")";
        }
    }

    /**
     * Giá trị âm là ErrorState, tức hệ thống tự khai không kết luận được.
     * Đây là điều kiện HỎNG, không phải "tài xế tỉnh táo".
     */
    static boolean isError(int v) {
        return v < 0;
    }

    /** KSS 7 trở lên là ngưỡng buồn ngủ đáng báo động. */
    static boolean isAlarming(int v) {
        return v >= 7;
    }
}
