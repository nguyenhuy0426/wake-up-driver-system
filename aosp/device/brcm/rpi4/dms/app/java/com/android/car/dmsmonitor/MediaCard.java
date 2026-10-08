// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/MediaCard.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.drawable.GradientDrawable;
import android.media.MediaMetadata;
import android.media.session.MediaController;
import android.media.session.MediaSessionManager;
import android.media.session.PlaybackState;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.TextUtils;
import android.util.Log;
import android.view.View;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.ProgressBar;
import android.widget.TextView;
import java.util.List;

/**
 * Thẻ "đang phát" trên màn hình chính.
 *
 * Đọc phiên MediaSession của BẤT KỲ ứng dụng nào đang phát (Spotify, NewPipe,
 * Car Media…) thay vì tự làm trình phát: tài xế điều khiển nhạc từ đúng một
 * chỗ, dù nhạc đến từ đâu. getActiveSessions cần MEDIA_CONTENT_CONTROL —
 * quyền signature|privileged, mà app này ký bằng khoá platform nên có sẵn.
 *
 * Không đọc được (thiếu quyền trên một bản dựng khác) thì thẻ rơi về ba lối
 * tắt mở ứng dụng, không bao giờ là một thẻ trống câm lặng.
 */
final class MediaCard implements MediaSessionManager.OnActiveSessionsChangedListener {

    private static final String TAG = "DmsMedia";
    private static final long PROGRESS_TICK_MS = 1000L;

    private final Activity mActivity;
    private final Handler mHandler = new Handler(Looper.getMainLooper());

    private final ImageView mArt;
    private final ImageView mArtIcon;
    private final TextView mTitle;
    private final TextView mSubtitle;
    private final ProgressBar mProgress;
    private final View mControls;
    private final View mLaunchers;
    private final ImageButton mPlay;

    private MediaSessionManager mSessions;
    private MediaController mController;
    private boolean mStarted;

    private final MediaController.Callback mCallback = new MediaController.Callback() {
        @Override
        public void onPlaybackStateChanged(PlaybackState state) {
            // Phiên đang hiện vừa dừng: có thể một ứng dụng khác đang phát.
            if (!isPlaying(state)) pickController();
            render();
        }

        @Override
        public void onMetadataChanged(MediaMetadata metadata) {
            render();
        }

        @Override
        public void onSessionDestroyed() {
            pickController();
            render();
        }
    };

    private final Runnable mProgressTick = new Runnable() {
        @Override
        public void run() {
            renderProgress();
            mHandler.postDelayed(this, PROGRESS_TICK_MS);
        }
    };

    MediaCard(Activity activity, View root) {
        mActivity = activity;
        mArt = root.findViewById(R.id.media_art);
        mArtIcon = root.findViewById(R.id.media_art_icon);
        mTitle = root.findViewById(R.id.media_title);
        mSubtitle = root.findViewById(R.id.media_subtitle);
        mProgress = root.findViewById(R.id.media_progress);
        mControls = root.findViewById(R.id.media_controls);
        mLaunchers = root.findViewById(R.id.media_launchers);
        mPlay = root.findViewById(R.id.media_play);

        // Nút phát là thứ duy nhất trên thẻ được tô đặc: tay tìm thấy nó mà
        // mắt không cần rời đường quá một nhịp.
        final GradientDrawable playBg = new GradientDrawable();
        playBg.setShape(GradientDrawable.OVAL);
        playBg.setColor(activity.getColor(R.color.text_primary));
        mPlay.setBackground(playBg);

        mPlay.setOnClickListener(v -> togglePlay());
        root.findViewById(R.id.media_prev).setOnClickListener(v -> {
            if (mController != null) mController.getTransportControls().skipToPrevious();
        });
        root.findViewById(R.id.media_next).setOnClickListener(v -> {
            if (mController != null) mController.getTransportControls().skipToNext();
        });
        root.findViewById(R.id.media_open_spotify).setOnClickListener(
                v -> AppsScreen.openOrInstall(activity, AppsScreen.PKG_SPOTIFY));
        root.findViewById(R.id.media_open_youtube).setOnClickListener(
                v -> AppsScreen.openOrInstall(activity, AppsScreen.PKG_NEWPIPE));
        root.findViewById(R.id.media_open_music).setOnClickListener(
                v -> AppsScreen.openMusic(activity));
    }

    void start() {
        if (mStarted) return;
        mStarted = true;
        mSessions = mActivity.getSystemService(MediaSessionManager.class);
        try {
            mSessions.addOnActiveSessionsChangedListener(this, null, mHandler);
        } catch (SecurityException e) {
            Log.w(TAG, "no MEDIA_CONTENT_CONTROL; media card falls back to launchers", e);
            mSessions = null;
        }
        pickController();
        render();
        mHandler.post(mProgressTick);
    }

    void stop() {
        if (!mStarted) return;
        mStarted = false;
        mHandler.removeCallbacks(mProgressTick);
        if (mSessions != null) mSessions.removeOnActiveSessionsChangedListener(this);
        attach(null);
    }

    @Override
    public void onActiveSessionsChanged(List<MediaController> controllers) {
        pickController();
        render();
    }

    // ------------------------------------------------------ Chọn phiên

