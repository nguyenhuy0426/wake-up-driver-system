// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/Prefs.java
package com.android.car.dmsmonitor;

import android.content.Context;
import android.content.SharedPreferences;

/**
 * Cấu hình do người dùng đặt, tách làm hai kho vì hai kho có ràng buộc khác
 * nhau:
 *
 * - Kho DE (device-protected) đọc được TRƯỚC khi người dùng mở khoá máy, nên
 *   cờ tự khởi động phải nằm ở đây; đặt nó vào kho thường thì BootReceiver
 *   chạy lúc LOCKED_BOOT_COMPLETED sẽ đọc ra giá trị mặc định và cư xử sai.
 * - Khoá API nằm ở kho THƯỜNG (credential-encrypted). Trên head unit không
 *   đặt mật khẩu thì hai kho mã hoá như nhau, nhưng nếu về sau xe có khoá
 *   màn hình thì khoá API tự động được bảo vệ mạnh hơn mà không phải sửa gì.
 *
 * Khoá API KHÔNG bao giờ nằm trong mã nguồn, trong tài nguyên, hay trong bất
 * kỳ tệp nào của cây build.
 */
final class Prefs {

    private static final String FILE_BOOT = "dms_boot";
    private static final String FILE_USER = "dms_user";

    private static final String KEY_AUTOSTART = "autostart";
    private static final String KEY_INTRO_DONE = "intro_done";
    private static final String KEY_API_KEY = "anthropic_api_key";

    private final Context mAppContext;
    private final SharedPreferences mBoot;

    /**
     * Kho CE mở LƯỜI, và đó là điều bắt buộc chứ không phải tối ưu hoá.
     * BootReceiver dựng Prefs khi nhận LOCKED_BOOT_COMPLETED — lúc đó máy
     * chưa mở khoá và getSharedPreferences trên ngữ cảnh thường ném
     * IllegalStateException ("not available until after user is unlocked").
     * Mở nó trong constructor thì receiver chết trước khi kịp đọc cờ tự khởi
     * động, và app sẽ không bao giờ tự mở khi bật nguồn xe.
     */
    private SharedPreferences mUser;

    Prefs(Context ctx) {
        mAppContext = ctx.getApplicationContext();
        final Context de = mAppContext.createDeviceProtectedStorageContext();
        mBoot = de.getSharedPreferences(FILE_BOOT, Context.MODE_PRIVATE);
    }

    /**
     * @return null khi máy chưa mở khoá. Người gọi phải chịu được điều đó —
     *     mọi thứ nằm trong kho này (khoá API, cờ đã xem giới thiệu) đều chỉ
     *     có nghĩa sau khi đã có giao diện, tức là sau khi đã mở khoá.
     */
    private SharedPreferences user() {
        if (mUser == null) {
            try {
                mUser = mAppContext.getSharedPreferences(FILE_USER, Context.MODE_PRIVATE);
            } catch (IllegalStateException e) {
                return null;
            }
        }
        return mUser;
    }

    /** Mặc định BẬT: người dùng mua xe chứ không mua một app phải tự mở. */
    boolean isAutostartEnabled() {
        return mBoot.getBoolean(KEY_AUTOSTART, true);
    }

    void setAutostartEnabled(boolean enabled) {
        mBoot.edit().putBoolean(KEY_AUTOSTART, enabled).apply();
    }

    boolean isIntroDone() {
        final SharedPreferences p = user();
        // Chưa mở khoá thì coi như ĐÃ xem: không ai muốn màn hình giới thiệu
        // bật lên trước màn khoá.
        return p == null || p.getBoolean(KEY_INTRO_DONE, false);
    }

    void setIntroDone(boolean done) {
        final SharedPreferences p = user();
        if (p != null) p.edit().putBoolean(KEY_INTRO_DONE, done).apply();
    }

    /** @return chuỗi rỗng khi chưa khai — người gọi không phải lo null. */
    String apiKey() {
        final SharedPreferences p = user();
        final String k = p == null ? "" : p.getString(KEY_API_KEY, "");
        return k == null ? "" : k.trim();
    }

    boolean hasApiKey() {
        return !apiKey().isEmpty();
    }

    /** Chuỗi rỗng nghĩa là gỡ khoá; không lưu chuỗi rỗng thành "khoá hợp lệ". */
    void setApiKey(String key) {
        final SharedPreferences p = user();
        if (p == null) return;
        final String trimmed = key == null ? "" : key.trim();
        if (trimmed.isEmpty()) {
            p.edit().remove(KEY_API_KEY).apply();
        } else {
            p.edit().putString(KEY_API_KEY, trimmed).apply();
        }
    }

    /**
     * Dạng che để hiện lên màn hình. Không bao giờ vẽ khoá đầy đủ: màn hình
     * head unit nằm giữa xe và ai ngồi cạnh cũng đọc được.
     */
    String maskedApiKey() {
        final String k = apiKey();
        if (k.length() <= 8) return "••••";
        return k.substring(0, 6) + "…" + k.substring(k.length() - 4);
    }
}
