// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/MapScreen.java
package com.android.car.dmsmonitor;

import android.Manifest;
import android.app.Activity;
import android.content.pm.PackageManager;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.net.ConnectivityManager;
import android.net.NetworkCapabilities;
import android.os.Bundle;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.ConsoleMessage;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.widget.TextView;

/**
 * Bản đồ trong xe: WebView + Leaflet, có tìm đường và chỉ đường từng ngã rẽ
 * (assets/map.html + assets/nav.js).
 *
 * Không dùng Google Maps vì cây AOSP này không có GMS — SDK Maps sẽ không bao
 * giờ khởi tạo được. Mọi giao diện bản đồ (ô tìm kiếm, băng chỉ đường, thông
 * báo lỗi mạng) nằm TRONG trang; phía Java chỉ đẩy vị trí GPS vào và chuyển
 * lời nhờ "tìm chỗ nghỉ" từ thẻ tài xế.
 *
 * Chỗ hỏng duy nhất trang không tự lo được — image không có provider WebView —
 * được hạ xuống thành một dòng chữ, không phải một màn hình trắng.
 */
final class MapScreen implements Screen, LocationListener {

    private static final String TAG = "DmsMap";
    private static final String MAP_URL = "file:///android_asset/map.html";

    /** 2 giây / 5 mét: đủ mượt để thấy xe chạy, không đủ để đốt pin GPS. */
    private static final long LOC_MIN_MS = 2_000L;
    private static final float LOC_MIN_M = 5f;

    private final Activity mActivity;
    private final View mRoot;
    private final FrameLayout mHost;
    private final TextView mFallback;
    private final TextView mLoading;

    private WebView mWeb;
    private boolean mPageReady;
    private boolean mVisible;
    private boolean mPermissionAsked;
    private Location mLastFix;
    /** Lời nhờ tìm chỗ nghỉ tới trước khi trang dựng xong — chạy khi xong. */
    private boolean mPendingFindRest;

    MapScreen(Activity activity, ViewGroup parent) {
        mActivity = activity;
        mRoot = LayoutInflater.from(activity).inflate(R.layout.screen_map, parent, false);
        mHost = mRoot.findViewById(R.id.map_host);
        mFallback = mRoot.findViewById(R.id.map_fallback);
        mLoading = mRoot.findViewById(R.id.map_loading);

        createWebView();
    }

    @Override
    public View view() {
        return mRoot;
    }

    // ------------------------------------------------------------- WebView

