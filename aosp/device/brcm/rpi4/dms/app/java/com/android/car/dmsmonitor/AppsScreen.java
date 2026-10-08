// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/AppsScreen.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.util.Log;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Trình mở ứng dụng kiểu head unit: một hàng ứng dụng thường dùng có vị trí
 * cố định, rồi mọi ứng dụng còn lại xếp theo tên.
 *
 * Cây AOSP này không có Google Play, nên ứng dụng chưa cài (Spotify chẳng hạn)
 * vẫn có ô của nó — chạm vào thì mở trang ứng dụng trong Aurora Store, một
 * cửa hàng đọc từ Google Play mà người dùng tự đăng nhập. Ứng dụng KHÔNG tự
 * tải hay cài thứ gì: quyết định cài luôn nằm trong tay người dùng.
 */
final class AppsScreen implements Screen {

    private static final String TAG = "DmsApps";

    static final String PKG_SPOTIFY = "com.spotify.music";
    static final String PKG_NEWPIPE = "org.schabi.newpipe";
    static final String PKG_AURORA = "com.aurora.store";
    private static final String PKG_DIALER = "com.android.car.dialer";
    private static final String PKG_MESSENGER = "com.android.car.messenger";
    private static final String PKG_CAR_SETTINGS = "com.android.car.settings";

    private static final int FEATURED_COLUMNS = 4;
    private static final int ALL_COLUMNS = 6;

    /**
     * Gói dành cho nhà phát triển và kiểm thử của cây AOSP. Chúng có biểu
     * tượng trên launcher nhưng không phải thứ người lái cần thấy — một ô tên
     * "KitchenSink" giữa Spotify và Điện thoại là đúng loại nhiễu làm giao diện
     * trông như bản dựng thử.
     */
    private static final String[] HIDDEN_PREFIXES = {
        "com.google.android.car.",
        "com.android.car.bugreport",
        "com.android.car.cartelemetryapp",
        "org.chromium.webview_shell",
        "com.android.quicksearchbox",
    };

    /** Thao tác cần vỏ ứng dụng thực hiện (mở một tab nội bộ). */
    interface Host {
        void openManual();
    }

    private final Activity mActivity;
    private final Host mHost;
    private final View mRoot;
    private final LinearLayout mFeatured;
    private final LinearLayout mAll;
    private final View mAllHeader;

    AppsScreen(Activity activity, ViewGroup parent, Host host) {
        mActivity = activity;
        mHost = host;
        mRoot = LayoutInflater.from(activity).inflate(R.layout.screen_apps, parent, false);
        mFeatured = mRoot.findViewById(R.id.apps_featured);
        mAll = mRoot.findViewById(R.id.apps_all);
        mAllHeader = mRoot.findViewById(R.id.apps_all_header);
    }

    @Override
    public View view() {
        return mRoot;
    }

    /** Dựng lại mỗi lần mở tab: vừa cài Spotify trong Aurora thì quay lại là thấy. */
    @Override
    public void onShow() {
        final List<Tile> featured = featuredTiles();
        final Set<String> taken = new HashSet<>();
        for (Tile t : featured) {
            if (t.pkg != null) taken.add(t.pkg);
        }
        fill(mFeatured, featured, FEATURED_COLUMNS);
        final List<Tile> rest = otherTiles(taken);
        mAllHeader.setVisibility(rest.isEmpty() ? View.GONE : View.VISIBLE);
        fill(mAll, rest, ALL_COLUMNS);
    }

    // ------------------------------------------------------------ Danh sách

    private List<Tile> featuredTiles() {
        final List<Tile> tiles = new ArrayList<>();
        tiles.add(storeApp(PKG_SPOTIFY, R.string.app_spotify, R.drawable.ic_music));
        tiles.add(storeApp(PKG_NEWPIPE, R.string.app_youtube, R.drawable.ic_play));
        tiles.add(new Tile(null, str(R.string.app_music), icon(R.drawable.ic_music, true), null,
                () -> openMusic(mActivity)));
        tiles.add(systemApp(PKG_DIALER, R.string.app_phone));
        tiles.add(systemApp(PKG_MESSENGER, 0));
        tiles.add(storeApp(PKG_AURORA, R.string.app_store, R.drawable.ic_apps));
        tiles.add(new Tile(null, str(R.string.app_manual), icon(R.drawable.ic_manual, true), null,
                mHost::openManual));
        tiles.add(systemApp(PKG_CAR_SETTINGS, R.string.app_car_settings));
        tiles.removeIf(t -> t == null);
        return tiles;
    }

    /** Ứng dụng có thể chưa cài: vẫn hiện ô, chạm vào thì đưa tới cửa hàng. */
    private Tile storeApp(String pkg, int labelRes, int fallbackIcon) {
        final Drawable installed = appIcon(pkg);
        if (installed != null) {
            return new Tile(pkg, str(labelRes), installed, null, () -> open(mActivity, pkg));
        }
        return new Tile(pkg, str(labelRes), icon(fallbackIcon, false),
                str(R.string.apps_not_installed), () -> install(mActivity, pkg));
    }

    /** Ứng dụng hệ thống: không có thì bỏ hẳn ô, không có gì để cài. */
    private Tile systemApp(String pkg, int labelRes) {
        final Drawable d = appIcon(pkg);
        if (d == null) return null;
        final String label = labelRes != 0 ? str(labelRes) : appLabel(pkg);
        return new Tile(pkg, label, d, null, () -> open(mActivity, pkg));
    }

