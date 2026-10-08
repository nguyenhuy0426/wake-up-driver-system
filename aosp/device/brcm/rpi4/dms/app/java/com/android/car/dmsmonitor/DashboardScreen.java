// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/DashboardScreen.java
package com.android.car.dmsmonitor;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/**
 * Tab Tài xế: hình camera trực tiếp, trạng thái bằng lời thường, ba số đo dễ
 * hiểu — và phần kỹ thuật gập lại sau một nút.
 *
 * Luật cũ giữ nguyên ở MỌI chỗ hiện số: ô nào không chứng minh được còn mới
 * thì hiện KHÔNG BIẾT, không bao giờ là 0. Với PERCLOS thì -1 vẽ thành "0%"
 * sẽ biến "chưa đo được" thành "mắt mở suốt" — đúng loại nhầm lẫn nguy hiểm
 * nhất trong cả hệ thống này.
 */
final class DashboardScreen implements Screen {

    private static final String PREVIEW_URL = "http://127.0.0.1:8888/preview.bmp";

    private final Context mContext;
    private final View mRoot;

    private final DriverRing mRing;
    private final TextView mStateValue;
    private final TextView mStateDetail;
    private final TextView mPerclosValue;
    private final ProgressBar mPerclosBar;
    private final ImageView mCameraPreview;
    private final TextView mCameraLive;
    private final View mTechPanel;
    private final Button mTechToggle;
    private final TextView mFreshness;

    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private volatile boolean mStreamRunning = false;
    private Thread mStreamThread;

    /** Làm quen khuôn mặt, tốc độ phân tích. */
    private final MetricRow[] mFriendly = new MetricRow[2];
    /** Trạng thái thô, cảnh báo thô, camera, suy luận, CAN, hiệu chuẩn. */
    private final MetricRow[] mHealth = new MetricRow[6];
    /** FPS, khung đã xử lý, lỗi gửi CAN, lỗi ghi VHAL. */
    private final MetricRow[] mCounters = new MetricRow[4];

    private final int mColorGood;
    private final int mColorWarn;
    private final int mColorBad;
    private final int mColorUnknown;
    private final int mColorText;

    DashboardScreen(Context context, ViewGroup parent) {
        mContext = context;
        mRoot = LayoutInflater.from(context)
                .inflate(R.layout.screen_dashboard, parent, false);

        mRing = mRoot.findViewById(R.id.drv_ring);
        mStateValue = mRoot.findViewById(R.id.state_value);
        mStateDetail = mRoot.findViewById(R.id.state_age);
        mPerclosValue = mRoot.findViewById(R.id.perclos_value);
        mPerclosBar = mRoot.findViewById(R.id.perclos_bar);
        mCameraPreview = mRoot.findViewById(R.id.camera_preview);
        mCameraLive = mRoot.findViewById(R.id.camera_fps_text);
        mTechPanel = mRoot.findViewById(R.id.tech_panel);
        mTechToggle = mRoot.findViewById(R.id.tech_toggle);
        mFreshness = mRoot.findViewById(R.id.freshness);

        mColorGood = context.getColor(R.color.good);
        mColorWarn = context.getColor(R.color.warn);
        mColorBad = context.getColor(R.color.danger);
        mColorUnknown = context.getColor(R.color.unknown);
        mColorText = context.getColor(R.color.text_primary);

        buildRows(mRoot.findViewById(R.id.friendly_rows), mFriendly,
                R.string.drv_learning, R.string.drv_speed);
        buildRows(mRoot.findViewById(R.id.health_row), mHealth,
                R.string.hdr_state, R.string.lbl_warning, R.string.lbl_camera,
                R.string.lbl_inference, R.string.lbl_can, R.string.lbl_calibration);
        buildRows(mRoot.findViewById(R.id.metrics_grid), mCounters,
                R.string.lbl_fps, R.string.lbl_frames,
                R.string.lbl_can_fail, R.string.lbl_vhal_fail);

        mTechToggle.setOnClickListener(v -> {
            final boolean show = mTechPanel.getVisibility() != View.VISIBLE;
            mTechPanel.setVisibility(show ? View.VISIBLE : View.GONE);
            mTechToggle.setText(show ? R.string.drv_tech_hide : R.string.drv_tech);
        });
        setLive(R.string.drv_cam_waiting, mColorUnknown);
    }

