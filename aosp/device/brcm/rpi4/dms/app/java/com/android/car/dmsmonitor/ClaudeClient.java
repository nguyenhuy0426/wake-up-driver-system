// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/ClaudeClient.java
package com.android.car.dmsmonitor;

import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

import javax.net.ssl.HttpsURLConnection;

/**
 * Gọi Messages API của Anthropic bằng HTTPS trần.
 *
 * Không dùng SDK Java chính thức: nó cần OkHttp + Jackson qua Gradle/Maven,
 * mà một android_app biên dịch bằng Soong trong cây AOSP thì không có đường
 * nào kéo chúng vào. HttpsURLConnection + org.json là hai thứ platform đã có
 * sẵn, nên đó là đường đi.
 *
 * Khoá API KHÔNG BAO GIỜ nằm trong mã nguồn: nó do người dùng nhập ở màn Cài
 * đặt và nằm trong SharedPreferences riêng của app. Nó cũng không bao giờ
 * được ghi ra log — kể cả log lỗi.
 */
final class ClaudeClient {

    private static final String TAG = "DmsClaude";

    static final String ENDPOINT = "https://api.anthropic.com/v1/messages";
    static final String MODEL = "claude-opus-5";
    static final String API_VERSION = "2023-06-01";

    private static final int MAX_TOKENS = 2048;
    private static final int CONNECT_TIMEOUT_MS = 15_000;
    private static final int READ_TIMEOUT_MS = 90_000;

    /** Chặn trên cho một câu hỏi. Người ta không gõ tiểu thuyết trên head unit. */
    static final int MAX_INPUT_CHARS = 4000;

    interface Callback {
        /** Một mẩu text vừa về. Gọi trên luồng chính. */
        void onDelta(String text);
        /** Trả lời xong. Gọi trên luồng chính. */
        void onDone();
        /** Hỏng — message đã sẵn sàng để hiện cho người dùng. Luồng chính. */
        void onError(String message);
    }

    private final Handler mMain = new Handler(Looper.getMainLooper());
    private Thread mWorker;
    /** The request in flight. Each request owns its cancel flag and socket. */
    private volatile Request mCurrent;

    /**
     * One request's lifetime. A shared flag let a new send() reset the flag
     * of a request that was still streaming, so its late deltas landed in
     * the next conversation; and cancel() never closed the socket, so a
     * blocked read held the worker until the 90 s read timeout.
     */
    private static final class Request {
        final AtomicBoolean cancelled = new AtomicBoolean(false);
        volatile HttpURLConnection conn;
    }

    boolean isBusy() {
        return mWorker != null && mWorker.isAlive();
    }

    void cancel() {
        final Request r = mCurrent;
        if (r != null) {
            r.cancelled.set(true);
            final HttpURLConnection c = r.conn;
            // disconnect() closes the socket and unblocks the reader; it may
            // touch the network, so never call it on the main thread.
            if (c != null) new Thread(c::disconnect, "claude-cancel").start();
        }
        final Thread t = mWorker;
        if (t != null) t.interrupt();
    }

    /**
     * @param apiKey khoá người dùng nhập; rỗng là lỗi cấu hình, không phải lỗi mạng
     * @param system ngữ cảnh hệ thống (kèm trạng thái DMS hiện tại)
     * @param history toàn bộ hội thoại, lượt cuối cùng phải là của người dùng
     */
    void send(String apiKey, String system, List<ChatTurn> history, Callback cb) {
        if (apiKey == null || apiKey.isEmpty()) {
            cb.onError("MISSING_KEY");
            return;
        }
        final String body;
        try {
            body = buildBody(system, history);
        } catch (JSONException e) {
            Log.e(TAG, "cannot build request body", e);
            cb.onError("BAD_REQUEST");
            return;
        }

        cancel();   // at most one request in flight
        final Request req = new Request();
        mCurrent = req;
        mWorker = new Thread(() -> runRequest(req, apiKey, body, cb), "claude-stream");
        mWorker.start();
    }

    private String buildBody(String system, List<ChatTurn> history) throws JSONException {
        final JSONArray messages = new JSONArray();
        for (ChatTurn turn : history) {
            if (turn.isEmpty()) continue;
            messages.put(new JSONObject()
                    .put("role", turn.role)
                    .put("content", turn.text()));
        }
        final JSONObject root = new JSONObject()
                .put("model", MODEL)
                .put("max_tokens", MAX_TOKENS)
                .put("stream", true)
                .put("messages", messages);
        if (system != null && !system.isEmpty()) {
            root.put("system", system);
        }
        return root.toString();
    }

