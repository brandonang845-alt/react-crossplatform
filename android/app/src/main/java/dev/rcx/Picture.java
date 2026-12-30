package dev.rcx;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;

public class Picture extends Box {
  private final Matrix matrix = new Matrix();
  private final Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG);
  private Bitmap bitmap;
  private String fit = "";

  public Picture(Context context) {
    super(context);
    setWillNotDraw(false);
    setClipToOutline(true);
  }

  public void show(Bitmap next) {
    bitmap = next;
    invalidate();
  }

  public void fit(String next) {
    fit = next;
    invalidate();
  }

  @Override
  protected void onDraw(Canvas canvas) {
    super.onDraw(canvas);
    if (bitmap == null) return;
    float x = (float) getWidth() / bitmap.getWidth();
    float y = (float) getHeight() / bitmap.getHeight();
    if (!fit.equals("fill")) x = y = fit.equals("contain") ? Math.min(x, y) : Math.max(x, y);
    matrix.setScale(x, y);
    matrix.postTranslate((getWidth() - bitmap.getWidth() * x) / 2, (getHeight() - bitmap.getHeight() * y) / 2);
    canvas.drawBitmap(bitmap, matrix, paint);
  }
}
