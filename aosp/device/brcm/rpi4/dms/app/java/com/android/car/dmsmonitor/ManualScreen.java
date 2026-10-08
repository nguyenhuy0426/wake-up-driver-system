// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/ManualScreen.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.WebView;
import android.widget.FrameLayout;
import android.widget.TextView;

/**
 * Sổ tay hướng dẫn, đóng gói trong assets nên đọc được khi không có mạng.
 *
 * Có bản dự phòng thuần text vì sổ tay là thứ người ta mở ĐÚNG LÚC hệ thống
 * đang hỏng; nếu nó cũng cần WebView mới hiện được thì nó vô dụng đúng lúc
 * cần nhất.
 */
final class ManualScreen implements Screen {

    private static final String TAG = "DmsManual";
    private static final String MANUAL_URL = "file:///android_asset/manual.html";

    private final View mRoot;
    private final FrameLayout mHost;
    private WebView mWeb;

    ManualScreen(Activity activity, ViewGroup parent) {
        mRoot = LayoutInflater.from(activity).inflate(R.layout.screen_manual, parent, false);
        mHost = mRoot.findViewById(R.id.manual_host);

        try {
            mWeb = new WebView(activity);
        } catch (Throwable t) {
            Log.e(TAG, "WebView unavailable, falling back to text", t);
            mWeb = null;
        }

        if (mWeb != null) {
            mWeb.setLayoutParams(new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
            mWeb.setBackgroundColor(activity.getColor(R.color.bg));
            // Sổ tay là HTML tĩnh trong assets: không cần JavaScript, nên tắt.
            mWeb.getSettings().setJavaScriptEnabled(false);
            mHost.addView(mWeb);
            mWeb.loadUrl(MANUAL_URL);
        } else {
            mHost.setVisibility(View.GONE);
            mRoot.findViewById(R.id.manual_fallback).setVisibility(View.VISIBLE);
            final TextView text = mRoot.findViewById(R.id.manual_text);
            text.setText(ManualText.PLAIN);
        }
    }

    @Override
    public View view() {
        return mRoot;
    }

    @Override
    public void onDestroy() {
        if (mWeb != null) {
            mHost.removeView(mWeb);
            mWeb.destroy();
            mWeb = null;
        }
    }
}
