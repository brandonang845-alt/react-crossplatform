package dev.rcx;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import org.json.JSONObject;

final class Skin extends Drawable {
  private static final String[] SIDES = {"Top", "Right", "Bottom", "Left"};
  private static final String[] CORNERS = {"TopLeft", "TopRight", "BottomRight", "BottomLeft"};

  private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
  private final float[] radii = new float[8];
  private final float[] widths = new float[4];
  private final int[] colors = new int[4];
  private final String[] styles = new String[4];
  private final int fill;
  private final String image;
  private final float outline;
  private final float offset;
  private final int outlineColor;
  private final String outlineStyle;

  Skin(JSONObject props, float density) {
    float radius = (float) props.optDouble("borderRadius", 0);
    for (int i = 0; i < 4; i++) {
      float corner = (float) props.optDouble("border" + CORNERS[i] + "Radius", radius) * density;
      radii[i * 2] = corner;
      radii[i * 2 + 1] = corner;
      widths[i] = (float) props.optDouble("border" + SIDES[i] + "Width", props.optDouble("borderWidth", 0)) * density;
      colors[i] = parse(props.optString("border" + SIDES[i] + "Color", props.optString("borderColor")), Color.BLACK);
      styles[i] = props.optString("border" + SIDES[i] + "Style", props.optString("borderStyle", "solid"));
    }
    fill = parse(props.optString("backgroundColor"), Color.TRANSPARENT);
    image = props.optString("backgroundImage");
    if (!image.isEmpty() && !image.equals("none") && !image.startsWith("linear-gradient(") && !image.startsWith("radial-gradient(")) {
      Host.unsupported("unsupported value backgroundImage: " + image);
    }
    outlineStyle = props.optString("outlineStyle", "none");
    outline = outlineStyle.equals("none") ? 0 : (float) props.optDouble("outlineWidth", 3) * density;
    offset = (float) props.optDouble("outlineOffset", 0) * density;
    outlineColor = parse(props.optString("outlineColor"), Color.BLACK);
    for (String style : new String[] {outlineStyle, styles[0], styles[1], styles[2], styles[3]}) {
      if (!style.equals("none") && !style.equals("hidden") && !style.equals("solid") && !style.equals("dashed") && !style.equals("dotted")) {
        Host.unsupported("unsupported value borderStyle: " + style);
      }
    }
  }

  static List<String> splitTopLevel(String text, char separator) {
    List<String> parts = new ArrayList<>();
    StringBuilder current = new StringBuilder();
    int depth = 0;
    for (int i = 0; i < text.length(); i++) {
      char c = text.charAt(i);
      if (c == '(') depth++;
      else if (c == ')' && depth > 0) depth--;
      if (depth == 0 && c == separator) {
        parts.add(current.toString().trim());
        current.setLength(0);
      } else {
        current.append(c);
      }
    }
    if (current.length() > 0) parts.add(current.toString().trim());
    return parts;
  }

  static int parse(String raw, int fallback) {
    if (raw == null) return fallback;
    String value = raw.trim().toLowerCase(Locale.ROOT);
    if (value.isEmpty()) return fallback;
    if (value.equals("transparent")) return Color.TRANSPARENT;
    if (value.startsWith("#")) {
      String full = value.substring(1);
      if (full.length() == 3 || full.length() == 4) {
        StringBuilder expanded = new StringBuilder();
        for (char c : full.toCharArray()) expanded.append(c).append(c);
        full = expanded.toString();
      }
      if (full.length() == 6) full += "ff";
      if (full.length() != 8) return fallback;
      try {
        long parsed = Long.parseLong(full, 16);
        return (int) ((parsed >>> 8) | ((parsed & 255) << 24));
      } catch (NumberFormatException ignored) {
        return fallback;
      }
    }
    if (value.startsWith("rgb(") || value.startsWith("rgba(")) {
      int open = value.indexOf('(');
      int close = value.lastIndexOf(')');
      if (open < 0 || close <= open) return fallback;
      String inner = value.substring(open + 1, close).replace('/', ',').trim();
      String[] parts = inner.contains(",") ? inner.split(",") : inner.split("\\s+");
      if (parts.length < 3) return fallback;
      try {
        int r = clampChannel(parseFloatSafe(parts[0], 0));
        int g = clampChannel(parseFloatSafe(parts[1], 0));
        int b = clampChannel(parseFloatSafe(parts[2], 0));
        int a = parts.length >= 4 ? clampChannel(parseAlpha(parts[3]) * 255f) : 255;
        return Color.argb(a, r, g, b);
      } catch (NumberFormatException ignored) {
        return fallback;
      }
    }
    switch (value) {
      case "black": return Color.BLACK;
      case "white": return Color.WHITE;
      case "red": return Color.RED;
      case "green": return Color.GREEN;
      case "blue": return Color.BLUE;
      case "yellow": return Color.YELLOW;
      case "cyan": return Color.CYAN;
      case "magenta": return Color.MAGENTA;
      case "gray":
      case "grey": return Color.GRAY;
      case "darkgray":
      case "darkgrey": return Color.DKGRAY;
      case "lightgray":
      case "lightgrey": return Color.LTGRAY;
      default:
        try {
          return Color.parseColor(value);
        } catch (IllegalArgumentException ignored) {
          return fallback;
        }
    }
  }

  private static float parseAlpha(String token) {
    String t = token.trim();
    if (t.endsWith("%")) return Math.max(0f, Math.min(1f, parseFloatSafe(t.substring(0, t.length() - 1), 100f) / 100f));
    return Math.max(0f, Math.min(1f, parseFloatSafe(t, 1f)));
  }

