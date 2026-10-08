// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/GetStartedActivity.java
package com.android.car.dmsmonitor;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Bốn trang giới thiệu, hiện một lần ở lần mở đầu tiên.
 *
 * Trang thứ ba tồn tại vì một lý do cụ thể: người dùng cần biết rằng đóng app
 * KHÔNG tắt camera. Nếu không nói, họ sẽ tưởng phải mở app suốt hành trình.
 */
public final class GetStartedActivity extends Activity {

    private static final int[] TITLES = {
        R.string.gs1_title, R.string.gs2_title, R.string.gs3_title, R.string.gs4_title,
    };
    private static final int[] BODIES = {
        R.string.gs1_body, R.string.gs2_body, R.string.gs3_body, R.string.gs4_body,
    };

    private int mPage;

    private TextView mTitle;
    private TextView mBody;
    private LinearLayout mDots;
    private Button mBack;
    private Button mNext;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_get_started);
        WindowFit.applySystemBars(findViewById(R.id.gs_root), () -> true);

        mTitle = findViewById(R.id.gs_title);
        mBody = findViewById(R.id.gs_body);
        mDots = findViewById(R.id.gs_dots);
        mBack = findViewById(R.id.gs_back);
        mNext = findViewById(R.id.gs_next);

        findViewById(R.id.gs_skip).setOnClickListener(v -> finishIntro());
        mBack.setOnClickListener(v -> go(mPage - 1));
        mNext.setOnClickListener(v -> {
            if (mPage == TITLES.length - 1) {
                finishIntro();
            } else {
                go(mPage + 1);
            }
        });

        buildDots();
        go(0);
    }

    private void buildDots() {
        final int size = Math.round(8 * getResources().getDisplayMetrics().density);
        final int gap = Math.round(6 * getResources().getDisplayMetrics().density);
        for (int i = 0; i < TITLES.length; i++) {
            final View dot = new View(this);
            final LinearLayout.LayoutParams lp =
                    new LinearLayout.LayoutParams(size, size);
            if (i > 0) lp.setMarginStart(gap);
            dot.setLayoutParams(lp);
            dot.setBackgroundResource(R.drawable.dot);
            mDots.addView(dot);
        }
    }

    private void go(int page) {
        if (page < 0 || page >= TITLES.length) return;
        mPage = page;
        mTitle.setText(TITLES[page]);
        mBody.setText(BODIES[page]);
        mBack.setVisibility(page == 0 ? View.INVISIBLE : View.VISIBLE);
        mNext.setText(page == TITLES.length - 1 ? R.string.gs_done : R.string.gs_next);

        final int on = getColor(R.color.accent);
        final int off = getColor(R.color.stroke);
        for (int i = 0; i < mDots.getChildCount(); i++) {
            DashboardScreen.tint(mDots.getChildAt(i), i == page ? on : off);
        }
    }

    @Override
    public void onBackPressed() {
        if (mPage > 0) {
            go(mPage - 1);
        } else {
            finishIntro();
        }
    }

    private void finishIntro() {
        new Prefs(this).setIntroDone(true);
        // Nếu màn hình chính đã đứng sẵn phía sau (trường hợp "xem lại giới
        // thiệu") thì chỉ cần đóng; nếu không thì đây là lần mở đầu tiên và
        // phải đưa người dùng vào app.
        if (isTaskRoot()) {
            startActivity(new Intent(this, DmsMonitorActivity.class));
        }
        finish();
    }
}
