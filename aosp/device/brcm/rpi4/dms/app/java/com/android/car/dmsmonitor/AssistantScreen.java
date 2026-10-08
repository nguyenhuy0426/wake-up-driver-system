// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/AssistantScreen.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.net.ConnectivityManager;
import android.net.NetworkCapabilities;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

/**
 * Trợ lý hỗ trợ, chạy trên API trực tuyến.
 *
 * Người dùng đã chọn phương án "chỉ trực tuyến", nên màn hình này nói thẳng
 * khi mất mạng thay vì giả vờ đang nghĩ. Trạng thái DMS hiện tại được nhét vào
 * system prompt để trợ lý trả lời được "tại sao đèn CAN đang đỏ" mà không bắt
 * tài xế đọc số cho nó nghe.
 */
final class AssistantScreen implements Screen {

    private final Activity mActivity;
    private final Prefs mPrefs;
    private final View mRoot;

    private final TextView mBanner;
    private final ScrollView mScroll;
    private final LinearLayout mList;
    private final EditText mInput;
    private final Button mSend;

    private final ClaudeClient mClient = new ClaudeClient();
    private final List<ChatTurn> mHistory = new ArrayList<>();

    /** Bóng chat của lượt đang chảy về; null khi không có yêu cầu nào chạy. */
    private TextView mStreamingView;
    private ChatTurn mStreamingTurn;

    /** Ảnh chụp trạng thái DMS mới nhất, để dựng system prompt. */
    private String mDmsContext = "";

    AssistantScreen(Activity activity, ViewGroup parent, Prefs prefs) {
        mActivity = activity;
        mPrefs = prefs;
        mRoot = LayoutInflater.from(activity)
                .inflate(R.layout.screen_assistant, parent, false);

        mBanner = mRoot.findViewById(R.id.chat_banner);
        mScroll = mRoot.findViewById(R.id.chat_scroll);
        mList = mRoot.findViewById(R.id.chat_list);
        mInput = mRoot.findViewById(R.id.chat_input);
        mSend = mRoot.findViewById(R.id.chat_send);

        mSend.setOnClickListener(v -> onSendPressed());
        mRoot.findViewById(R.id.chat_clear).setOnClickListener(v -> clear());

        addBubble(false, mActivity.getString(R.string.chat_welcome));
    }

    @Override
    public View view() {
        return mRoot;
    }

    @Override
    public void onShow() {
        updateBanner();
    }

    @Override
    public void onDestroy() {
        mClient.cancel();
    }

    @Override
    public void onDmsUpdate(VhalClient client) {
        mDmsContext = describe(client);
    }

    // ------------------------------------------------------------- Ngữ cảnh

    /**
     * Mô tả trạng thái hiện tại bằng chữ. Chỉ đưa vào những gì còn hạn — bơm
     * số cũ vào prompt là cách chắc chắn để trợ lý trấn an tài xế bằng dữ liệu
     * của mười phút trước.
     */
    private String describe(VhalClient client) {
        final StringBuilder sb = new StringBuilder();
        final Integer state = client.freshInt(client.state());
        sb.append("Mức buồn ngủ (KSS): ")
          .append(state == null ? "không rõ" : DmsProps.stateLabel(state))
          .append('\n');
        final Integer warn = client.freshInt(client.warning());
        sb.append("Cảnh báo: ")
          .append(warn == null ? "không rõ" : DmsProps.warningLabel(warn))
          .append('\n');
        final HealthVector h = client.freshHealth();
        if (h == null) {
            sb.append("Sức khoẻ hệ thống: không có dữ liệu còn hạn (dmsd có thể chưa chạy).");
        } else {
            sb.append("Camera: ").append(h.cameraOk ? "OK" : "HỎNG").append('\n')
              .append("Suy luận: ").append(h.inferenceOk ? "OK" : "HỎNG").append('\n')
              .append("CAN: ").append(h.canOk ? "OK" : "MẤT KẾT NỐI").append('\n')
              .append("Hiệu chuẩn: ").append(h.calibrated ? "xong" : "đang hiệu chuẩn").append('\n')
              .append("PERCLOS: ")
              .append(h.hasPerclos() ? h.perclosPct + "%" : "chưa đo được").append('\n')
              .append("FPS: ").append(h.fpsText()).append('\n')
              .append("Khung đã xử lý: ").append(h.frames).append('\n')
              .append("Lỗi gửi CAN: ").append(h.sendFailures).append('\n')
              .append("Lỗi ghi VHAL: ").append(h.vhalFailures);
        }
        return sb.toString();
    }

    private String systemPrompt() {
        return "Bạn là trợ lý tích hợp trong hệ thống giám sát tài xế (DMS) chạy "
                + "trên Raspberry Pi 4 với AOSP Automotive. Hệ thống dùng camera "
                + "trong cabin để tính PERCLOS và mức buồn ngủ KSS 1-9, rồi gửi "
                + "cảnh báo qua CAN 500 kbit/s tới bo ESP32-C3 điều khiển còi và đèn.\n"
                + "Tiến trình giám sát tên dmsd, chạy như system daemon và độc lập "
                + "với giao diện: đóng app không làm camera ngừng, chỉ tắt nguồn xe mới ngừng.\n\n"
                + "Trả lời ngắn gọn bằng tiếng Việt, tối đa vài câu, vì người đọc "
                + "đang ngồi sau vô lăng. Không bịa số. Nếu dữ liệu là 'không rõ' "
                + "thì nói thẳng là chưa có dữ liệu.\n\n"
                + "Trạng thái hệ thống lúc này:\n" + mDmsContext;
    }