    private List<Tile> otherTiles(Set<String> taken) {
        final PackageManager pm = mActivity.getPackageManager();
        final Intent main = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        final List<ResolveInfo> found = pm.queryIntentActivities(main, 0);
        final List<Tile> tiles = new ArrayList<>();
        final Set<String> seen = new HashSet<>(taken);
        seen.add(mActivity.getPackageName());
        for (ResolveInfo ri : found) {
            final String pkg = ri.activityInfo.packageName;
            if (seen.contains(pkg) || isHidden(pkg)) continue;
            seen.add(pkg);
            tiles.add(new Tile(pkg, String.valueOf(ri.loadLabel(pm)), ri.loadIcon(pm), null,
                    () -> open(mActivity, pkg)));
        }
        Collections.sort(tiles, (a, b) -> a.label.compareToIgnoreCase(b.label));
        return tiles;
    }

    private static boolean isHidden(String pkg) {
        for (String p : HIDDEN_PREFIXES) {
            if (pkg.startsWith(p)) return true;
        }
        return false;
    }

    // ------------------------------------------------------------- Dựng ô

    private void fill(LinearLayout host, List<Tile> tiles, int columns) {
        host.removeAllViews();
        final LayoutInflater inflater = LayoutInflater.from(mActivity);
        final int gap = dp(12);
        LinearLayout row = null;
        for (int i = 0; i < tiles.size(); i++) {
            if (i % columns == 0) {
                row = new LinearLayout(mActivity);
                row.setOrientation(LinearLayout.HORIZONTAL);
                final LinearLayout.LayoutParams rp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                if (i > 0) rp.topMargin = gap;
                host.addView(row, rp);
            }
            final View cell = inflater.inflate(R.layout.item_app, row, false);
            bind(cell, tiles.get(i));
            final LinearLayout.LayoutParams lp = (LinearLayout.LayoutParams) cell.getLayoutParams();
            if (i % columns != 0) lp.setMarginStart(gap);
            row.addView(cell, lp);
        }
        // Hàng cuối thiếu ô: chèn ô rỗng để các ô thật giữ đúng bề rộng cột.
        if (row != null) {
            for (int k = tiles.size() % columns; k != 0 && k < columns; k++) {
                final View spacer = new View(mActivity);
                final LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, 1, 1f);
                lp.setMarginStart(gap);
                row.addView(spacer, lp);
            }
        }
    }

    private static void bind(View cell, Tile t) {
        ((ImageView) cell.findViewById(R.id.app_icon)).setImageDrawable(t.icon);
        ((TextView) cell.findViewById(R.id.app_label)).setText(t.label);
        final TextView hint = cell.findViewById(R.id.app_hint);
        hint.setVisibility(t.hint == null ? View.GONE : View.VISIBLE);
        hint.setText(t.hint);
        cell.setOnClickListener(v -> t.action.run());
        cell.setContentDescription(t.hint == null ? t.label : t.label + ", " + t.hint);
    }

    // ------------------------------------------------------ Mở / cài đặt

    /** @return false khi gói không có activity mở được (chưa cài, bị tắt). */
    static boolean open(Context context, String pkg) {
        final Intent launch = context.getPackageManager().getLaunchIntentForPackage(pkg);
        if (launch == null) return false;
        launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            context.startActivity(launch);
            return true;
        } catch (ActivityNotFoundException | SecurityException e) {
            Log.w(TAG, "launch " + pkg + " failed", e);
            return false;
        }
    }

    static void openOrInstall(Context context, String pkg) {
        if (!open(context, pkg)) install(context, pkg);
    }

    /** Mở trang ứng dụng trong Aurora Store; không có Aurora thì nói rõ ra. */
    static void install(Context context, String pkg) {
        final Intent view = new Intent(Intent.ACTION_VIEW,
                Uri.parse("market://details?id=" + pkg))
                .setPackage(PKG_AURORA)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            context.startActivity(view);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(context, R.string.apps_need_store, Toast.LENGTH_LONG).show();
        }
    }

    /** Trình phát nhạc mặc định của xe (Car Media), qua category chuẩn APP_MUSIC. */
    static void openMusic(Context context) {
        final Intent music = Intent.makeMainSelectorActivity(
                Intent.ACTION_MAIN, Intent.CATEGORY_APP_MUSIC)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            context.startActivity(music);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(context, context.getString(R.string.apps_launch_failed,
                    context.getString(R.string.app_music)), Toast.LENGTH_SHORT).show();
        }
    }

    // ------------------------------------------------------------ Tiện ích

    private Drawable appIcon(String pkg) {
        try {
            return mActivity.getPackageManager().getApplicationIcon(pkg);
        } catch (PackageManager.NameNotFoundException e) {
            return null;
        }
    }

    private String appLabel(String pkg) {
        final PackageManager pm = mActivity.getPackageManager();
        try {
            return String.valueOf(pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)));
        } catch (PackageManager.NameNotFoundException e) {
            return pkg;
        }
    }

    /** Biểu tượng vẽ bằng vector của app, tô màu nhấn hoặc màu chữ phụ. */
    private Drawable icon(int res, boolean accent) {
        final Drawable d = mActivity.getDrawable(res).mutate();
        d.setTint(mActivity.getColor(accent ? R.color.accent : R.color.text_secondary));
        return d;
    }

    private String str(int res) {
        return mActivity.getString(res);
    }

    private int dp(int v) {
        return Math.round(v * mActivity.getResources().getDisplayMetrics().density);
    }

    private static final class Tile {
        final String pkg;
        final String label;
        final Drawable icon;
        final String hint;
        final Runnable action;

        Tile(String pkg, String label, Drawable icon, String hint, Runnable action) {
            this.pkg = pkg;
            this.label = label;
            this.icon = icon;
            this.hint = hint;
            this.action = action;
        }
    }
}
