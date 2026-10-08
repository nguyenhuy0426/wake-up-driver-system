// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/HomeScreen.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

/**
 * Màn hình chính: thẻ tài xế + thẻ nhạc bên trái, bản đồ bên phải.
 *
 * Thẻ tài xế chỉ nói đúng một điều bằng lời thường (DriverStatus) và đổi
 * màu theo mức; số đo kỹ thuật nằm ở tab Tài xế, chạm vào thẻ là tới.
 */
final class HomeScreen implements Screen {

    /** Thao tác cần vỏ ứng dụng thực hiện. */
    interface Host {
        void openDriverDetail();
    }

    private final Activity mActivity;
    private final View mRoot;
    private final View mDriverCard;
    private final TextView mTitle;
    private final TextView mDetail;
    private final DriverRing mRing;
    private final View mRestButton;
    private final TextView mChipCamera;
    private final TextView mChipAlarm;
    private final MediaCard mMedia;
    private final MapScreen mMap;

    private DriverStatus.Level mLastLevel;

    HomeScreen(Activity activity, ViewGroup parent, Host host) {
        mActivity = activity;
        mRoot = LayoutInflater.from(activity).inflate(R.layout.screen_home, parent, false);
        mDriverCard = mRoot.findViewById(R.id.driver_card);
        mTitle = mRoot.findViewById(R.id.driver_title);
        mDetail = mRoot.findViewById(R.id.driver_detail);
        mRing = mRoot.findViewById(R.id.driver_ring);
        mRestButton = mRoot.findViewById(R.id.driver_rest);
        mChipCamera = mRoot.findViewById(R.id.chip_camera);
        mChipAlarm = mRoot.findViewById(R.id.chip_alarm);

        mDriverCard.setOnClickListener(v -> host.openDriverDetail());
        mRestButton.setOnClickListener(v -> findRest());

        mMedia = new MediaCard(activity, mRoot.findViewById(R.id.media_card));

        final FrameLayout mapHost = mRoot.findViewById(R.id.home_map);
        mMap = new MapScreen(activity, mapHost);
        mapHost.addView(mMap.view());
    }

    @Override
    public View view() {
        return mRoot;
    }

    MapScreen map() {
        return mMap;
    }

    /** Tìm chỗ nghỉ trên bản đồ của chính màn hình này. */
    void findRest() {
        mMap.findRest();
    }

    @Override
    public void onShow() {
        mMedia.start();
        mMap.onShow();
    }

    @Override
    public void onHide() {
        mMedia.stop();
        mMap.onHide();
    }

    @Override
    public void onDestroy() {
        mMedia.stop();
        mMap.onDestroy();
    }

    @Override
    public void onDmsUpdate(VhalClient client) {
        final HealthVector health = client.freshHealth();
        final DriverStatus s = DriverStatus.of(
                client.isDaemonAlive(), client.freshInt(client.state()), health);

        mTitle.setText(s.title);
        mDetail.setText(s.detail);
        final int color = colorFor(s.level);
        mTitle.setTextColor(s.level == DriverStatus.Level.ALERT
                ? color : mActivity.getColor(R.color.text_primary));
        mRing.setValue(s.alertness, color);

        if (s.level != mLastLevel) {
            mLastLevel = s.level;
            mDriverCard.setBackgroundResource(s.level == DriverStatus.Level.ALERT
                    ? R.drawable.bg_alert : R.drawable.bg_panel);
            mRestButton.setVisibility(s.level == DriverStatus.Level.ALERT
                    || s.level == DriverStatus.Level.CAUTION ? View.VISIBLE : View.GONE);
        }

        chip(mChipCamera, DriverStatus.cameraLabel(health), health != null && health.cameraOk);
        chip(mChipAlarm, DriverStatus.alarmLabel(health), health != null && health.canOk);
    }

    private void chip(TextView chip, String text, boolean ok) {
        chip.setText(text);
        final int tint = mActivity.getColor(ok ? R.color.good : R.color.text_dim);
        chip.setCompoundDrawableTintList(android.content.res.ColorStateList.valueOf(tint));
        chip.setTextColor(mActivity.getColor(ok ? R.color.text_secondary : R.color.text_dim));
    }

    /** Màu theo mức — dùng chung với dải cảnh báo và tab Tài xế. */
    static int colorFor(android.content.Context c, DriverStatus.Level level) {
        switch (level) {
            case GOOD: return c.getColor(R.color.good);
            case LEARNING: return c.getColor(R.color.accent);
            case CAUTION: return c.getColor(R.color.warn);
            case ALERT: return c.getColor(R.color.danger);
            case UNKNOWN:
            default: return c.getColor(R.color.unknown);
        }
    }

    private int colorFor(DriverStatus.Level level) {
        return colorFor(mActivity, level);
    }
}