    // --------------------------------------------------------------- Gửi

    private void onSendPressed() {
        if (mClient.isBusy()) {
            mClient.cancel();
            finishStreaming();
            return;
        }
        final String text = mInput.getText().toString().trim();
        if (text.isEmpty()) return;
        if (text.length() > ClaudeClient.MAX_INPUT_CHARS) {
            banner(mActivity.getString(R.string.chat_error, "câu hỏi quá dài"));
            return;
        }
        if (!mPrefs.hasApiKey()) {
            banner(mActivity.getString(R.string.chat_need_key));
            return;
        }
        if (!isOnline()) {
            banner(mActivity.getString(R.string.chat_offline));
            return;
        }

        mBanner.setVisibility(View.GONE);
        mInput.setText("");
        final ChatTurn userTurn = new ChatTurn(ChatTurn.ROLE_USER, text);
        mHistory.add(userTurn);
        addBubble(true, text);

        mStreamingTurn = new ChatTurn(ChatTurn.ROLE_ASSISTANT, "");
        mStreamingView = addBubble(false, mActivity.getString(R.string.chat_thinking));
        mSend.setText(R.string.chat_stop);

        mClient.send(mPrefs.apiKey(), systemPrompt(), mHistory, new ClaudeClient.Callback() {
            @Override
            public void onDelta(String chunk) {
                if (mStreamingTurn == null) return;
                mStreamingTurn.append(chunk);
                mStreamingView.setText(mStreamingTurn.text());
                scrollToBottom();
            }

            @Override
            public void onDone() {
                if (mStreamingTurn != null && !mStreamingTurn.isEmpty()) {
                    mHistory.add(mStreamingTurn);
                }
                finishStreaming();
            }

            @Override
            public void onError(String message) {
                banner(mActivity.getString(R.string.chat_error, humanise(message)));
                if (mStreamingView != null && mStreamingTurn != null
                        && mStreamingTurn.isEmpty()) {
                    mList.removeView((View) mStreamingView.getParent());
                }
                // Bỏ luôn câu hỏi vừa hỏng khỏi lịch sử. Giữ nó lại thì lần
                // gửi sau sẽ có hai lượt user liền nhau — bóng chat vẫn nằm
                // trên màn hình để người dùng đọc lại và hỏi lại.
                if (!mHistory.isEmpty()
                        && mHistory.get(mHistory.size() - 1).isUser()) {
                    mHistory.remove(mHistory.size() - 1);
                }
                finishStreaming();
            }
        });
    }

    private String humanise(String code) {
        switch (code) {
            case "MISSING_KEY":
                return mActivity.getString(R.string.chat_need_key);
            case "BAD_KEY":
                return "khoá API bị từ chối";
            case "RATE_LIMIT":
                return "vượt giới hạn tần suất, thử lại sau";
            case "NETWORK":
                return mActivity.getString(R.string.chat_offline);
            case "BAD_REQUEST":
                return "không dựng được yêu cầu";
            default:
                return code;
        }
    }

    private void finishStreaming() {
        mStreamingTurn = null;
        mStreamingView = null;
        mSend.setText(R.string.chat_send);
    }

    private void clear() {
        mClient.cancel();
        finishStreaming();
        mHistory.clear();
        mList.removeAllViews();
        addBubble(false, mActivity.getString(R.string.chat_welcome));
        mBanner.setVisibility(View.GONE);
    }

    // ---------------------------------------------------------------- Bóng

    private TextView addBubble(boolean user, String text) {
        final View item = LayoutInflater.from(mActivity)
                .inflate(R.layout.item_chat, mList, false);
        final TextView who = item.findViewById(R.id.bubble_who);
        final TextView body = item.findViewById(R.id.bubble_text);
        who.setText(mActivity.getString(
                user ? R.string.chat_you : R.string.product_name));
        body.setText(text);
        body.setBackgroundResource(
                user ? R.drawable.bg_bubble_user : R.drawable.bg_bubble_bot);
        final LinearLayout.LayoutParams lp =
                (LinearLayout.LayoutParams) body.getLayoutParams();
        lp.gravity = user ? android.view.Gravity.END : android.view.Gravity.START;
        body.setLayoutParams(lp);
        ((LinearLayout) item).setGravity(user
                ? android.view.Gravity.END : android.view.Gravity.START);
        mList.addView(item);
        scrollToBottom();
        return body;
    }

    private void scrollToBottom() {
        mScroll.post(() -> mScroll.fullScroll(View.FOCUS_DOWN));
    }

    private void banner(String message) {
        mBanner.setText(message);
        mBanner.setVisibility(View.VISIBLE);
    }

    private void updateBanner() {
        if (!mPrefs.hasApiKey()) {
            banner(mActivity.getString(R.string.chat_need_key));
        } else if (!isOnline()) {
            banner(mActivity.getString(R.string.chat_offline));
        } else {
            mBanner.setVisibility(View.GONE);
        }
    }

    private boolean isOnline() {
        final ConnectivityManager cm =
                mActivity.getSystemService(ConnectivityManager.class);
        if (cm == null) return false;
        final NetworkCapabilities caps = cm.getNetworkCapabilities(cm.getActiveNetwork());
        return caps != null
                && caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET);
    }
}