    @Override
    public View view() {
        return mRoot;
    }

    @Override
    public void onShow() {
        startPreviewStream();
    }

    @Override
    public void onHide() {
        stopPreviewStream();
    }

    @Override
    public void onDestroy() {
        stopPreviewStream();
    }

    // ----------------------------------------------------- Hình camera

    private synchronized void startPreviewStream() {
        if (mStreamRunning) return;
        mStreamRunning = true;
        mStreamThread = new Thread(this::runPreviewLoop, "DmsPreviewPoller");
        mStreamThread.setDaemon(true);
        mStreamThread.start();
    }

    private synchronized void stopPreviewStream() {
        mStreamRunning = false;
        if (mStreamThread != null) {
            mStreamThread.interrupt();
            mStreamThread = null;
        }
    }

    /** dmsd phục vụ ảnh xem trước qua HTTP nội bộ; ~10 ảnh/giây là đủ để thấy "sống". */
    private void runPreviewLoop() {
        while (mStreamRunning) {
            HttpURLConnection conn = null;
            try {
                conn = (HttpURLConnection) new URL(PREVIEW_URL).openConnection();
                conn.setConnectTimeout(800);
                conn.setReadTimeout(1200);
                if (conn.getResponseCode() == 200) {
                    try (InputStream in = conn.getInputStream()) {
                        final Bitmap bmp = BitmapFactory.decodeStream(in);
                        if (bmp != null && mStreamRunning) {
                            mMainHandler.post(() -> {
                                if (!mStreamRunning) return;
                                mCameraPreview.setImageBitmap(bmp);
                                setLive(R.string.drv_cam_live, mColorGood);
                            });
                        }
                    }
                } else {
                    mMainHandler.post(() -> setLive(R.string.drv_cam_waiting, mColorWarn));
                }
            } catch (Exception e) {
                mMainHandler.post(() -> setLive(R.string.drv_cam_off, mColorUnknown));
            } finally {
                if (conn != null) conn.disconnect();
            }
            try {
                Thread.sleep(100);
            } catch (InterruptedException e) {
                break;
            }
        }
    }

    private void setLive(int textRes, int color) {
        if (!mStreamRunning && textRes == R.string.drv_cam_live) return;
        mCameraLive.setText(textRes);
        mCameraLive.setTextColor(color);
    }

    // ------------------------------------------------------------ Dựng

    private void buildRows(LinearLayout host, MetricRow[] out, int... labels) {
        final LayoutInflater inflater = LayoutInflater.from(mContext);
        for (int i = 0; i < labels.length; i++) {
            final View row = inflater.inflate(R.layout.item_metric, host, false);
            ((TextView) row.findViewById(R.id.metric_label)).setText(labels[i]);
            out[i] = new MetricRow(row);
            host.addView(row);
        }
    }

    // ------------------------------------------------------------- Vẽ

    @Override
    public void onDmsUpdate(VhalClient client) {
        final HealthVector h = client.freshHealth();
        renderStatus(client, h);
        renderPerclos(h);
        renderFriendly(h);
        renderTech(client, h);
    }

    private void renderStatus(VhalClient client, HealthVector h) {
        final DriverStatus s = DriverStatus.of(
                client.isDaemonAlive(), client.freshInt(client.state()), h);
        final int color = HomeScreen.colorFor(mContext, s.level);
        mStateValue.setText(s.title);
        mStateValue.setTextColor(s.level == DriverStatus.Level.ALERT ? color : mColorText);
        mStateDetail.setText(s.detail);
        mRing.setValue(s.alertness, color);
    }

