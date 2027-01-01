package dev.rcx;

import android.content.Context;
import android.graphics.Canvas;
import android.view.View;
import android.view.ViewGroup;

public class Box extends ViewGroup {
  public Box(Context context) {
    super(context);
    setClipChildren(false);
    setChildrenDrawingOrderEnabled(true);
  }

  private static final java.util.WeakHashMap<View, Integer> orders = new java.util.WeakHashMap<>();
  private int[] sorted;

  static void order(View view, int order) {
    if (view == null) return;
    Integer previous = order == 0 ? orders.remove(view) : orders.put(view, order);
    if ((previous == null ? 0 : previous) != order && view.getParent() instanceof Box) ((Box) view.getParent()).invalidate();
  }

  private static int orderOf(View view) {
    if (view == null) return 0;
    Integer value = orders.get(view);
    return value == null ? 0 : value;
  }

  @Override
  protected void dispatchDraw(Canvas canvas) {
    sorted = null;
    super.dispatchDraw(canvas);
  }

  @Override
  protected int getChildDrawingOrder(int count, int position) {
    if (orders.isEmpty() || count <= 0) return position;
    if (sorted == null || sorted.length != count) {
      Integer[] indexes = new Integer[count];
      for (int i = 0; i < count; i++) indexes[i] = i;
      java.util.Arrays.sort(indexes, (a, b) -> Integer.compare(orderOf(getChildAt(a)), orderOf(getChildAt(b))));
      sorted = new int[count];
      for (int i = 0; i < count; i++) sorted[i] = indexes[i];
    }
    if (position < 0 || position >= sorted.length) return position;
    return sorted[position];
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
      int cw = params != null ? Math.max(0, params.width) : 0;
      int ch = params != null ? Math.max(0, params.height) : 0;
      child.measure(
          MeasureSpec.makeMeasureSpec(cw, MeasureSpec.EXACTLY),
          MeasureSpec.makeMeasureSpec(ch, MeasureSpec.EXACTLY));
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
