// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/DmsMonitorActivity.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.car.Car;
import android.car.hardware.CarPropertyValue;
import android.car.hardware.property.CarPropertyManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.widget.TextView;

/**
 * Màn hình chẩn đoán DMS (DMS-08).
 *
 * Nó đọc ba property: hai property DDAW chuẩn do dmsd ghi qua VHAL, và một
 * property vendor mang sức khoẻ camera/suy luận/CAN/hiệu chuẩn.
 *
 * Nguyên tắc chi phối toàn bộ file này: KHÔNG BAO GIỜ vẽ một con số mà ta
 * không chứng minh được là còn mới. Property store giữ lại giá trị cuối cùng
 * mãi mãi, kể cả khi dmsd đã chết — nên mọi ô đều đi qua PropSample.isFresh()
 * và rơi về KHÔNG BIẾT/HỎNG khi quá hạn.
 */
public final class DmsMonitorActivity extends Activity {

    private static final String TAG = "DmsMonitor";

    /**
     * Vẽ lại theo nhịp riêng, không chỉ khi có event. dmsd chết thì event
     * NGỪNG tới — không có sự kiện "đã chết" nào để bám vào, nên chỉ một
     * nhịp đồng hồ mới lật được màn hình sang KHÔNG BIẾT.
     */
    private static final long RENDER_PERIOD_MS = 500L;

    private static final int COLOR_BAD = 0xFFD32F2F;
    private static final int COLOR_WARN = 0xFFF9A825;
    private static final int COLOR_GOOD = 0xFF2E7D32;
    private static final int COLOR_UNKNOWN = 0xFF9E9E9E;

    private final Handler mHandler = new Handler(Looper.getMainLooper());

    private Car mCar;
    private CarPropertyManager mPropertyManager;
    private boolean mCarReady;
    private boolean mPermissionDenied;

    private PropSample mState;
    private PropSample mWarning;
    private PropSample mStatus;

    private TextView mTvState;
    private TextView mTvStateAge;
    private TextView mTvWarning;
    private TextView mTvCamera;
    private TextView mTvInference;
    private TextView mTvCan;
    private TextView mTvCalibration;
    private TextView mTvPerclos;
    private TextView mTvFps;
    private TextView mTvFrames;
    private TextView mTvCanFail;
    private TextView mTvVhalFail;

    private final Runnable mTick = new Runnable() {
        @Override
        public void run() {
            render();
            mHandler.postDelayed(this, RENDER_PERIOD_MS);
        }
    };

    private final Car.CarServiceLifecycleListener mLifecycle =
            new Car.CarServiceLifecycleListener() {
                @Override
                public void onLifecycleChanged(Car car, boolean ready) {
                    if (ready) {
                        onCarReady(car);
                    } else {
                        onCarGone();
                    }
                    render();
                }
            };