    private void renderPerclos(HealthVector h) {
        if (h == null || !h.hasPerclos()) {
            mPerclosValue.setText(mContext.getString(R.string.unmeasured));
            mPerclosValue.setTextColor(mColorUnknown);
            mPerclosBar.setProgress(0);
            return;
        }
        final int pct = Math.max(0, Math.min(100, h.perclosPct));
        final int color = perclosColor(pct);
        mPerclosValue.setText(pct + "%");
        mPerclosValue.setTextColor(color);
        mPerclosBar.setProgress(pct);
        mPerclosBar.setProgressTintList(ColorStateList.valueOf(color));
    }

    private void renderFriendly(HealthVector h) {
        if (h == null) {
            final String why = mContext.getString(R.string.unmeasured);
            for (MetricRow r : mFriendly) r.set(why, mColorUnknown);
            return;
        }
        mFriendly[0].set(mContext.getString(h.calibrated
                ? R.string.drv_learning_done : R.string.drv_learning_running),
                h.calibrated ? mColorGood : mColorWarn);
        mFriendly[1].set(mContext.getString(R.string.drv_speed_value, h.fpsText()),
                h.fpsX10 > 0 ? mColorText : mColorBad);
    }

    private void renderTech(VhalClient client, HealthVector h) {
        final Integer state = client.freshInt(client.state());
        final Integer warning = client.freshInt(client.warning());
        mHealth[0].set(state == null ? mContext.getString(R.string.awaiting_data)
                : DmsProps.stateLabel(state), state == null ? mColorUnknown : mColorText);
        mHealth[1].set(warning == null ? mContext.getString(R.string.unmeasured)
                : DmsProps.warningLabel(warning), warning == null ? mColorUnknown : mColorText);

        if (h == null) {
            final String why = mContext.getString(R.string.unmeasured);
            for (int i = 2; i < mHealth.length; i++) mHealth[i].set(why, mColorUnknown);
            for (MetricRow r : mCounters) r.set(why, mColorUnknown);
        } else {
            mHealth[2].set(okOr(h.cameraOk, R.string.fault), h.cameraOk ? mColorGood : mColorBad);
            mHealth[3].set(okOr(h.inferenceOk, R.string.fault),
                    h.inferenceOk ? mColorGood : mColorBad);
            mHealth[4].set(okOr(h.canOk, R.string.down), h.canOk ? mColorGood : mColorBad);
            // Chưa hiệu chuẩn xong KHÔNG phải hỏng — là một pha hợp lệ lúc khởi động.
            mHealth[5].set(okOr(h.calibrated, R.string.calibrating),
                    h.calibrated ? mColorGood : mColorWarn);
            mCounters[0].set(h.fpsText(), h.fpsX10 > 0 ? mColorGood : mColorBad);
            mCounters[1].set(String.valueOf(h.frames), mColorText);
            mCounters[2].set(String.valueOf(h.sendFailures),
                    h.sendFailures == 0 ? mColorGood : mColorBad);
            mCounters[3].set(String.valueOf(h.vhalFailures),
                    h.vhalFailures == 0 ? mColorGood : mColorBad);
        }
        final PropSample s = client.state();
        mFreshness.setText(client.isDaemonAlive()
                ? "dmsd OK · " + (s == null ? mContext.getString(R.string.never)
                        : mContext.getString(R.string.age_seconds, s.ageSeconds()))
                : "dmsd · " + client.unknownReason());
    }

    private String okOr(boolean ok, int badRes) {
        return mContext.getString(ok ? R.string.ok : badRes);
    }

    /** Ngưỡng hiển thị, không phải ngưỡng cảnh báo — cảnh báo là việc của dmsd. */
    private int perclosColor(int pct) {
        if (pct >= 40) return mColorBad;
        if (pct >= 20) return mColorWarn;
        return mColorGood;
    }

    static void tint(View dot, int color) {
        final android.graphics.drawable.Drawable d = dot.getBackground();
        if (d instanceof GradientDrawable) {
            ((GradientDrawable) d.mutate()).setColor(color);
        } else if (d != null) {
            d.mutate().setTint(color);
        }
    }

    private static final class MetricRow {
        private final TextView value;

        MetricRow(View row) {
            value = row.findViewById(R.id.metric_value);
        }

        void set(String text, int color) {
            value.setText(text);
            value.setTextColor(color);
        }
    }
}
