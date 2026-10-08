// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/VhalClient.java
package com.android.car.dmsmonitor;

import android.car.Car;
import android.car.hardware.CarPropertyValue;
import android.car.hardware.property.CarPropertyManager;
import android.content.Context;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.util.Log;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Đầu đọc VHAL dùng chung cho mọi màn hình.
 *
 * Tách ra khỏi Activity vì bây giờ có nhiều màn cùng cần dữ liệu DMS: bảng
 * điều khiển vẽ nó, trợ lý chat nhét nó vào ngữ cảnh, thanh điều hướng lấy nó
 * để nói daemon còn sống hay không.
 *
 * Nguyên tắc không đổi so với bản cũ: KHÔNG BAO GIỜ trả về một con số mà ta
 * không chứng minh được là còn mới. Property store giữ giá trị cuối cùng mãi
 * mãi kể cả khi dmsd đã chết, nên mọi thứ đi qua PropSample.isFresh().
 *
 * Vì sao phải POLL chứ không chỉ nghe event: FakeVehicleHardware::setValue
 * ghi với EventMode::ON_VALUE_CHANGE. Nhịp tim 3 s của dmsd ghi lại CÙNG giá
 * trị, nên store đóng dấu thời gian mới mà KHÔNG phát event nào. Chỉ nghe
 * event thì mẫu giữ dấu của lần ĐỔI cuối, và 6 s sau một trạng thái ổn định
 * (tài xế tỉnh táo, mặt đang bám tốt) màn hình lại báo "Chưa có dữ liệu" —
 * đúng triệu chứng đo được trên RPi4 ngày 8/10: VHAL mới 1 s, app báo cũ 57 s.
 */
final class VhalClient {

    private static final String TAG = "DmsVhal";

    /** Ai đó cần biết dữ liệu vừa đổi để vẽ lại ngay, không đợi nhịp đồng hồ. */
    interface Listener {
        void onVhalChanged();
    }

    private final Context mContext;
    private final Listener mListener;

    private Car mCar;
    private CarPropertyManager mPropertyManager;
    private boolean mCarReady;
    private boolean mPermissionDenied;

    private PropSample mState;
    private PropSample mWarning;
    private PropSample mStatus;

    private final Handler mMainHandler = new Handler(Looper.getMainLooper());
    private final AtomicBoolean mPollInFlight = new AtomicBoolean(false);
    private HandlerThread mPollThread;
    private Handler mPollHandler;

    private static final int[] POLLED_PROPS = {
        DmsProps.DROWSINESS_STATE, DmsProps.DROWSINESS_WARNING, DmsProps.DMS_STATUS,
    };

    private Car.CarServiceLifecycleListener mLifecycle;
    private CarPropertyManager.CarPropertyEventCallback mCallback;

    private void createCallbacks() {
        mLifecycle = new Car.CarServiceLifecycleListener() {
        @Override
        public void onLifecycleChanged(Car car, boolean ready) {
            if (ready) {
                onCarReady(car);
            } else {
                onCarGone();
            }
            notifyChanged();
        }
    };

        mCallback = new CarPropertyManager.CarPropertyEventCallback() {
        @Override
        public void onChangeEvent(CarPropertyValue value) {
            store(value);
            notifyChanged();
        }

        @Override
        public void onErrorEvent(int propertyId, int areaId) {
            Log.w(TAG, "property error: prop=" + propertyId + " area=" + areaId);
        }
    };

    }

    VhalClient(Context context, Listener listener) {
        mContext = context.getApplicationContext();
        mListener = listener;
    }

    // ------------------------------------------------------------ Vòng đời

    /**
     * Nối vào CarService, và chịu được việc không có CarService để nối.
     *
     * Bắt Throwable chứ không phải Exception là có chủ ý. Trên một thiết bị
     * không phải automotive — hoặc một bản dựng phát hành qua cửa hàng, nơi
     * thư viện chia sẻ android.car không được liên kết vào — chạm vào lớp Car
     * ném NoClassDefFoundError, một Error chứ không phải Exception. Bản dựng
     * đó vẫn phải mở được: bản đồ, sổ tay và trợ lý không cần VHAL, chỉ bảng
     * điều khiển là hiện "KHÔNG BIẾT". Để lỗi này lọt lên trên đồng nghĩa với
     * việc app tắt ngay khi khởi động, và không ai đọc được lý do.
     */
    void connect() {
        if (mCar != null) return;
        startPollThread();
        try {
            // Resolve optional android.car classes inside the guarded path.
            createCallbacks();
            mCar = Car.createCar(mContext, null, Car.CAR_WAIT_TIMEOUT_DO_NOT_WAIT, mLifecycle);
        } catch (Throwable t) {
            Log.e(TAG, "CarService unavailable on this device", t);
            mCar = null;
            onCarGone();
            notifyChanged();
        }
    }

