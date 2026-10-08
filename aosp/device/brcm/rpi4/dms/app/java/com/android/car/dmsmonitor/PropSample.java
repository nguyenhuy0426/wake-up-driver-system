// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/PropSample.java
package com.android.car.dmsmonitor;

import android.car.hardware.CarPropertyValue;
import android.os.SystemClock;

/**
 * Một giá trị property kèm thời điểm nó được VHAL đóng dấu.
 *
 * Lý do phải có lớp này thay vì giữ thẳng CarPropertyValue: câu hỏi thật sự
 * của màn hình không phải "giá trị là gì" mà là "giá trị này còn đáng tin
 * không". dmsd đập lại DDAW mỗi 3 s và DMS_STATUS mỗi 1 s; hễ dmsd chết thì
 * KHÔNG có event nào báo — property store cứ giữ nguyên con số cuối cùng và
 * phát lại nó cho bất cứ ai gọi getProperty. Chỉ tuổi của dấu thời gian mới
 * phân biệt được "tài xế đang tỉnh táo" với "dmsd đã chết từ 10 phút trước".
 */
final class PropSample {

    private final Object mValue;
    private final long mTimestampNanos;
    private final boolean mAvailable;

    private PropSample(Object value, long timestampNanos, boolean available) {
        mValue = value;
        mTimestampNanos = timestampNanos;
        mAvailable = available;
    }

    /** @return null nếu VHAL trả về một CarPropertyValue rỗng. */
    static PropSample of(CarPropertyValue<?> cpv) {
        if (cpv == null) return null;
        return new PropSample(cpv.getValue(), cpv.getTimestamp(),
                cpv.getStatus() == CarPropertyValue.STATUS_AVAILABLE);
    }

    Object value() {
        return mValue;
    }

    /**
     * Event và poll về trên hai đường khác nhau nên có thể tới lệch thứ tự;
     * mẫu cũ hơn không được đè lên mẫu mới hơn và làm màn hình lùi lại.
     */
    static PropSample newer(PropSample current, PropSample candidate) {
        if (current == null) return candidate;
        return candidate.mTimestampNanos >= current.mTimestampNanos ? candidate : current;
    }

    /**
     * CarPropertyValue.getTimestamp() dùng cùng gốc thời gian với
     * SystemClock.elapsedRealtimeNanos() (VHAL đóng dấu bằng elapsedRealtime),
     * nên trừ trực tiếp là hợp lệ — dùng currentTimeMillis ở đây sẽ lệch bất
     * kỳ lúc nào NTP kéo đồng hồ tường.
     */
    long ageMillis() {
        final long age = (SystemClock.elapsedRealtimeNanos() - mTimestampNanos) / 1_000_000L;
        return age < 0 ? 0 : age;
    }

    /**
     * Dữ liệu chỉ dùng được khi VHAL khai AVAILABLE VÀ còn trong hạn. Thiếu
     * một trong hai thì màn hình phải nói KHÔNG BIẾT, không được vẽ giá trị cũ.
     */
    boolean isFresh() {
        return mAvailable && ageMillis() <= DmsProps.STALE_AFTER_MS;
    }

    int ageSeconds() {
        return (int) (ageMillis() / 1000L);
    }
}
