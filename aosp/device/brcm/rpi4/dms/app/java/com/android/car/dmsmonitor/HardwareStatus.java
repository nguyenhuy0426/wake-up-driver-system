package com.android.car.dmsmonitor;

import android.content.Context;
import android.content.pm.PackageManager;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraManager;

/**
 * Một dòng ngắn cho camera và một cho Bluetooth, bằng lời của người dùng.
 *
 * Chỉ là kiểm kê: camera "đã kết nối" nghĩa là Android nhìn thấy thiết bị,
 * KHÔNG chứng minh có hình — bằng chứng có hình nằm ở tab Tài xế.
 */
final class HardwareStatus {
    private HardwareStatus() { }

    static String describe(Context context) {
        return camera(context) + "\n" + bluetooth(context);
    }

    private static String camera(Context context) {
        final CameraManager manager = context.getSystemService(CameraManager.class);
        try {
            final String[] ids = manager == null ? new String[0] : manager.getCameraIdList();
            return ids.length == 0
                    ? "Camera: chưa thấy — kiểm tra cáp camera"
                    : "Camera: đã kết nối";
        } catch (CameraAccessException | SecurityException e) {
            return "Camera: không đọc được";
        }
    }

    private static String bluetooth(Context context) {
        if (!context.getPackageManager().hasSystemFeature(PackageManager.FEATURE_BLUETOOTH)) {
            return "Bluetooth: xe không hỗ trợ";
        }
        try {
            final BluetoothManager bt = context.getSystemService(BluetoothManager.class);
            final BluetoothAdapter adapter = bt == null ? null : bt.getAdapter();
            if (adapter == null) return "Bluetooth: không có bộ thu";
            if (!adapter.isEnabled()) return "Bluetooth: đang tắt";
            final int bonded = adapter.getBondedDevices().size();
            return bonded == 0 ? "Bluetooth: bật, chưa ghép điện thoại nào"
                    : "Bluetooth: bật, đã ghép " + bonded + " thiết bị";
        } catch (SecurityException e) {
            return "Bluetooth: mở mục Bluetooth để xem điện thoại đã ghép";
        }
    }
}