    void disconnect() {
        unsubscribe();
        if (mCar != null) {
            mCar.disconnect();
            mCar = null;
        }
        onCarGone();
        stopPollThread();
    }

    // ---------------------------------------------------------------- Poll

    private void startPollThread() {
        if (mPollThread != null) return;
        mPollThread = new HandlerThread("DmsVhalPoll");
        mPollThread.start();
        mPollHandler = new Handler(mPollThread.getLooper());
    }

    private void stopPollThread() {
        if (mPollThread == null) return;
        mPollThread.quitSafely();
        mPollThread = null;
        mPollHandler = null;
    }

    /**
     * Đọc lại cả ba property, để lấy dấu thời gian mà nhịp tim của dmsd đã làm
     * mới trong store (xem chú thích lớp). getProperty là binder đồng bộ tới
     * CarService rồi VHAL, nên chạy ở luồng riêng; kết quả quay về luồng chính
     * — nơi duy nhất đọc/ghi các mẫu. Một lượt chưa xong thì lượt sau bỏ qua.
     */
    void poll() {
        final CarPropertyManager pm = mPropertyManager;
        final Handler h = mPollHandler;
        if (pm == null || h == null || !mPollInFlight.compareAndSet(false, true)) return;
        h.post(() -> {
            final CarPropertyValue<?>[] got = new CarPropertyValue<?>[POLLED_PROPS.length];
            for (int i = 0; i < POLLED_PROPS.length; i++) {
                got[i] = readQuietly(pm, POLLED_PROPS[i]);
            }
            mMainHandler.post(() -> {
                mPollInFlight.set(false);
                // CarService có thể đã chết/nối lại trong lúc đọc: mẫu của
                // một manager cũ không được hồi sinh trạng thái đã bị xoá.
                if (pm != mPropertyManager) return;
                for (CarPropertyValue<?> v : got) {
                    if (v != null) store(v);
                }
                notifyChanged();
            });
        });
    }

    private static CarPropertyValue<?> readQuietly(CarPropertyManager pm, int propId) {
        try {
            return pm.getProperty(propId, DmsProps.AREA_GLOBAL);
        } catch (RuntimeException e) {
            // Thiếu quyền/không hỗ trợ đã được subscribe() báo một lần; ở đây
            // lỗi đọc nghĩa là "không có mẫu mới", và isFresh() sẽ lo phần còn lại.
            return null;
        }
    }

    private void onCarReady(Car car) {
        mCarReady = true;
        mPropertyManager = (CarPropertyManager) car.getCarManager(Car.PROPERTY_SERVICE);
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
                mState = PropSample.newer(mState, s);
                break;
            case DmsProps.DROWSINESS_WARNING:
                mWarning = PropSample.newer(mWarning, s);
                break;
            case DmsProps.DMS_STATUS:
                mStatus = PropSample.newer(mStatus, s);
                break;
            default:
                break;
        }
    }

    private void notifyChanged() {
        if (mListener != null) mListener.onVhalChanged();
    }

    // ------------------------------------------------------------- Truy vấn

    boolean isCarReady() {
        return mCarReady;
    }

    boolean isPermissionDenied() {
        return mPermissionDenied;
    }

    PropSample state() {
        return mState;
    }

    PropSample warning() {
        return mWarning;
    }

    /** @return giá trị int còn hạn, hoặc null khi không có gì đáng tin. */
    Integer freshInt(PropSample s) {
        if (s == null || !s.isFresh()) return null;
        return (s.value() instanceof Integer) ? (Integer) s.value() : null;
    }

    /** @return null khi DMS_STATUS vắng mặt, quá hạn, hoặc sai bố cục. */
    HealthVector freshHealth() {
        if (mStatus == null || !mStatus.isFresh()) return null;
        return HealthVector.decode(mStatus.value());
    }

    /**
     * dmsd có đang thực sự chạy hay không, theo bằng chứng chứ không theo hy
     * vọng: một mẫu DMS_STATUS còn trong hạn tươi.
     */
    boolean isDaemonAlive() {
        return mStatus != null && mStatus.isFresh();
    }

    String unknownReason() {
        if (mPermissionDenied) return mContext.getString(R.string.no_permission);
        if (!mCarReady) return mContext.getString(R.string.car_unavailable);
        return mContext.getString(R.string.unknown);
    }
}
