// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/Screen.java
package com.android.car.dmsmonitor;

import android.view.View;

/**
 * Một tab trong vỏ ứng dụng.
 *
 * Không dùng Fragment: android.app.Fragment đã bị khai tử và androidx.fragment
 * kéo theo cả một cây thư viện tĩnh vào một app platform vốn chỉ cần đổi qua
 * lại năm khung nhìn. View thuần đủ dùng và không thêm thứ gì có thể hỏng
 * khi build cây AOSP.
 */
interface Screen {

    /** Khung nhìn gốc, tạo một lần rồi giữ lại. */
    View view();

    /** Tab được đưa lên trước. */
    default void onShow() {}

    /** Tab bị che bởi tab khác. */
    default void onHide() {}

    /** Activity dừng — thả tài nguyên nặng (WebView, kết nối mạng). */
    default void onDestroy() {}

    /** Có mẫu VHAL mới. Gọi trên luồng chính. */
    default void onDmsUpdate(VhalClient client) {}
}