    private final CarPropertyManager.CarPropertyEventCallback mCallback =
            new CarPropertyManager.CarPropertyEventCallback() {
                @Override
                public void onChangeEvent(CarPropertyValue value) {
                    store(value);
                    render();
                }

                @Override
                public void onErrorEvent(int propertyId, int areaId) {
                    // Lỗi ở đây là lỗi của một lần setProperty; ta chỉ đọc.
                    // Ghi log để còn lần theo, nhưng không bịa trạng thái.
                    Log.w(TAG, "property error: prop=" + propertyId + " area=" + areaId);
                }
            };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_dms_monitor);
        bindViews();
        render();
        // DO_NOT_WAIT chứ không phải WAIT_FOREVER: WAIT_FOREVER khoá luôn
        // thread chính cho tới khi CarService lên, tức treo cả màn hình đúng
        // vào lúc màn hình cần nói "CarService chưa sẵn sàng".
        mCar = Car.createCar(this, null, Car.CAR_WAIT_TIMEOUT_DO_NOT_WAIT, mLifecycle);
    }

    private void bindViews() {
        mTvState = findViewById(R.id.tv_state);
        mTvStateAge = findViewById(R.id.tv_state_age);
        mTvWarning = findViewById(R.id.tv_warning);
        mTvCamera = findViewById(R.id.tv_camera);
        mTvInference = findViewById(R.id.tv_inference);
        mTvCan = findViewById(R.id.tv_can);
        mTvCalibration = findViewById(R.id.tv_calibration);
        mTvPerclos = findViewById(R.id.tv_perclos);
        mTvFps = findViewById(R.id.tv_fps);
        mTvFrames = findViewById(R.id.tv_frames);
        mTvCanFail = findViewById(R.id.tv_can_fail);
        mTvVhalFail = findViewById(R.id.tv_vhal_fail);
    }

    @Override
    protected void onResume() {
        super.onResume();
        mHandler.post(mTick);
    }

    @Override
    protected void onPause() {
        super.onPause();
        mHandler.removeCallbacks(mTick);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        unsubscribe();
        if (mCar != null) {
            mCar.disconnect();
            mCar = null;
        }
    }

    // ---------------------------------------------------------------- Car

    private void onCarReady(Car car) {
        mCarReady = true;
        mPropertyManager =
                (CarPropertyManager) car.getCarManager(Car.PROPERTY_SERVICE);
        if (mPropertyManager == null) {
            Log.e(TAG, "CarPropertyManager unavailable although car is ready");
            return;
        }
        subscribe(DmsProps.DROWSINESS_STATE);
        subscribe(DmsProps.DROWSINESS_WARNING);
        subscribe(DmsProps.DMS_STATUS);
    }

    private void onCarGone() {
        // Xoá mẫu cũ: CarService chết thì mọi thứ ta biết đều hết hạn ngay,
        // giữ lại chỉ để hiện tiếp là nói dối.
        mCarReady = false;
        mPropertyManager = null;
        mState = null;
        mWarning = null;
        mStatus = null;
    }

    private void subscribe(int propertyId) {
        try {
            if (!mPropertyManager.registerCallback(
                    mCallback, propertyId, CarPropertyManager.SENSOR_RATE_ONCHANGE)) {
                // registerCallback trả false chứ không ném: bỏ qua giá trị trả
                // về là cách chắc chắn để có một màn hình đứng im vĩnh viễn mà
                // không ai biết tại sao.
                Log.e(TAG, "registerCallback refused for prop " + propertyId);
                return;
            }
            // Nạp mồi: event chỉ về khi giá trị ĐỔI, nên nếu dmsd đã ghi xong
            // trước lúc app mở thì không có event nào tới và màn hình sẽ trống.
            store(mPropertyManager.getProperty(propertyId, DmsProps.AREA_GLOBAL));
        } catch (SecurityException e) {
            // Thiếu quyền là lỗi cấu hình, không phải "tài xế tỉnh táo".
            mPermissionDenied = true;
            Log.e(TAG, "no permission for prop " + propertyId, e);
        } catch (IllegalArgumentException e) {
            // VHAL không khai property này — thường là thiếu file override.
            Log.e(TAG, "prop " + propertyId + " not supported by VHAL", e);
        } catch (RuntimeException e) {
            // PropertyNotAvailable/CarInternalError: hỏng tạm thời. Nhịp vẽ vẫn
            // chạy và ô sẽ hiện KHÔNG BIẾT — thà vậy còn hơn văng app chẩn đoán.
            Log.e(TAG, "read failed for prop " + propertyId, e);
        }
    }

    private void unsubscribe() {
        if (mPropertyManager == null) return;
        try {
            mPropertyManager.unregisterCallback(mCallback);
        } catch (RuntimeException e) {
            Log.w(TAG, "unregisterCallback failed", e);
        }
    }

    private void store(CarPropertyValue<?> cpv) {
        final PropSample s = PropSample.of(cpv);
        if (s == null) return;
        switch (cpv.getPropertyId()) {
            case DmsProps.DROWSINESS_STATE:
                mState = s;
                break;
            case DmsProps.DROWSINESS_WARNING:
                mWarning = s;
                break;
            case DmsProps.DMS_STATUS:
                mStatus = s;
                break;
            default:
                break;
        }
    }

    // ------------------------------------------------------------- Render

    private String unknownReason() {
        if (mPermissionDenied) return getString(R.string.no_permission);
        if (!mCarReady) return getString(R.string.car_unavailable);
        return getString(R.string.unknown);
    }

    /** @return giá trị int còn hạn, hoặc null khi không có gì đáng tin. */
    private Integer freshInt(PropSample s) {
        if (s == null || !s.isFresh()) return null;
        return (s.value() instanceof Integer) ? (Integer) s.value() : null;
    }

    private void render() {
        renderState();
        renderWarning();
        renderHealth();
        renderMetrics();
    }

    private void renderState() {
        final Integer v = freshInt(mState);
        if (v == null) {
            mTvState.setText(unknownReason());
            mTvState.setTextColor(COLOR_UNKNOWN);
        } else {
            mTvState.setText(DmsProps.stateLabel(v));
            mTvState.setTextColor(stateColor(v));
        }
        mTvStateAge.setText(ageText(mState));
        mTvStateAge.setTextColor(
                mState != null && mState.isFresh() ? COLOR_UNKNOWN : COLOR_BAD);
    }

    private int stateColor(int v) {
        if (DmsProps.isError(v)) return COLOR_BAD;
        if (DmsProps.isAlarming(v)) return COLOR_BAD;
        return v >= 6 ? COLOR_WARN : COLOR_GOOD;
    }

    private String ageText(PropSample s) {
        if (s == null) return getString(R.string.never);
        if (!s.isFresh()) {
            return getString(R.string.stale) + " — "
                    + getString(R.string.age_seconds, s.ageSeconds());
        }
        return getString(R.string.age_seconds, s.ageSeconds());
    }

    private void renderWarning() {
        final Integer v = freshInt(mWarning);
        if (v == null) {
            setRow(mTvWarning, R.string.lbl_warning, unknownReason(), COLOR_UNKNOWN);
            return;
        }
        final int color;
        if (DmsProps.isError(v)) {
            color = COLOR_BAD;
        } else {
            color = v == DmsProps.WARNING_YES ? COLOR_BAD : COLOR_GOOD;
        }
        setRow(mTvWarning, R.string.lbl_warning, DmsProps.warningLabel(v), color);
    }

    /** @return null khi DMS_STATUS vắng mặt, quá hạn, hoặc sai bố cục. */
    private HealthVector freshHealth() {
        if (mStatus == null || !mStatus.isFresh()) return null;
        return HealthVector.decode(mStatus.value());
    }

    private void renderHealth() {
        final HealthVector h = freshHealth();
        if (h == null) {
            final String why = unknownReason();
            setRow(mTvCamera, R.string.lbl_camera, why, COLOR_UNKNOWN);
            setRow(mTvInference, R.string.lbl_inference, why, COLOR_UNKNOWN);
            setRow(mTvCan, R.string.lbl_can, why, COLOR_UNKNOWN);
            setRow(mTvCalibration, R.string.lbl_calibration, why, COLOR_UNKNOWN);
            return;
        }
        setRow(mTvCamera, R.string.lbl_camera, okOr(h.cameraOk, R.string.fault),
                h.cameraOk ? COLOR_GOOD : COLOR_BAD);
        setRow(mTvInference, R.string.lbl_inference,
                okOr(h.inferenceOk, R.string.fault),
                h.inferenceOk ? COLOR_GOOD : COLOR_BAD);
        setRow(mTvCan, R.string.lbl_can, okOr(h.canOk, R.string.down),
                h.canOk ? COLOR_GOOD : COLOR_BAD);
        // Chưa hiệu chuẩn xong KHÔNG phải hỏng — nó là một pha hợp lệ lúc
        // khởi động, nên là vàng chứ không đỏ.
        setRow(mTvCalibration, R.string.lbl_calibration,
                okOr(h.calibrated, R.string.calibrating),
                h.calibrated ? COLOR_GOOD : COLOR_WARN);
    }

    private String okOr(boolean ok, int badRes) {
        return getString(ok ? R.string.ok : badRes);
    }

    private void renderMetrics() {
        final HealthVector h = freshHealth();
        if (h == null) {
            final String why = unknownReason();
            setRow(mTvPerclos, R.string.lbl_perclos, why, COLOR_UNKNOWN);
            setRow(mTvFps, R.string.lbl_fps, why, COLOR_UNKNOWN);
            setRow(mTvFrames, R.string.lbl_frames, why, COLOR_UNKNOWN);
            setRow(mTvCanFail, R.string.lbl_can_fail, why, COLOR_UNKNOWN);
            setRow(mTvVhalFail, R.string.lbl_vhal_fail, why, COLOR_UNKNOWN);
            return;
        }
        // -1 nghĩa là chưa đo được; vẽ nó thành "0%" là biến "chưa biết"
        // thành "mắt mở suốt" — đúng loại nhầm lẫn nguy hiểm nhất ở đây.
        setRow(mTvPerclos, R.string.lbl_perclos,
                h.hasPerclos() ? h.perclosPct + "%" : getString(R.string.unknown),
                h.hasPerclos() ? COLOR_GOOD : COLOR_UNKNOWN);
        setRow(mTvFps, R.string.lbl_fps, h.fpsText(),
                h.fpsX10 > 0 ? COLOR_GOOD : COLOR_BAD);
        setRow(mTvFrames, R.string.lbl_frames, String.valueOf(h.frames), COLOR_GOOD);
        setRow(mTvCanFail, R.string.lbl_can_fail, String.valueOf(h.sendFailures),
                h.sendFailures == 0 ? COLOR_GOOD : COLOR_BAD);
        setRow(mTvVhalFail, R.string.lbl_vhal_fail, String.valueOf(h.vhalFailures),
                h.vhalFailures == 0 ? COLOR_GOOD : COLOR_BAD);
    }

    private void setRow(TextView tv, int labelRes, String value, int color) {
        tv.setText(getString(labelRes) + ": " + value);
        tv.setTextColor(color);
    }
}