    /** Ưu tiên phiên đang phát; không có thì giữ phiên gần nhất để còn bấm phát lại. */
    private void pickController() {
        if (mSessions == null) {
            attach(null);
            return;
        }
        final List<MediaController> list;
        try {
            list = mSessions.getActiveSessions(null);
        } catch (SecurityException e) {
            attach(null);
            return;
        }
        for (MediaController c : list) {
            if (isPlaying(c.getPlaybackState())) {
                attach(c);
                return;
            }
        }
        // Không ai đang phát: GIỮ phiên đang hiện nếu nó còn sống. Bấm tạm dừng
        // Spotify mà thẻ nhảy sang một ứng dụng khác là mất luôn nút phát lại.
        if (mController != null) {
            for (MediaController c : list) {
                if (c.getSessionToken().equals(mController.getSessionToken())) return;
            }
        }
        attach(list.isEmpty() ? null : list.get(0));
    }

    private void attach(MediaController c) {
        if (mController != null && c != null
                && mController.getSessionToken().equals(c.getSessionToken())) {
            return;
        }
        if (mController != null) mController.unregisterCallback(mCallback);
        mController = c;
        if (c != null) c.registerCallback(mCallback, mHandler);
    }

    private static boolean isPlaying(PlaybackState s) {
        return s != null && (s.getState() == PlaybackState.STATE_PLAYING
                || s.getState() == PlaybackState.STATE_BUFFERING);
    }

    private void togglePlay() {
        if (mController == null) return;
        if (isPlaying(mController.getPlaybackState())) {
            mController.getTransportControls().pause();
        } else {
            mController.getTransportControls().play();
        }
    }

    // ------------------------------------------------------------- Vẽ

    private void render() {
        final MediaMetadata md = mController != null ? mController.getMetadata() : null;
        final String title = md != null ? firstText(md,
                MediaMetadata.METADATA_KEY_DISPLAY_TITLE, MediaMetadata.METADATA_KEY_TITLE) : null;
        if (mController == null || TextUtils.isEmpty(title)) {
            renderIdle();
            return;
        }
        mTitle.setText(title);
        final String artist = firstText(md, MediaMetadata.METADATA_KEY_DISPLAY_SUBTITLE,
                MediaMetadata.METADATA_KEY_ARTIST, MediaMetadata.METADATA_KEY_ALBUM);
        final String app = appLabel(mController.getPackageName());
        mSubtitle.setText(TextUtils.isEmpty(artist) ? app : artist + " · " + app);

        final Bitmap art = firstBitmap(md);
        mArt.setImageBitmap(art);
        mArt.setVisibility(art != null ? View.VISIBLE : View.GONE);
        mArtIcon.setVisibility(art != null ? View.GONE : View.VISIBLE);

        final boolean playing = isPlaying(mController.getPlaybackState());
        mPlay.setImageResource(playing ? R.drawable.ic_pause : R.drawable.ic_play);
        mPlay.setContentDescription(mActivity.getString(
                playing ? R.string.media_pause : R.string.media_play));
        mControls.setVisibility(View.VISIBLE);
        mLaunchers.setVisibility(View.GONE);
        renderProgress();
    }

    private void renderIdle() {
        mTitle.setText(R.string.media_idle_title);
        mSubtitle.setText(mSessions == null && mStarted
                ? R.string.media_no_access : R.string.media_idle_subtitle);
        mArt.setVisibility(View.GONE);
        mArtIcon.setVisibility(View.VISIBLE);
        mProgress.setVisibility(View.INVISIBLE);
        mControls.setVisibility(View.GONE);
        mLaunchers.setVisibility(View.VISIBLE);
    }

    /** Vị trí ngoại suy từ lần cập nhật cuối — ứng dụng nhạc không báo mỗi giây. */
    private void renderProgress() {
        if (mController == null) return;
        final MediaMetadata md = mController.getMetadata();
        final PlaybackState st = mController.getPlaybackState();
        final long duration = md != null ? md.getLong(MediaMetadata.METADATA_KEY_DURATION) : 0;
        if (st == null || duration <= 0 || st.getPosition() < 0) {
            mProgress.setVisibility(View.INVISIBLE);
            return;
        }
        long pos = st.getPosition();
        if (st.getState() == PlaybackState.STATE_PLAYING) {
            pos += (long) ((SystemClock.elapsedRealtime() - st.getLastPositionUpdateTime())
                    * st.getPlaybackSpeed());
        }
        mProgress.setVisibility(View.VISIBLE);
        mProgress.setProgress((int) Math.max(0, Math.min(1000, pos * 1000 / duration)));
    }

    private static String firstText(MediaMetadata md, String... keys) {
        if (md == null) return null;
        for (String k : keys) {
            final CharSequence v = md.getText(k);
            if (!TextUtils.isEmpty(v)) return v.toString();
        }
        return null;
    }

    private static Bitmap firstBitmap(MediaMetadata md) {
        if (md == null) return null;
        for (String k : new String[] {MediaMetadata.METADATA_KEY_ALBUM_ART,
                MediaMetadata.METADATA_KEY_ART, MediaMetadata.METADATA_KEY_DISPLAY_ICON}) {
            final Bitmap b = md.getBitmap(k);
            if (b != null) return b;
        }
        return null;
    }

    private String appLabel(String pkg) {
        final PackageManager pm = mActivity.getPackageManager();
        try {
            return String.valueOf(pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)));
        } catch (PackageManager.NameNotFoundException e) {
            return pkg;
        }
    }
}
