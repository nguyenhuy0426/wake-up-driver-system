// aosp/device/brcm/rpi4/dms/app/java/com/android/car/dmsmonitor/DriverRing.java
package com.android.car.dmsmonitor;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.util.AttributeSet;
import android.view.View;
import android.view.animation.DecelerateInterpolator;

/**
 * Vòng đo độ tỉnh táo trên thẻ tài xế.
 *
 * Cung 270° mở ở đáy, kiểu đồng hồ xe: đọc được bằng khoé mắt vì chỉ cần
 * nhìn "cung dài hay ngắn, màu gì", không cần đọc số. Số ở giữa là phụ.
 *
 * Không có giá trị (-1) thì vẽ rãnh trống và dấu gạch — tuyệt đối không vẽ
 * thành 0, vì vòng trống-mà-đỏ đọc ra là "đang ngủ gật".
 */
public final class DriverRing extends View {

    private static final float START_DEG = 135f;
    private static final float SWEEP_DEG = 270f;
    private static final long ANIM_MS = 450L;

    private final Paint mTrack = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint mArc = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint mValue = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint mCaption = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF mBounds = new RectF();

    private int mTarget = -1;
    private float mShown = 0f;
    private String mCaptionText = "";
    private ValueAnimator mAnim;

    public DriverRing(Context context) {
        this(context, null);
    }

    public DriverRing(Context context, AttributeSet attrs) {
        super(context, attrs);
        final float d = getResources().getDisplayMetrics().density;

        mTrack.setStyle(Paint.Style.STROKE);
        mTrack.setStrokeCap(Paint.Cap.ROUND);
        mTrack.setStrokeWidth(10f * d);
        mTrack.setColor(context.getColor(R.color.stroke_strong));

        mArc.setStyle(Paint.Style.STROKE);
        mArc.setStrokeCap(Paint.Cap.ROUND);
        mArc.setStrokeWidth(10f * d);
        mArc.setColor(context.getColor(R.color.good));

        mValue.setTextAlign(Paint.Align.CENTER);
        mValue.setTypeface(Typeface.create("sans-serif-light", Typeface.NORMAL));
        mValue.setColor(context.getColor(R.color.text_primary));
        mValue.setTextSize(36f * d);

        mCaption.setTextAlign(Paint.Align.CENTER);
        mCaption.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        mCaption.setColor(context.getColor(R.color.text_dim));
        mCaption.setTextSize(12f * d);

        mCaptionText = context.getString(R.string.ring_caption);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
    }

    /** @param alertness 0..100, hoặc -1 khi không có số. */
    public void setValue(int alertness, int color) {
        mArc.setColor(color);
        if (alertness == mTarget) {
            invalidate();
            return;
        }
        mTarget = alertness;
        setContentDescription(alertness < 0 ? null : alertness + "% " + mCaptionText);
        if (mAnim != null) mAnim.cancel();
        final float to = Math.max(0, alertness);
        mAnim = ValueAnimator.ofFloat(mShown, to);
        mAnim.setDuration(ANIM_MS);
        mAnim.setInterpolator(new DecelerateInterpolator());
        mAnim.addUpdateListener(a -> {
            mShown = (float) a.getAnimatedValue();
            invalidate();
        });
        mAnim.start();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        if (mAnim != null) mAnim.cancel();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        final float inset = mTrack.getStrokeWidth() / 2f + 1f;
        final float size = Math.min(getWidth(), getHeight());
        final float left = (getWidth() - size) / 2f;
        final float top = (getHeight() - size) / 2f;
        mBounds.set(left + inset, top + inset, left + size - inset, top + size - inset);

        canvas.drawArc(mBounds, START_DEG, SWEEP_DEG, false, mTrack);
        if (mTarget >= 0 && mShown > 0.5f) {
            canvas.drawArc(mBounds, START_DEG, SWEEP_DEG * mShown / 100f, false, mArc);
        }

        final float cx = getWidth() / 2f;
        final float cy = getHeight() / 2f;
        final String value = mTarget < 0 ? "—" : String.valueOf(Math.round(mShown));
        canvas.drawText(value, cx, cy + mValue.getTextSize() * 0.32f, mValue);
        canvas.drawText(mCaptionText, cx, cy + mValue.getTextSize() * 0.32f
                + mCaption.getTextSize() * 1.6f, mCaption);
    }
}