  private static int clampChannel(float value) {
    return Math.max(0, Math.min(255, Math.round(value)));
  }

  private static float parseFloatSafe(String raw, float fallback) {
    if (raw == null) return fallback;
    try {
      return Float.parseFloat(raw.trim());
    } catch (NumberFormatException ignored) {
      return fallback;
    }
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
    if (outline > 0) {
      float out = offset + outline / 2;
      float[] round = new float[8];
      for (int k = 0; k < 8; k++) round[k] = radii[k] > 0 ? Math.max(0, radii[k] + out) : 0;
      Path line = new Path();
      line.addRoundRect(new RectF(-out, -out, w + out, h + out), round, Path.Direction.CW);
      paint.setStyle(Paint.Style.STROKE);
      paint.setStrokeWidth(outline);
      paint.setColor(outlineColor);
      if (!outlineStyle.equals("solid")) {
        float dash = outlineStyle.equals("dotted") ? outline : outline * 3;
        paint.setPathEffect(new DashPathEffect(new float[] {dash, dash}, 0));
      }
      canvas.drawPath(line, paint);
      paint.setPathEffect(null);
      paint.setStyle(Paint.Style.FILL);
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
      if (widths[i] <= 0 || styles[i].equals("none") || styles[i].equals("hidden")) continue;
      float[] p = wedges[i];
      Path wedge = new Path();
      wedge.moveTo(p[0], p[1]);
      for (int k = 2; k < 8; k += 2) wedge.lineTo(p[k], p[k + 1]);
      wedge.close();
      canvas.save();
      canvas.clipPath(wedge);
      paint.setColor(colors[i]);
      boolean dotted = styles[i].equals("dotted");
      if (dotted || styles[i].equals("dashed")) {
        float t = widths[i];
        float dash = dotted ? t : t * 3;
        float[] middle = new float[8];
        for (int k = 0; k < 8; k++) middle[k] = Math.max(0, radii[k] - t / 2);
        Path line = new Path();
        line.addRoundRect(new RectF(widths[3] / 2, widths[0] / 2, w - widths[1] / 2, h - widths[2] / 2), middle, Path.Direction.CW);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(t);
        paint.setPathEffect(new DashPathEffect(new float[] {dash, dash}, 0));
        canvas.drawPath(line, paint);
        paint.setPathEffect(null);
        paint.setStyle(Paint.Style.FILL);
      } else {
        canvas.drawPath(ring, paint);
      }
      canvas.restore();
    }
  }

  private Shader gradient(float w, float h) {
    boolean radial = image.startsWith("radial-gradient(");
    if (!radial && !image.startsWith("linear-gradient(")) return null;
    if (image.length() < 18 || !image.endsWith(")")) return null;
    List<String> parts = splitTopLevel(image.substring(16, image.length() - 1), ',');
    if (parts.isEmpty()) return null;
    float angle = 180;
    int first = 0;
    String head = parts.get(0);
    float cx = w / 2, cy = h / 2;
    String[] at = (head + " ").split(" at ");
    if (radial && at.length > 1) {
      String[] point = at[1].trim().split("\\s+");
      cx = place(point[0], w);
      if (point.length > 1) cy = place(point[1], h);
    }
    if (!head.startsWith("#") && !head.startsWith("transparent") && !head.startsWith("rgb(") && !head.startsWith("rgba(")) {
      first = 1;
      if (head.endsWith("deg")) angle = parseFloatSafe(head.substring(0, head.length() - 3), 180);
      else if (head.equals("to top")) angle = 0;
      else if (head.equals("to right")) angle = 90;
      else if (head.equals("to left")) angle = 270;
    }
    int count = parts.size() - first;
    if (count < 2) return null;
    int[] stops = new int[count];
    float[] positions = new float[count];
    for (int i = 0; i < count; i++) {
      String stopText = parts.get(first + i);
      String colorToken = stopText;
      String posToken = "";
      int closeParen = stopText.lastIndexOf(')');
      if (stopText.contains("(") && closeParen >= 0) {
        colorToken = stopText.substring(0, closeParen + 1).trim();
        posToken = stopText.substring(closeParen + 1).trim();
      } else {
        String[] split = stopText.split("\\s+");
        colorToken = split[0];
        if (split.length > 1) posToken = split[1];
      }
      stops[i] = parse(colorToken, Color.TRANSPARENT);
      positions[i] = posToken.endsWith("%")
          ? parseFloatSafe(posToken.substring(0, posToken.length() - 1), (float) i / (count - 1) * 100f) / 100f
          : (float) i / (count - 1);
    }
    if (radial) return new RadialGradient(cx, cy, Math.max(1f, (float) Math.hypot(w, h) / 2), stops, positions, Shader.TileMode.CLAMP);
    float dx = (float) Math.sin(Math.toRadians(angle));
    float dy = (float) -Math.cos(Math.toRadians(angle));
    float half = (Math.abs(w * dx) + Math.abs(h * dy)) / 2;
    return new LinearGradient(w / 2 - dx * half, h / 2 - dy * half, w / 2 + dx * half, h / 2 + dy * half,
        stops, positions, Shader.TileMode.CLAMP);
  }

  private static float place(String word, float total) {
    if (word.equals("left") || word.equals("top") || word.equals("0")) return 0;
    if (word.equals("right") || word.equals("bottom")) return total;
    if (word.endsWith("%")) return total * parseFloatSafe(word.substring(0, word.length() - 1), 50f) / 100f;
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
