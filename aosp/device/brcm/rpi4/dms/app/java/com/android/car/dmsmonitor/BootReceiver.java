// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/BootReceiver.java
package com.android.car.dmsmonitor;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

/**
 * Mở giao diện khi xe được cấp nguồn.
 *
 * Đây CHỈ là giao diện. Việc giám sát do dịch vụ init `dmsd` đảm nhiệm và đã
 * chạy trước cả broadcast này (dmsd start ở sys.boot_completed=1); tắt cờ tự
 * khởi động hay gỡ hẳn receiver này đều không làm camera ngừng chạy.
 *
 * Khởi chạy activity từ nền bị chặn từ Android 10 trở đi. App này qua được vì
 * nó ký bằng chứng chỉ platform và
 * android.permission.START_ACTIVITIES_FROM_BACKGROUND có protectionLevel
 * "signature|privileged|…" — nhánh signature khớp, nên không cần đưa app vào
 * danh sách privapp-permissions (thiếu danh sách đó thì máy không boot).
 */
public final class BootReceiver extends BroadcastReceiver {

    private static final String TAG = "DmsBoot";

    @Override
    public void onReceive(Context context, Intent intent) {
        final String action = intent == null ? null : intent.getAction();
        if (!Intent.ACTION_BOOT_COMPLETED.equals(action)
                && !Intent.ACTION_LOCKED_BOOT_COMPLETED.equals(action)) {
            return;
        }

        // Cả khối nằm trong try, không chỉ mỗi startActivity: LOCKED_BOOT_COMPLETED
        // đến khi máy còn khoá, và mọi thứ chạm vào kho credential-encrypted ở
        // giai đoạn đó đều có thể ném. Một exception thoát ra khỏi onReceive làm
        // ActivityManager giết tiến trình app, và trên vài cấu hình thành vòng
        // lặp khởi động — mất luôn cả giao diện lẫn niềm tin vào hệ thống.
        try {
            // Cờ tự khởi động nằm ở kho DE nên đọc được ở CẢ HAI lần broadcast.
            if (!new Prefs(context).isAutostartEnabled()) {
                Log.i(TAG, "autostart disabled by user; dmsd unaffected");
                return;
            }

            // Chỉ mở một lần. LOCKED_BOOT_COMPLETED rồi BOOT_COMPLETED sẽ gọi
            // hai lượt; FLAG_ACTIVITY_SINGLE_TOP + launchMode singleTask khiến
            // lượt thứ hai chỉ đưa activity đang có lên trước.
            context.startActivity(new Intent(context, DmsMonitorActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK
                            | Intent.FLAG_ACTIVITY_SINGLE_TOP));
            Log.i(TAG, "DMS Monitor launched on " + action);
        } catch (RuntimeException e) {
            Log.e(TAG, "cannot launch DMS Monitor", e);
        }
    }
}
