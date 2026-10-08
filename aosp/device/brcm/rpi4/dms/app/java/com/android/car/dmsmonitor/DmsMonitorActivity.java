// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/DmsMonitorActivity.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Vỏ ứng dụng: rail điều hướng + vùng nội dung + dải cảnh báo buồn ngủ.
 *
 * Activity này không vẽ dữ liệu DMS — nó giữ VhalClient, giữ nhịp vẽ, và đẩy
 * dữ liệu xuống mọi màn hình đã dựng. Màn hình chính, tab Tài xế và trợ lý
 * cần CÙNG dữ liệu đó, và hai bản sao của cùng một đăng ký VHAL là hai cơ hội
 * để chúng bất đồng.
 *
 * Nhịp vẽ 500 ms giữ nguyên từ bản cũ vì lý do cũ: dmsd chết thì event NGỪNG
 * tới, không có sự kiện "đã chết" nào để bám vào, nên chỉ một nhịp đồng hồ mới
 * lật được màn hình sang KHÔNG BIẾT.
 */
public final class DmsMonitorActivity extends Activity
        implements VhalClient.Listener, HomeScreen.Host, AppsScreen.Host {

    /** Mã yêu cầu quyền vị trí — MapScreen dùng lại hằng này. */
    static final int REQ_LOCATION = 1001;

    private static final long RENDER_PERIOD_MS = 500L;

    private static final int TAB_HOME = 0;
    private static final int TAB_DRIVER = 1;
    private static final int TAB_APPS = 2;
    private static final int TAB_ASSISTANT = 3;
    private static final int TAB_SETTINGS = 4;
    /** Không có mục trên rail: mở từ ô "Hướng dẫn" trong tab Ứng dụng. */
    private static final int TAB_MANUAL = 5;
    private static final int TAB_COUNT = 6;

    private static final int[] NAV_LABELS = {
        R.string.nav_home, R.string.nav_driver, R.string.nav_apps,
        R.string.nav_assistant, R.string.nav_settings,
    };
    private static final int[] NAV_ICONS = {
        R.drawable.ic_home, R.drawable.ic_driver, R.drawable.ic_apps,
        R.drawable.ic_assistant, R.drawable.ic_settings,
    };

    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final Screen[] mScreens = new Screen[TAB_COUNT];
    private final View[] mNavItems = new View[NAV_LABELS.length];

    private VhalClient mVhal;
    private Prefs mPrefs;
    private FrameLayout mContent;
    private View mDaemonDot;
    private TextView mDaemonText;
    private View mAlertBanner;
    private TextView mAlertTitle;
    private int mCurrent = -1;

    private final Runnable mTick = new Runnable() {
        @Override
        public void run() {
            // Poll trước, vẽ sau: kết quả poll gọi onVhalChanged() để vẽ lại
            // ngay khi về, còn render() ở đây lật ô sang KHÔNG BIẾT nếu dmsd
            // thật sự đã ngừng làm mới dấu thời gian.
            if (mVhal != null) mVhal.poll();
            render();
            mHandler.postDelayed(this, RENDER_PERIOD_MS);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        mPrefs = new Prefs(this);
        setContentView(R.layout.activity_dms_monitor);

        WindowFit.applySystemBars(findViewById(R.id.app_root),
                () -> mCurrent == TAB_ASSISTANT || mCurrent == TAB_SETTINGS);

        mContent = findViewById(R.id.content);
        mDaemonDot = findViewById(R.id.daemon_dot);
        mDaemonText = findViewById(R.id.daemon_text);
        mAlertBanner = findViewById(R.id.alert_banner);
        mAlertTitle = findViewById(R.id.alert_title);
        findViewById(R.id.alert_action).setOnClickListener(v -> {
            select(TAB_HOME);
            ((HomeScreen) mScreens[TAB_HOME]).findRest();
        });

        buildNav();

        mVhal = new VhalClient(this, this);
        mVhal.connect();

        select(TAB_HOME);

        // Giới thiệu chồng LÊN màn hình chính chứ không thay thế: đóng nó lại
        // là thấy ngay app đã sẵn sàng, không phải một lần khởi động thứ hai.
        if (!mPrefs.isIntroDone()) {
            startActivity(new Intent(this, GetStartedActivity.class));
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        mHandler.post(mTick);
        if (mCurrent >= 0 && mScreens[mCurrent] != null) {
            mScreens[mCurrent].onShow();
        }
    }

    @Override
    protected void onPause() {
        super.onPause();
        mHandler.removeCallbacks(mTick);
        if (mCurrent >= 0 && mScreens[mCurrent] != null) {
            mScreens[mCurrent].onHide();
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        mHandler.removeCallbacks(mTick);
        for (Screen s : mScreens) {
            if (s != null) s.onDestroy();
        }
        if (mVhal != null) {
            mVhal.disconnect();
            mVhal = null;
        }
    }

    @Override
    public void onRequestPermissionsResult(
            int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQ_LOCATION && mScreens[TAB_HOME] instanceof HomeScreen) {
            ((HomeScreen) mScreens[TAB_HOME]).map().onLocationPermissionResult();
        }
    }

    // ------------------------------------------------------ Host callbacks

    @Override
    public void openDriverDetail() {
        select(TAB_DRIVER);
    }

    @Override
    public void openManual() {
        select(TAB_MANUAL);
    }

    // ---------------------------------------------------------- Điều hướng

    private void buildNav() {
        final LinearLayout host = findViewById(R.id.nav_items);
        final LayoutInflater inflater = LayoutInflater.from(this);
        for (int i = 0; i < NAV_LABELS.length; i++) {
            final int index = i;
            final View item = inflater.inflate(R.layout.item_nav, host, false);
            ((ImageView) item.findViewById(R.id.nav_icon)).setImageResource(NAV_ICONS[i]);
            ((TextView) item.findViewById(R.id.nav_label)).setText(NAV_LABELS[i]);
            item.setContentDescription(getString(NAV_LABELS[i]));
            item.setOnClickListener(v -> select(index));
            mNavItems[i] = item;
            host.addView(item);
        }
    }

    private void select(int index) {
        if (index == mCurrent) return;
        if (mCurrent >= 0 && mScreens[mCurrent] != null) {
            mScreens[mCurrent].onHide();
        }
        mCurrent = index;

        final Screen screen = screenFor(index);
        mContent.removeAllViews();
        mContent.addView(screen.view());
        screen.onShow();
        screen.onDmsUpdate(mVhal);

        // Hướng dẫn mở từ tab Ứng dụng nên rail vẫn sáng ở mục đó.
        final int lit = index == TAB_MANUAL ? TAB_APPS : index;
        final int on = getColor(R.color.text_primary);
        final int off = getColor(R.color.text_dim);
        for (int i = 0; i < mNavItems.length; i++) {
            final boolean active = i == lit;
            mNavItems[i].setActivated(active);
            ((ImageView) mNavItems[i].findViewById(R.id.nav_icon))
                    .setColorFilter(active ? getColor(R.color.accent) : off);
            ((TextView) mNavItems[i].findViewById(R.id.nav_label))
                    .setTextColor(active ? on : off);
        }
        renderAlertBanner();
        // Chuyển tab lúc bàn phím đang mở: tab mới có thể cần (hoặc không cần)
        // chừa chỗ cho bàn phím — xem WindowFit.
        findViewById(R.id.app_root).requestApplyInsets();
    }

    /** Dựng lười: WebView của sổ tay chỉ tốn bộ nhớ khi được mở. */
    private Screen screenFor(int index) {
        if (mScreens[index] == null) {
            switch (index) {
                case TAB_DRIVER:
                    mScreens[index] = new DashboardScreen(this, mContent);
                    break;
                case TAB_APPS:
                    mScreens[index] = new AppsScreen(this, mContent, this);
                    break;
                case TAB_ASSISTANT:
                    mScreens[index] = new AssistantScreen(this, mContent, mPrefs);
                    break;
                case TAB_SETTINGS:
                    mScreens[index] = new SettingsScreen(this, mContent, mPrefs);
                    break;
                case TAB_MANUAL:
                    mScreens[index] = new ManualScreen(this, mContent);
                    break;
                case TAB_HOME:
                default:
                    mScreens[index] = new HomeScreen(this, mContent, this);
                    break;
            }
        }
        return mScreens[index];
    }

    @Override
    public void onBackPressed() {
        // Các tab không phải một ngăn xếp; Back đưa về màn hình chính thay vì
        // đẩy tài xế ra khỏi app giữa lúc đang lái.
        if (mCurrent == TAB_MANUAL) {
            select(TAB_APPS);
        } else if (mCurrent != TAB_HOME) {
            select(TAB_HOME);
        } else {
            super.onBackPressed();
        }
    }

    // ---------------------------------------------------------------- Vẽ

    @Override
    public void onVhalChanged() {
        render();
    }

    private void render() {
        if (mVhal == null) return;
        renderDaemon();
        renderAlertBanner();
        // Trợ lý cần trạng thái mới nhất kể cả khi đang ở tab khác: câu hỏi
        // đầu tiên sau khi mở tab không nên mang theo ngữ cảnh rỗng.
        for (Screen s : mScreens) {
            if (s != null) s.onDmsUpdate(mVhal);
        }
    }

    private void renderDaemon() {
        final boolean alive = mVhal.isDaemonAlive();
        DashboardScreen.tint(mDaemonDot, getColor(alive ? R.color.good : R.color.unknown));
        mDaemonText.setText(alive ? R.string.daemon_running : R.string.daemon_unknown);
    }

    /**
     * Màn hình chính đã có thẻ tài xế đỏ rực; ở mọi tab khác, cảnh báo buồn
     * ngủ phải theo người lái tới đó.
     */
    private void renderAlertBanner() {
        if (mVhal == null || mAlertBanner == null) return;
        final DriverStatus s = DriverStatus.of(mVhal.isDaemonAlive(),
                mVhal.freshInt(mVhal.state()), mVhal.freshHealth());
        final boolean show = s.level == DriverStatus.Level.ALERT && mCurrent != TAB_HOME;
        mAlertBanner.setVisibility(show ? View.VISIBLE : View.GONE);
        if (show) mAlertTitle.setText(s.title + ". " + s.detail);
    }
}
