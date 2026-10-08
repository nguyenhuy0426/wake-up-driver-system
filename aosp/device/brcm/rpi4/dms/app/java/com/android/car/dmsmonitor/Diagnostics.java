// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/Diagnostics.java
package com.android.car.dmsmonitor;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.io.IOException;
import java.net.InetAddress;
import java.net.UnknownHostException;
import java.util.Locale;

import javax.net.ssl.HttpsURLConnection;

import java.net.URL;

/**
 * Chẩn đoán kết nối, chạy nền, trả về từng dòng khi có kết quả.
 *
 * Lý do tồn tại: "API không dùng được" và "bản đồ không hiện" là hai triệu
 * chứng của cùng một nguyên nhân duy nhất trong phần lớn trường hợp — head unit
 * không có đường ra Internet. Nhưng cả hai màn hình đều chỉ nói được "lỗi
 * mạng", và trên một chiếc xe thì không có adb để soi. Lớp này biến câu đó
 * thành những câu trả lời cụ thể: có mạng chưa, phân giải được tên miền chưa,
 * với tới từng máy chủ bản đồ (ô bản đồ, tìm địa điểm, chỉ đường) chưa, và
 * máy chủ Anthropic trả về mã gì.
 *
 * Khoá API chỉ được dùng làm giá trị header. Nó không bao giờ đi vào Log, vào
 * chuỗi kết quả, hay vào bất cứ thứ gì hiện trên màn hình.
 */
final class Diagnostics {

    private static final String TAG = "DmsDiag";

    private static final String HOST_API = "api.anthropic.com";

    /**
     * Ba dịch vụ trang bản đồ dùng (assets/map.html): {nhãn, máy chủ, URL thử}.
     * Mỗi URL là yêu cầu rẻ nhất của dịch vụ đó — ô mức zoom 0, một kết quả
     * tìm kiếm, một lộ trình ngắn. Không có *.openstreetmap.org: một số mạng
     * phân giải tên miền đó về 127.0.0.1.
     */
    private static final String[][] MAP_SERVICES = {
        {"Ô bản đồ", "server.arcgisonline.com",
         "https://server.arcgisonline.com/ArcGIS/rest/services/World_Street_Map/MapServer/tile/0/0/0"},
        {"Tìm địa điểm", "photon.komoot.io",
         "https://photon.komoot.io/api/?q=Ha%20Noi&limit=1"},
        {"Chỉ đường", "router.project-osrm.org",
         "https://router.project-osrm.org/route/v1/driving/105.85,21.02;105.86,21.03?overview=false"},
    };

    private static final int CONNECT_MS = 8_000;
    private static final int READ_MS = 12_000;

    /** Kết quả từng bước. `ok` quyết định màu, `text` là câu người đọc thấy. */
    interface Listener {
        void onStep(boolean ok, String text);
        void onDone();
    }

    private final Handler mMain = new Handler(Looper.getMainLooper());
    private volatile boolean mRunning;

    boolean isRunning() {
        return mRunning;
    }

    /**
     * @param apiKey khoá Anthropic, có thể rỗng — khi rỗng vẫn thử tới máy chủ
     *               để phân biệt "thiếu khoá" với "không ra được Internet".
     */
    void run(Context context, String apiKey, Listener listener) {
        if (mRunning) return;
        mRunning = true;
        final String network = describeNetwork(context);
        new Thread(() -> {
            try {
                step(listener, network != null, network != null
                        ? "Mạng: " + network
                        : "Mạng: không có kết nối nào đang hoạt động");
                for (String[] svc : MAP_SERVICES) {
                    if (resolve(listener, svc[1])) probeService(listener, svc[0], svc[1], svc[2]);
                }
                if (resolve(listener, HOST_API)) probeApi(listener, apiKey);
            } catch (Throwable t) {
                Log.w(TAG, "diagnostics aborted", t);
                step(listener, false, "Kiểm tra dừng giữa chừng: " + t.getClass().getSimpleName());
            } finally {
                mRunning = false;
                mMain.post(listener::onDone);
            }
        }, "dms-diag").start();
    }

    private void step(Listener listener, boolean ok, String text) {
        mMain.post(() -> listener.onStep(ok, text));
    }

    // ------------------------------------------------------------ Từng bước

