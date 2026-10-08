// aosp/device/brcm/rpi4/dms/app/tests/DriverStatusTest.java
//
// Chạy: aosp/device/brcm/rpi4/dms/app/tests/run-java-tests.sh
//
// DriverStatus là chỗ duy nhất biến số KSS/ErrorState thô thành câu nói với
// tài xế. Nó không đụng android.*, nên test chạy bằng JVM thường.
package com.android.car.dmsmonitor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class DriverStatusTest {

    private static final int CAMERA = 1, INFERENCE = 2, CAN = 4, CALIBRATED = 8;

    private static HealthVector health(int flags) {
        return HealthVector.decode(new int[] {flags, 5, 150, 1000, 0, 0});
    }

    private static final HealthVector ALL_OK = health(CAMERA | INFERENCE | CAN | CALIBRATED);

    @Test
    public void daemonNotRunningIsUnknownWithoutAScore() {
        final DriverStatus s = DriverStatus.of(false, 2, ALL_OK);
        assertEquals(DriverStatus.Level.UNKNOWN, s.level);
        assertEquals(-1, s.alertness);
        assertEquals("Hệ thống giám sát chưa chạy", s.title);
    }

    @Test
    public void aliveButNoStateYetIsStarting() {
        final DriverStatus s = DriverStatus.of(true, null, ALL_OK);
        assertEquals(DriverStatus.Level.UNKNOWN, s.level);
        assertEquals("Đang khởi động", s.title);
    }

    @Test
    public void normalStateIsAlertWithHighScore() {
        final DriverStatus s = DriverStatus.of(true, 2, ALL_OK);
        assertEquals(DriverStatus.Level.GOOD, s.level);
        assertEquals("Bạn đang tỉnh táo", s.title);
        assertEquals(88, s.alertness);
    }

    @Test
    public void attentionAsksToWatchTheRoad() {
        final DriverStatus s = DriverStatus.of(true, 5, ALL_OK);
        assertEquals(DriverStatus.Level.CAUTION, s.level);
        assertEquals("Hãy chú ý quan sát", s.title);
        assertEquals(50, s.alertness);
    }

    @Test
    public void sleepyIsAnAlarm() {
        final DriverStatus s = DriverStatus.of(true, 7, ALL_OK);
        assertEquals(DriverStatus.Level.ALERT, s.level);
        assertEquals("Bạn đang buồn ngủ", s.title);
    }

    @Test
    public void criticalSaysStopNow() {
        final DriverStatus s = DriverStatus.of(true, 9, ALL_OK);
        assertEquals(DriverStatus.Level.ALERT, s.level);
        assertEquals("Nguy hiểm: bạn đang ngủ gật", s.title);
        assertEquals(0, s.alertness);
    }

    @Test
    public void poorVisibilityTalksAboutTheFaceNotTheSensor() {
        final DriverStatus s = DriverStatus.of(true, DmsProps.ERR_POOR_VISIBILITY, ALL_OK);
        assertEquals(DriverStatus.Level.UNKNOWN, s.level);
        assertEquals("Không nhìn thấy khuôn mặt", s.title);
        assertEquals(-1, s.alertness);
    }

    @Test
    public void uncalibratedOtherErrorIsTheLearningPhase() {
        final DriverStatus s = DriverStatus.of(true, DmsProps.ERR_OTHER,
                health(CAMERA | INFERENCE | CAN));
        assertEquals(DriverStatus.Level.LEARNING, s.level);
        assertEquals("Đang làm quen với bạn", s.title);
    }

    @Test
    public void calibratedOtherErrorIsAPlainUnknown() {
        final DriverStatus s = DriverStatus.of(true, DmsProps.ERR_OTHER, ALL_OK);
        assertEquals(DriverStatus.Level.UNKNOWN, s.level);
        assertEquals("Chưa đánh giá được", s.title);
    }

    @Test
    public void disabledSaysSo() {
        assertEquals("Giám sát đang tắt",
                DriverStatus.of(true, DmsProps.ERR_DISABLED, ALL_OK).title);
    }

    @Test
    public void outOfRangeValueIsUnknownNotGood() {
        final DriverStatus s = DriverStatus.of(true, 42, ALL_OK);
        assertEquals(DriverStatus.Level.UNKNOWN, s.level);
        assertEquals(-1, s.alertness);
    }

    @Test
    public void noWordingLeaksJargon() {
        final Integer[] values = {null, -5, -2, -1, 1, 2, 3, 4, 5, 6, 7, 8, 9, 42};
        for (Integer v : values) {
            for (HealthVector h : new HealthVector[] {null, ALL_OK, health(0)}) {
                final DriverStatus s = DriverStatus.of(true, v, h);
                final String text = s.title + " " + s.detail;
                for (String jargon : new String[] {"KSS", "PERCLOS", "VHAL", "dmsd", "CAN"}) {
                    assertFalse(v + " leaks " + jargon + ": " + text, text.contains(jargon));
                }
            }
        }
    }

    @Test
    public void cameraChipIsPlainLanguage() {
        assertEquals("Camera hoạt động", DriverStatus.cameraLabel(ALL_OK));
        assertEquals("Camera mất hình", DriverStatus.cameraLabel(health(INFERENCE)));
        assertEquals("Camera chưa rõ", DriverStatus.cameraLabel(null));
    }

    @Test
    public void alarmChipDescribesTheBuzzerLink() {
        // Chip trên thẻ tài xế chỉ rộng ~190dp: nhãn phải vừa mà không bị cắt.
        assertEquals("Còi sẵn sàng", DriverStatus.alarmLabel(ALL_OK));
        assertEquals("Còi chưa kết nối", DriverStatus.alarmLabel(health(CAMERA)));
        assertEquals("Còi chưa rõ", DriverStatus.alarmLabel(null));
        for (HealthVector h : new HealthVector[] {null, ALL_OK, health(0)}) {
            assertTrue(DriverStatus.alarmLabel(h).length() <= 18);
            assertTrue(DriverStatus.cameraLabel(h).length() <= 18);
        }
    }
}
