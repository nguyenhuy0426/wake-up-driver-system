// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/SettingsScreen.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.content.Intent;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

/**
 * Cài đặt: khoá API cho trợ lý, công tắc tự khởi động, và lối vào phần giới thiệu.
 *
 * Khoá API chỉ hiện dạng che. Không có nút "xem khoá": một head unit là màn
 * hình công cộng trong khoang xe, và không ai cần đọc lại khoá của chính mình
 * trên đó.
 */
final class SettingsScreen implements Screen {

    private final Activity mActivity;
    private final Prefs mPrefs;
    private final View mRoot;

    private final TextView mKeyState;
    private final EditText mKeyInput;
    private final Switch mAutostart;
    private final Button mDiagRun;
    private final LinearLayout mDiagOut;

    private final Diagnostics mDiag = new Diagnostics();

    SettingsScreen(Activity activity, ViewGroup parent, Prefs prefs) {
        mActivity = activity;
        mPrefs = prefs;
        mRoot = LayoutInflater.from(activity)
                .inflate(R.layout.screen_settings, parent, false);

        mKeyState = mRoot.findViewById(R.id.key_state);
        mKeyInput = mRoot.findViewById(R.id.key_input);
        mAutostart = mRoot.findViewById(R.id.autostart_switch);
        mDiagRun = mRoot.findViewById(R.id.diag_run);
        mDiagOut = mRoot.findViewById(R.id.diag_out);

        mDiagRun.setOnClickListener(v -> runDiagnostics());
        mRoot.findViewById(R.id.key_save).setOnClickListener(v -> saveKey());
        mRoot.findViewById(R.id.replay_intro).setOnClickListener(v -> replayIntro());
        mRoot.findViewById(R.id.bluetooth_settings).setOnClickListener(
                v -> openSystemSettings(android.provider.Settings.ACTION_BLUETOOTH_SETTINGS));
        mRoot.findViewById(R.id.network_settings).setOnClickListener(
                v -> openSystemSettings(android.provider.Settings.ACTION_WIFI_SETTINGS));

        mAutostart.setChecked(mPrefs.isAutostartEnabled());
        mAutostart.setOnCheckedChangeListener(
                (button, checked) -> mPrefs.setAutostartEnabled(checked));

        ((TextView) mRoot.findViewById(R.id.about_body))
                .setText(activity.getString(R.string.set_about_body));

        renderKeyState();
        ((TextView) mRoot.findViewById(R.id.hardware_status))
                .setText(HardwareStatus.describe(mActivity));
    }

    private void openSystemSettings(String action) {
        try {
            mActivity.startActivity(new Intent(action));
        } catch (android.content.ActivityNotFoundException | SecurityException e) {
            Toast.makeText(mActivity, "Bản dựng xe không cho mở trang cài đặt này.",
                    Toast.LENGTH_LONG).show();
        }
    }

    @Override
    public View view() {
        return mRoot;
    }

    @Override
    public void onShow() {
        // Công tắc nằm trong bộ nhớ device-protected và BootReceiver cũng đọc
        // nó; đọc lại mỗi lần hiện màn để không vẽ giá trị cũ.
        mAutostart.setChecked(mPrefs.isAutostartEnabled());
        renderKeyState();
        ((TextView) mRoot.findViewById(R.id.hardware_status))
                .setText(HardwareStatus.describe(mActivity));
    }

    private void saveKey() {
        final String entered = mKeyInput.getText().toString().trim();
        if (!entered.isEmpty() && !isPlausibleKey(entered)) {
            Toast.makeText(mActivity, R.string.set_key_invalid, Toast.LENGTH_LONG).show();
            return;
        }
        mPrefs.setApiKey(entered);
        mKeyInput.setText("");
        renderKeyState();
        Toast.makeText(mActivity,
                entered.isEmpty() ? R.string.set_cleared : R.string.set_saved,
                Toast.LENGTH_SHORT).show();
    }

    /**
     * Khoá đi thẳng vào header `x-api-key`. Một ký tự CR/LF dán nhầm vào ô này
     * là header injection, và HttpURLConnection sẽ ném IllegalArgumentException
     * ở tận trong luồng nền — chỗ người dùng không thấy gì ngoài "lỗi mạng".
     * Chặn ngay tại ô nhập, nơi nói được lý do.
     */
    private static boolean isPlausibleKey(String key) {
        for (int i = 0; i < key.length(); i++) {
            final char c = key.charAt(i);
            if (c < 0x21 || c > 0x7E) return false;
        }
        return true;
    }

    private void renderKeyState() {
        if (mPrefs.hasApiKey()) {
            mKeyState.setText(mActivity.getString(
                    R.string.set_key_present, mPrefs.maskedApiKey()));
            mKeyState.setTextColor(mActivity.getColor(R.color.good));
        } else {
            mKeyState.setText(R.string.set_key_absent);
            mKeyState.setTextColor(mActivity.getColor(R.color.text_dim));
        }
    }

    // ------------------------------------------------------- Chẩn đoán

    /**
     * Chạy bộ kiểm tra kết nối và đổ kết quả xuống ngay dưới nút.
     *
     * Đây là câu trả lời cho "API không dùng được": thay vì một dòng "lỗi
     * mạng" chung chung ở màn hình trợ lý, người dùng thấy chính xác bước nào
     * hỏng — không có sóng, không phân giải được tên miền, hay khoá bị từ chối.
     */
    private void runDiagnostics() {
        if (mDiag.isRunning()) return;
        mDiagOut.removeAllViews();
        mDiagRun.setEnabled(false);
        mDiagRun.setText(R.string.set_diag_running);
        mDiag.run(mActivity, mPrefs.apiKey(), new Diagnostics.Listener() {
            @Override
            public void onStep(boolean ok, String text) {
                addDiagLine(ok, text);
            }

            @Override
            public void onDone() {
                mDiagRun.setEnabled(true);
                mDiagRun.setText(R.string.set_diag_run);
            }
        });
    }

    private void addDiagLine(boolean ok, String text) {
        final TextView line = new TextView(mActivity);
        line.setText((ok ? "\u2713  " : "\u2717  ") + text);
        line.setTextColor(mActivity.getColor(ok ? R.color.good : R.color.danger));
        line.setTextSize(android.util.TypedValue.COMPLEX_UNIT_SP, 15f);
        line.setLineSpacing(0f, 1.3f);
        final LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT,
                LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = Math.round(6 * mActivity.getResources()
                .getDisplayMetrics().density);
        line.setLayoutParams(lp);
        mDiagOut.addView(line);
    }

    private void replayIntro() {
        mPrefs.setIntroDone(false);
        mActivity.startActivity(new Intent(mActivity, GetStartedActivity.class));
    }
}
