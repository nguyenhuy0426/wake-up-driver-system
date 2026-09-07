// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/HealthVector.java
package com.android.car.dmsmonitor;

/**
 * Giải mã property vendor DMS_STATUS.
 *
 * Bố cục do native/include/dms/dms_status.h quy định:
 *   [0] flags       — bit camera/inference/can/calibrated
 *   [1] perclos_pct — 0..100, hoặc -1 nghĩa là CHƯA ĐO ĐƯỢC
 *   [2] fps_x10     — fps nhân 10 để khỏi cần float trong INT32_VEC
 *   [3] frames      — bộ đếm, đã bão hoà ở INT32_MAX bên native
 *   [4] send_failures
 *   [5] vhal_failures
 *
 * Vector sai độ dài KHÔNG được vá tạm bằng 0: một VHAL trả về nửa vector là
 * thứ ta không hiểu, và "không hiểu" phải hiện ra là KHÔNG BIẾT chứ không
 * phải "mọi thứ đều 0 và mọi thứ đều hỏng".
 */
final class HealthVector {

    static final int FIELD_COUNT = 6;

    private static final int IDX_FLAGS = 0;
    private static final int IDX_PERCLOS_PCT = 1;
    private static final int IDX_FPS_X10 = 2;
    private static final int IDX_FRAMES = 3;
    private static final int IDX_SEND_FAILURES = 4;
    private static final int IDX_VHAL_FAILURES = 5;

    private static final int FLAG_CAMERA_OK = 1 << 0;
    private static final int FLAG_INFERENCE_OK = 1 << 1;
    private static final int FLAG_CAN_OK = 1 << 2;
    private static final int FLAG_CALIBRATED = 1 << 3;

    private static final int PERCLOS_UNKNOWN = -1;

    final boolean cameraOk;
    final boolean inferenceOk;
    final boolean canOk;
    final boolean calibrated;
    /** -1 khi dmsd chưa hiệu chuẩn xong; đừng vẽ nó thành 0%. */
    final int perclosPct;
    final int fpsX10;
    final int frames;
    final int sendFailures;
    final int vhalFailures;

    private HealthVector(int[] v) {
        final int flags = v[IDX_FLAGS];
        cameraOk = (flags & FLAG_CAMERA_OK) != 0;
        inferenceOk = (flags & FLAG_INFERENCE_OK) != 0;
        canOk = (flags & FLAG_CAN_OK) != 0;
        calibrated = (flags & FLAG_CALIBRATED) != 0;
        perclosPct = v[IDX_PERCLOS_PCT];
        fpsX10 = v[IDX_FPS_X10];
        frames = v[IDX_FRAMES];
        sendFailures = v[IDX_SEND_FAILURES];
        vhalFailures = v[IDX_VHAL_FAILURES];
    }

    /**
     * @return null khi giá trị không phải một vector 6 số nguyên đọc được.
     *         Người gọi phải hiển thị UNKNOWN, không được coi null là "ổn".
     */
    static HealthVector decode(Object raw) {
        if (raw instanceof Integer[]) {
            final Integer[] boxed = (Integer[]) raw;
            if (boxed.length != FIELD_COUNT) return null;
            final int[] v = new int[FIELD_COUNT];
            for (int i = 0; i < FIELD_COUNT; i++) {
                if (boxed[i] == null) return null;
                v[i] = boxed[i];
            }
            return new HealthVector(v);
        }
        if (raw instanceof int[]) {
            final int[] v = (int[]) raw;
            if (v.length != FIELD_COUNT) return null;
            return new HealthVector(v.clone());
        }
        return null;
    }

    boolean hasPerclos() {
        return perclosPct != PERCLOS_UNKNOWN && perclosPct >= 0;
    }

    String fpsText() {
        return (fpsX10 / 10) + "." + (fpsX10 % 10);
    }
}
