// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/WindowFit.java
package com.android.car.dmsmonitor;

import android.graphics.Insets;
import android.view.View;
import android.view.WindowInsets;
import java.util.function.BooleanSupplier;

/**
 * Trả lại cho nội dung phần màn hình mà thanh hệ thống đang phủ lên.
 *
 * Từ Android 15, app nhắm SDK 35 trở lên KHÔNG còn được hệ thống tự chừa chỗ:
 * cửa sổ trải kín màn hình, kể cả dải dưới thanh trạng thái của xe và dải trên
 * thanh điều hướng dưới đáy. Không xử lý thì mọi thứ đặt ở đáy — nút "Vị trí
 * của tôi", ô nhập câu hỏi, nút Lưu — đều bị cắt mất một phần.
 *
 * setDecorFitsSystemWindows(true) là con đường ngắn hơn nhưng đã thành no-op
 * đúng ở những bản mà ta cần nó, nên phải tự cộng padding.
 *
 * Bàn phím được gộp vào cùng một phép tính: cũng vì edge-to-edge mà
 * adjustResize không còn đẩy nội dung lên nữa, và ô nhập nằm dưới bàn phím thì
 * người dùng gõ mù. Nhưng CHỈ khi màn hình đang mở cần thế (ô nhập ở đáy:
 * trợ lý, cài đặt). Màn hình chính có ô tìm đường ở ĐỈNH bản đồ: co cả cửa sổ
 * lại thì thẻ tài xế bị bẹp còn một dải và vòng đo bị cắt — để bàn phím phủ
 * nửa dưới là đúng.
 */
final class WindowFit {

    private WindowFit() { }

    /**
     * @param root khung ngoài cùng của activity; padding cũ của nó bị ghi đè,
     *     nên đừng đặt padding tĩnh lên chính view này trong XML.
     * @param imeResize hỏi tại thời điểm bàn phím hiện: màn hình đang mở có
     *     cần chừa chỗ cho bàn phím không.
     */
    static void applySystemBars(View root, BooleanSupplier imeResize) {
        root.setOnApplyWindowInsetsListener((v, insets) -> {
            final Insets bars = insets.getInsets(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            final Insets ime = insets.getInsets(WindowInsets.Type.ime());
            v.setPadding(bars.left, bars.top, bars.right,
                    imeResize.getAsBoolean() ? Math.max(bars.bottom, ime.bottom) : bars.bottom);
            // CONSUMED chứ không phải insets: trả nguyên bản xuống thì view con
            // nào cũng có quyền cộng thêm lần nữa, và khoảng trống dưới đáy
            // thành gấp đôi.
            return WindowInsets.CONSUMED;
        });
        root.requestApplyInsets();
    }
}
