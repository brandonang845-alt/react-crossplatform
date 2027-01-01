package dev.rcx;

import android.content.Context;
import android.graphics.Canvas;
import android.view.View;
import android.view.ViewGroup;

public class Box extends ViewGroup {
  public Box(Context context) {
    super(context);
    setClipChildren(false);
  }

  @Override
  protected boolean drawChild(Canvas canvas, View child, long time) {
    Effects effects = Effects.of(child);
    if (effects == null) return super.drawChild(canvas, child, time);
    int save = effects.begin(canvas, child);
    boolean more = super.drawChild(canvas, child, time);
    effects.end(canvas, child, save);
    return more;
  }

  @Override
  protected void onMeasure(int widthSpec, int heightSpec) {
    for (int i = 0; i < getChildCount(); i++) {
      View child = getChildAt(i);
      LayoutParams params = child.getLayoutParams();
      child.measure(
          MeasureSpec.makeMeasureSpec(Math.max(0, params.width), MeasureSpec.EXACTLY),
          MeasureSpec.makeMeasureSpec(Math.max(0, params.height), MeasureSpec.EXACTLY));
    }
    LayoutParams own = getLayoutParams();
    setMeasuredDimension(
        own != null && own.width >= 0 ? own.width : MeasureSpec.getSize(widthSpec),
        own != null && own.height >= 0 ? own.height : MeasureSpec.getSize(heightSpec));
  }

  @Override
  protected void onLayout(boolean changed, int l, int t, int r, int b) {
    for (int i = 0; i < getChildCount(); i++) {
      View child = getChildAt(i);
      child.layout(0, 0, child.getMeasuredWidth(), child.getMeasuredHeight());
    }
  }
}