    private void createWebView() {
        try {
            mWeb = new WebView(mActivity);
        } catch (Throwable t) {
            // Cố tình bắt Throwable: thiếu provider WebView ném
            // AndroidRuntimeException, nhưng cũng có bản ném UnsatisfiedLinkError.
            // Không đường nào trong số đó được phép giết app chẩn đoán.
            Log.e(TAG, "WebView unavailable", t);
            showFallback(mActivity.getString(R.string.map_no_webview));
            return;
        }
        mWeb.setLayoutParams(new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        mWeb.setBackgroundColor(mActivity.getColor(R.color.bg));
        mWeb.getSettings().setJavaScriptEnabled(true);
        mWeb.getSettings().setDomStorageEnabled(true);
        mWeb.getSettings().setUserAgentString(
                mWeb.getSettings().getUserAgentString() + " VigilDMS/2.0");
        // Không cho trang tự mở file khác trong sandbox: trang này chỉ cần
        // chính nó cộng với tile qua HTTPS.
        mWeb.getSettings().setAllowFileAccessFromFileURLs(false);
        mWeb.getSettings().setAllowUniversalAccessFromFileURLs(false);
        mWeb.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                mPageReady = true;
                mLoading.setVisibility(View.GONE);
                verifyPage();
                if (mLastFix != null) push(mLastFix);
                if (!isOnline()) js("dmsNetwork(false)");
                if (mPendingFindRest) {
                    mPendingFindRest = false;
                    js("dmsFindRest()");
                }
            }

            @Override
            public void onReceivedError(WebView view, WebResourceRequest req,
                                        WebResourceError err) {
                // Ô bản đồ hỏng là chuyện thường khi mất sóng và trang tự lo
                // (#tilewarn). Chỉ khung trang chính hỏng mới đáng báo động —
                // nó có nghĩa là chính APK thiếu tệp.
                Log.w(TAG, "resource error " + err.getErrorCode() + " "
                        + err.getDescription() + " @ " + req.getUrl());
                if (req.isForMainFrame()) {
                    showFallback(mActivity.getString(R.string.map_load_error,
                            String.valueOf(err.getDescription())));
                }
            }

            @Override
            public void onReceivedHttpError(WebView view, WebResourceRequest req,
                                            WebResourceResponse res) {
                Log.w(TAG, "http " + res.getStatusCode() + " @ " + req.getUrl());
            }
        });
        // Console của trang đi thẳng vào logcat. Không có nó thì mọi lỗi
        // JavaScript đều biến mất không dấu vết, và "bản đồ trắng" trở thành
        // một triệu chứng không thể chẩn đoán từ xa.
        mWeb.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onConsoleMessage(ConsoleMessage m) {
                Log.d(TAG, "js:" + m.lineNumber() + " " + m.message());
                return true;
            }
        });
        mHost.addView(mWeb);
        mHost.setVisibility(View.VISIBLE);
        mFallback.setVisibility(View.GONE);
        mWeb.loadUrl(MAP_URL);
    }

    /**
     * Hỏi trang xem nó có thật sự dựng được bản đồ không.
     *
     * onPageFinished chỉ nói "đã tải xong tài nguyên", không nói "Leaflet đã
     * chạy". Phân biệt hai chuyện đó là khác biệt giữa một thông báo có ích và
     * một màn hình đen im lặng.
     */
    private void verifyPage() {
        if (mWeb == null) return;
        mWeb.evaluateJavascript("dmsStatus()", value -> {
            Log.i(TAG, "page status " + value);
            if (value == null || value.contains("leaflet=0") || value.contains("nav=0")) {
                showFallback(mActivity.getString(R.string.map_load_error,
                        "thiếu thư viện bản đồ trong ứng dụng"));
            }
        });
    }

    /** Tìm quán cà phê gần nhất — thẻ tài xế gọi khi người lái đang buồn ngủ. */
    void findRest() {
        if (mWeb == null) return;
        if (!mPageReady) {
            mPendingFindRest = true;
            return;
        }
        js("dmsFindRest()");
    }

    private void js(String script) {
        if (mWeb != null && mPageReady) mWeb.evaluateJavascript(script, null);
    }

    private void push(Location fix) {
        if (mWeb == null || !mPageReady) return;
        final String js = String.format(java.util.Locale.US,
                "dmsSetPosition(%.7f,%.7f,%.1f)",
                fix.getLatitude(), fix.getLongitude(),
                fix.hasAccuracy() ? fix.getAccuracy() : 0f);
        mWeb.evaluateJavascript(js, null);
    }

    private void showFallback(String message) {
        mFallback.setText(message);
        mFallback.setVisibility(View.VISIBLE);
        mLoading.setVisibility(View.GONE);
        mHost.setVisibility(View.GONE);
    }

    private boolean isOnline() {
        final ConnectivityManager cm =
                mActivity.getSystemService(ConnectivityManager.class);
        if (cm == null) return false;
        final NetworkCapabilities caps = cm.getNetworkCapabilities(cm.getActiveNetwork());
        return caps != null
                && caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
                && caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
    }

    // ------------------------------------------------------------ Vị trí

    @Override
    public void onShow() {
        mVisible = true;
        startLocation();
    }

    @Override
    public void onHide() {
        mVisible = false;
        stopLocation();
    }

    @Override
    public void onDestroy() {
        stopLocation();
        if (mWeb != null) {
            mHost.removeView(mWeb);
            mWeb.destroy();
            mWeb = null;
        }
    }

    /** Activity gọi lại sau khi người dùng trả lời hộp thoại quyền. */
    void onLocationPermissionResult() {
        if (mVisible) startLocation();
    }

    private boolean hasLocationPermission() {
        return mActivity.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION)
                == PackageManager.PERMISSION_GRANTED;
    }

    private void startLocation() {
        if (!hasLocationPermission()) {
            if (!mPermissionAsked) {
                mPermissionAsked = true;
                mActivity.requestPermissions(
                        new String[] {Manifest.permission.ACCESS_FINE_LOCATION},
                        DmsMonitorActivity.REQ_LOCATION);
            }
            return;
        }
        final LocationManager lm = mActivity.getSystemService(LocationManager.class);
        if (lm == null) return;
        try {
            // Chỉ GPS: NETWORK_PROVIDER trên head unit không có SIM/WiFi cố
            // định thì im lặng vĩnh viễn, đăng ký nó chỉ tạo ảo giác có dữ liệu.
            if (lm.isProviderEnabled(LocationManager.GPS_PROVIDER)) {
                lm.requestLocationUpdates(
                        LocationManager.GPS_PROVIDER, LOC_MIN_MS, LOC_MIN_M, this);
                final Location last =
                        lm.getLastKnownLocation(LocationManager.GPS_PROVIDER);
                if (last != null) onLocationChanged(last);
            }
            // Không có GPS thì trang tự xoay xở: nhấn giữ để đặt vị trí xe,
            // và chỉ đường chạy ở chế độ mô phỏng có ghi rõ trên màn hình.
        } catch (SecurityException | IllegalArgumentException e) {
            Log.w(TAG, "location updates unavailable", e);
        }
    }

    private void stopLocation() {
        final LocationManager lm = mActivity.getSystemService(LocationManager.class);
        if (lm == null) return;
        try {
            lm.removeUpdates(this);
        } catch (SecurityException e) {
            Log.w(TAG, "removeUpdates failed", e);
        }
    }

    @Override
    public void onLocationChanged(Location location) {
        mLastFix = location;
        push(location);
    }

    @Override
    public void onProviderEnabled(String provider) { }

    @Override
    public void onProviderDisabled(String provider) { }

    @Override
    public void onStatusChanged(String provider, int status, Bundle extras) { }

}
