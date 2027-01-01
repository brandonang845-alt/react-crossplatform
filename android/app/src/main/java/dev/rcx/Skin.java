package dev.rcx;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;
import org.json.JSONObject;

final class Skin extends Drawable {
  private static final String[] SIDES = {"Top", "Right", "Bottom", "Left"};
  private static final String[] CORNERS = {"TopLeft", "TopRight", "BottomRight", "BottomLeft"};

  private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  private final float[] radii = new float[8];
  private final float[] widths = new float[4];
  private final int[] colors = new int[4];
  private final int fill;
  private final String image;

  Skin(JSONObject props, float density) {
    float radius = (float) props.optDouble("borderRadius", 0);
    for (int i = 0; i < 4; i++) {
      float corner = (float) props.optDouble("border" + CORNERS[i] + "Radius", radius) * density;
      radii[i * 2] = corner;
      radii[i * 2 + 1] = corner;
      widths[i] = (float) props.optDouble("border" + SIDES[i] + "Width", props.optDouble("borderWidth", 0)) * density;
      colors[i] = parse(props.optString("border" + SIDES[i] + "Color", props.optString("borderColor")), Color.BLACK);
    }
    fill = parse(props.optString("backgroundColor"), Color.TRANSPARENT);
    image = props.optString("backgroundImage");
  }

  static int parse(String hex, int fallback) {
    if (!hex.startsWith("#")) return fallback;
    String full = hex.substring(1);
    if (full.length() < 5) {
      StringBuilder long_ = new StringBuilder();
      for (char c : full.toCharArray()) long_.append(c).append(c);
      full = long_.toString();
    }
    if (full.length() == 6) full += "ff";
    long value = Long.parseLong(full, 16);
    return (int) ((value >>> 8) | ((value & 255) << 24));
  }

  Path outline(float w, float h) {
    Path path = new Path();
    path.addRoundRect(new RectF(0, 0, w, h), radii, Path.Direction.CW);
    return path;
  }

  @Override
  public void draw(Canvas canvas) {
    float w = getBounds().width();
    float h = getBounds().height();
    Path outer = outline(w, h);
    paint.setShader(null);
    paint.setColor(fill);
    canvas.drawPath(outer, paint);
    Shader shader = gradient(w, h);
    if (shader != null) {
      paint.setColor(Color.BLACK);
      paint.setShader(shader);
      canvas.drawPath(outer, paint);
      paint.setShader(null);
    }
    if (widths[0] + widths[1] + widths[2] + widths[3] == 0) return;
    float left = widths[3], top = widths[0], right = w - widths[1], bottom = h - widths[2];
    float[] inner = new float[8];
    for (int i = 0; i < 4; i++) {
      inner[i * 2] = Math.max(0, radii[i * 2] - widths[i == 1 || i == 2 ? 1 : 3]);
      inner[i * 2 + 1] = Math.max(0, radii[i * 2 + 1] - widths[i < 2 ? 0 : 2]);
    }
    Path ring = new Path(outer);
    ring.addRoundRect(new RectF(left, top, right, bottom), inner, Path.Direction.CW);
    ring.setFillType(Path.FillType.EVEN_ODD);
    float[][] wedges = {
      {0, 0, w, 0, right, top, left, top},
      {w, 0, w, h, right, bottom, right, top},
      {w, h, 0, h, left, bottom, right, bottom},
      {0, h, 0, 0, left, top, left, bottom}
    };
    for (int i = 0; i < 4; i++) {
      if (widths[i] <= 0) continue;
      float[] p = wedges[i];
      Path wedge = new Path();
      wedge.moveTo(p[0], p[1]);
      for (int k = 2; k < 8; k += 2) wedge.lineTo(p[k], p[k + 1]);
      wedge.close();
      canvas.save();
      canvas.clipPath(wedge);
      paint.setColor(colors[i]);
      canvas.drawPath(ring, paint);
      canvas.restore();
    }
  }

  private Shader gradient(float w, float h) {
    boolean radial = image.startsWith("radial-gradient(");
    if (!radial && !image.startsWith("linear-gradient(")) return null;
    String[] parts = image.substring(16, image.length() - 1).split(",");
    float angle = 180;
    int first = 0;
    String head = parts[0].trim();
    float cx = w / 2, cy = h / 2;
    String[] at = (head + " ").split(" at ");
    if (radial && at.length > 1) {
      String[] point = at[1].trim().split(" ");
      cx = place(point[0], w);
      if (point.length > 1) cy = place(point[1], h);
    }
    if (!head.startsWith("#") && !head.startsWith("transparent")) {
      first = 1;
      if (head.endsWith("deg")) angle = Float.parseFloat(head.substring(0, head.length() - 3));
      else if (head.equals("to top")) angle = 0;
      else if (head.equals("to right")) angle = 90;
      else if (head.equals("to left")) angle = 270;
    }
    int count = parts.length - first;
    if (count < 2) return null;
    int[] stops = new int[count];
    float[] positions = new float[count];
    for (int i = 0; i < count; i++) {
      String[] stop = parts[first + i].trim().split(" ");
      stops[i] = parse(stop[0], Color.TRANSPARENT);
      positions[i] = stop.length > 1 && stop[1].endsWith("%")
          ? Float.parseFloat(stop[1].substring(0, stop[1].length() - 1)) / 100 : (float) i / (count - 1);
    }
    if (radial) return new RadialGradient(cx, cy, (float) Math.hypot(w, h) / 2, stops, positions, Shader.TileMode.CLAMP);
    float dx = (float) Math.sin(Math.toRadians(angle));
    float dy = (float) -Math.cos(Math.toRadians(angle));
    float half = (Math.abs(w * dx) + Math.abs(h * dy)) / 2;
    return new LinearGradient(w / 2 - dx * half, h / 2 - dy * half, w / 2 + dx * half, h / 2 + dy * half,
        stops, positions, Shader.TileMode.CLAMP);
  }

  private static float place(String word, float total) {
    if (word.equals("left") || word.equals("top") || word.equals("0")) return 0;
    if (word.equals("right") || word.equals("bottom")) return total;
    if (word.endsWith("%")) return total * Float.parseFloat(word.substring(0, word.length() - 1)) / 100;
    return total / 2;
  }

  @Override
  public void setAlpha(int alpha) {}

  @Override
  public void setColorFilter(ColorFilter filter) {}

  @Override
  public int getOpacity() {
    return PixelFormat.TRANSLUCENT;
  }
}