    // -------------------------------------------------------------- Luồng nền

    private void runRequest(Request req, String apiKey, String body, Callback cb) {
        HttpURLConnection conn = null;
        try {
            conn = (HttpsURLConnection) new URL(ENDPOINT).openConnection();
            req.conn = conn;
            if (req.cancelled.get()) return;
            conn.setRequestMethod("POST");
            conn.setConnectTimeout(CONNECT_TIMEOUT_MS);
            conn.setReadTimeout(READ_TIMEOUT_MS);
            conn.setDoOutput(true);
            conn.setRequestProperty("Content-Type", "application/json");
            conn.setRequestProperty("x-api-key", apiKey);
            conn.setRequestProperty("anthropic-version", API_VERSION);
            conn.setRequestProperty("Accept", "text/event-stream");

            try (OutputStream out = conn.getOutputStream()) {
                out.write(body.getBytes(StandardCharsets.UTF_8));
            }

            final int code = conn.getResponseCode();
            if (code != 200) {
                post(req, cb, readError(conn, code));
                return;
            }
            streamBody(req, conn.getInputStream(), cb);
        } catch (IOException e) {
            // Không log e.getMessage() kèm header — nhưng exception của
            // HttpsURLConnection không mang khoá, nên chỉ log kiểu lỗi.
            Log.w(TAG, "request failed: " + e.getClass().getSimpleName());
            post(req, cb, "NETWORK");
        } catch (RuntimeException e) {
            Log.e(TAG, "unexpected failure", e);
            post(req, cb, "NETWORK");
        } finally {
            if (conn != null) conn.disconnect();
        }
    }

    private String readError(HttpURLConnection conn, int code) {
        String detail = null;
        final InputStream err = conn.getErrorStream();
        if (err != null) {
            try (BufferedReader r = new BufferedReader(
                    new InputStreamReader(err, StandardCharsets.UTF_8))) {
                final StringBuilder sb = new StringBuilder();
                String line;
                while ((line = r.readLine()) != null) sb.append(line);
                final JSONObject o = new JSONObject(sb.toString());
                detail = o.getJSONObject("error").optString("message", null);
            } catch (IOException | JSONException e) {
                detail = null;
            }
        }
        if (code == 401 || code == 403) return "BAD_KEY";
        if (code == 429) return "RATE_LIMIT";
        return "HTTP " + code + (detail != null ? ": " + detail : "");
    }

    private void streamBody(Request req, InputStream in, Callback cb) throws IOException {
        try (BufferedReader reader = new BufferedReader(
                new InputStreamReader(in, StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                if (req.cancelled.get()) return;
                if (!line.startsWith("data:")) continue;
                final String payload = line.substring(5).trim();
                if (payload.isEmpty()) continue;
                handleEvent(req, payload, cb);
            }
        }
        deliver(req, cb::onDone);
    }

    private void handleEvent(Request req, String payload, Callback cb) {
        try {
            final JSONObject event = new JSONObject(payload);
            final String type = event.optString("type", "");
            if ("content_block_delta".equals(type)) {
                final JSONObject delta = event.optJSONObject("delta");
                if (delta != null && "text_delta".equals(delta.optString("type"))) {
                    final String text = delta.optString("text", "");
                    if (!text.isEmpty()) deliver(req, () -> cb.onDelta(text));
                }
            } else if ("error".equals(type)) {
                final JSONObject err = event.optJSONObject("error");
                final String msg = err != null
                        ? err.optString("message", "stream error") : "stream error";
                post(req, cb, msg);
            }
        } catch (JSONException e) {
            // Một sự kiện méo không phải lý do để bỏ cả câu trả lời.
            Log.w(TAG, "skipping malformed SSE event");
        }
    }

    private void post(Request req, Callback cb, String message) {
        deliver(req, () -> cb.onError(message));
    }

    /** Runs on the main thread unless the request was cancelled meanwhile. */
    private void deliver(Request req, Runnable r) {
        mMain.post(() -> {
            if (!req.cancelled.get()) r.run();
        });
    }
}