    /** @return mô tả đường truyền, hoặc null nếu không có đường nào ra được. */
    private String describeNetwork(Context context) {
        final ConnectivityManager cm =
                context.getSystemService(ConnectivityManager.class);
        if (cm == null) return null;
        final Network active = cm.getActiveNetwork();
        if (active == null) return null;
        final NetworkCapabilities caps = cm.getNetworkCapabilities(active);
        if (caps == null || !caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)) {
            return null;
        }
        final String kind;
        if (caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) {
            kind = "Wi-Fi";
        } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR)) {
            kind = "di động";
        } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) {
            kind = "Ethernet";
        } else {
            kind = "khác";
        }
        // VALIDATED = hệ thống đã tự thử ra Internet và thành công. Thiếu cờ
        // này thường là cổng đăng nhập Wi-Fi công cộng: có sóng, không có mạng.
        final boolean validated =
                caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
        return kind + (validated ? " (đã xác thực ra Internet)"
                                 : " (CHƯA xác thực được đường ra Internet)");
    }

    private boolean resolve(Listener listener, String host) {
        final long t0 = System.nanoTime();
        try {
            final InetAddress addr = InetAddress.getByName(host);
            if (addr.isLoopbackAddress() || addr.isAnyLocalAddress()) {
                step(listener, false, "DNS " + host + " → " + addr.getHostAddress()
                        + " (địa chỉ cục bộ; kiểm tra bộ lọc DNS hoặc cấu hình mạng)");
                return false;
            }
            step(listener, true, String.format(Locale.US,
                    "DNS %s → %s (%d ms)", host, addr.getHostAddress(), millis(t0)));
            return true;
        } catch (UnknownHostException e) {
            step(listener, false, "DNS " + host + " → không phân giải được");
            return false;
        }
    }

    private void probeService(Listener listener, String label, String host, String url) {
        final long t0 = System.nanoTime();
        try {
            final int code = probe(url);
            step(listener, code == 200, String.format(Locale.US,
                    "%s %s → HTTP %d (%d ms)", label, host, code, millis(t0)));
        } catch (IOException e) {
            step(listener, false, label + " " + host + " → " + e.getClass().getSimpleName());
        }
    }

    /**
     * Gửi một yêu cầu thật tới Anthropic, một token đầu ra, để đọc mã trả về.
     *
     * Không có khoá thì vẫn gửi: 401 chứng minh đường mạng thông và vấn đề nằm
     * ở khoá, còn timeout chứng minh điều ngược lại. Hai kết luận đó khác nhau
     * hoàn toàn và người dùng cần biết mình đang ở trường hợp nào.
     */
    private void probeApi(Listener listener, String apiKey) {
        final long t0 = System.nanoTime();
        try {
            final int code = pingApi(apiKey);
            final String meaning;
            switch (code) {
                case 200: meaning = "khoá hợp lệ, trợ lý dùng được"; break;
                case 401: meaning = apiKey == null || apiKey.isEmpty()
                        ? "chưa nhập khoá (mạng thì thông)"
                        : "khoá bị từ chối"; break;
                case 429: meaning = "vượt giới hạn tần suất"; break;
                case 400: meaning = "máy chủ nhận được yêu cầu"; break;
                default:  meaning = "mã ngoài dự kiến";
            }
            step(listener, code == 200, String.format(Locale.US,
                    "Anthropic %s → HTTP %d · %s (%d ms)",
                    HOST_API, code, meaning, millis(t0)));
        } catch (IOException e) {
            step(listener, false, "Anthropic " + HOST_API + " → "
                    + e.getClass().getSimpleName() + " (không tới được máy chủ)");
        }
    }

    // -------------------------------------------------------------- HTTP

    private int probe(String url) throws IOException {
        HttpsURLConnection c = null;
        try {
            c = (HttpsURLConnection) new URL(url).openConnection();
            c.setRequestMethod("GET");
            c.setConnectTimeout(CONNECT_MS);
            c.setReadTimeout(READ_MS);
            // Dịch vụ dữ liệu OSM từ chối User-Agent rỗng/mặc định; đặt tên thật
            // để lần thử này không bị nhầm là bot và trả về 403 gây hiểu lầm.
            c.setRequestProperty("User-Agent", "VigilDMS/2.0 (diagnostics)");
            return c.getResponseCode();
        } finally {
            if (c != null) c.disconnect();
        }
    }

    private int pingApi(String apiKey) throws IOException {
        HttpsURLConnection c = null;
        try {
            c = (HttpsURLConnection) new URL(ClaudeClient.ENDPOINT).openConnection();
            c.setRequestMethod("POST");
            c.setConnectTimeout(CONNECT_MS);
            c.setReadTimeout(READ_MS);
            c.setDoOutput(true);
            c.setRequestProperty("content-type", "application/json");
            c.setRequestProperty("anthropic-version", ClaudeClient.API_VERSION);
            if (apiKey != null && !apiKey.isEmpty()) {
                c.setRequestProperty("x-api-key", apiKey);
            }
            final byte[] body = ("{\"model\":\"" + ClaudeClient.MODEL
                    + "\",\"max_tokens\":1,"
                    + "\"messages\":[{\"role\":\"user\",\"content\":\"ping\"}]}")
                    .getBytes("UTF-8");
            c.getOutputStream().write(body);
            c.getOutputStream().flush();
            return c.getResponseCode();
        } finally {
            if (c != null) c.disconnect();
        }
    }

    private static long millis(long startNanos) {
        return (System.nanoTime() - startNanos) / 1_000_000L;
    }
}
