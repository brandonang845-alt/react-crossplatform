package dev.rcx;

import android.graphics.BlurMaskFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.RecordingCanvas;
import android.graphics.RectF;
import android.graphics.RenderEffect;
import android.graphics.RenderNode;
import android.graphics.Shader;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;
import java.util.List;
import java.util.WeakHashMap;

final class Effects {
  private static final WeakHashMap<View, Effects> all = new WeakHashMap<>();

  private String transform = "";
  private String clip = "";
  private String mask = "";
  private boolean hidden;
  private String origin = "";
  private String shadow = "";
  private float blur;
  private float backdrop;
  private RenderNode behind;
  private float radius;
  private float appliedX;
  private float appliedY;
  private Matrix shear;
  private final Paint shadowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
  private final Paint maskPaint = new Paint();
  private static int backdropCount;

  static boolean hasBackdrop() {
    return backdropCount > 0;
  }

  static Effects of(View view) {
    return all.get(view);
  }

  static void set(View view, String transform, String clip, String mask, boolean hidden, float radius, String origin, String shadow, String filter, String backdrop) {
    checkShadow(shadow);
    if (!mask.isEmpty() && !mask.equals("none") && !mask.startsWith("linear-gradient(")) Host.unsupported("unsupported value maskImage: " + mask);
    if (!clip.isEmpty() && !clip.equals("none") && calls(clip).isEmpty()) Host.unsupported("unsupported value clipPath: " + clip);
    for (String[] call : calls(backdrop)) {
      if (!call[0].equals("blur")) Host.unsupported("unsupported value backdropFilter: " + call[0]);
    }
    Effects e = all.get(view);
    if (e == null) {
      if (transform.isEmpty() && clip.isEmpty() && mask.isEmpty() && !hidden && shadow.isEmpty() && filter.isEmpty() && backdrop.isEmpty()) return;
      e = new Effects();
      all.put(view, e);
    }
    e.transform = transform;
    e.clip = clip;
    e.mask = mask;
    e.hidden = hidden;
    e.radius = radius;
    e.origin = origin;
    e.shadow = shadow;
    e.blur = blur(filter);
    float nextBackdrop = blur(backdrop);
    if (e.backdrop <= 0 && nextBackdrop > 0) backdropCount++;
    else if (e.backdrop > 0 && nextBackdrop <= 0 && backdropCount > 0) backdropCount--;
    e.backdrop = nextBackdrop;
    e.apply(view);
    view.invalidate();
    if (view.getParent() instanceof View) ((View) view.getParent()).invalidate();
  }

  private static void checkShadow(String value) {
    if (value.isEmpty() || value.equals("none")) return;
    int lengths = 0;
    boolean valid = true;
    for (String word : value.replaceAll("rgba?\\([^)]*\\)", " ").trim().split("\\s+")) {
      if (word.matches("-?[0-9]*\\.?[0-9]+(px)?")) lengths++;
      else if (!word.isEmpty() && !word.startsWith("#") && !word.equals("inset")) valid = false;
    }
    if (!valid || lengths < 2 || lengths > 4) Host.unsupported("unsupported value boxShadow: " + value);
  }

  static void refresh() {
    if (backdropCount <= 0) return;
    java.util.Set<View> invalidated = new java.util.HashSet<>();
    for (java.util.Map.Entry<View, Effects> entry : all.entrySet()) {
      if (entry.getValue().backdrop > 0 && entry.getKey().getParent() instanceof View) {
        View parent = (View) entry.getKey().getParent();
        if (invalidated.add(parent)) parent.invalidate();
      }
    }
  }

  private static float blur(String filter) {
    for (String[] call : calls(filter)) {
      if (!call[0].equals("blur")) continue;
      String value = call[1].trim();
      return number(value) * (value.endsWith("rem") || value.endsWith("em") ? 16 : 1);
    }
    return 0;
  }

  private static RenderEffect gaussian(float sigma, Shader.TileMode mode) {
    float radius = Math.max(0.1f, (sigma - 0.5f) / 0.57735f);
    return RenderEffect.createBlurEffect(radius, radius, mode);
  }

  private static void drawBehind(Canvas canvas, View target) {
    if (!(target.getParent() instanceof ViewGroup)) return;
    ViewGroup parent = (ViewGroup) target.getParent();
    if (parent.getParent() instanceof ViewGroup) {
      int save = canvas.save();
      canvas.translate(parent.getScrollX() - parent.getX(), parent.getScrollY() - parent.getY());
      drawBehind(canvas, parent);
      canvas.restoreToCount(save);
    }
    if (parent.getBackground() != null) {
      int save = canvas.save();
      canvas.translate(parent.getScrollX(), parent.getScrollY());
      parent.getBackground().draw(canvas);
      canvas.restoreToCount(save);
    }
    for (int i = 0; i < parent.indexOfChild(target); i++) {
      View sibling = parent.getChildAt(i);
      if (sibling.getVisibility() != View.VISIBLE) continue;
      int save = canvas.save();
      canvas.translate(sibling.getLeft(), sibling.getTop());
      canvas.concat(sibling.getMatrix());
      canvas.translate(-sibling.getScrollX(), -sibling.getScrollY());
      sibling.draw(canvas);
      canvas.restoreToCount(save);
    }
  }

  private void drawBackdrop(Canvas canvas, View child) {
    if (backdrop <= 0 || !canvas.isHardwareAccelerated() || child.getWidth() <= 0 || child.getHeight() <= 0) return;
    if (behind == null) behind = new RenderNode("rcx-backdrop");
    int left = (int) child.getX(), top = (int) child.getY();
    behind.setPosition(left, top, left + child.getWidth(), top + child.getHeight());
    RecordingCanvas recording = behind.beginRecording();
    recording.translate(-left, -top);
    drawBehind(recording, child);
    behind.endRecording();
    behind.setRenderEffect(gaussian(backdrop * child.getResources().getDisplayMetrics().density, Shader.TileMode.CLAMP));
    int save = canvas.save();
    Path path = child.getBackground() instanceof Skin
        ? ((Skin) child.getBackground()).outline(child.getWidth(), child.getHeight())
        : new Path();
    if (path.isEmpty()) path.addRect(0, 0, child.getWidth(), child.getHeight(), Path.Direction.CW);
    clip(canvas, child, path);
    canvas.drawRenderNode(behind);
    canvas.restoreToCount(save);
  }

  static void placed(View view) {
    Effects e = all.get(view);
    if (e == null) return;
    e.appliedX = 0;
    e.appliedY = 0;
    e.apply(view);
    if (backdropCount > 0) refresh();
  }

  private void apply(View view) {
    float density = view.getResources().getDisplayMetrics().density;
    ViewGroup.LayoutParams params = view.getLayoutParams();
    float w = params != null && params.width > 0 ? params.width : view.getWidth();
    float h = params != null && params.height > 0 ? params.height : view.getHeight();
    String[] pivot = origin.trim().split("\\s+");
    view.setPivotX(origin.isEmpty() ? w / 2 : position(pivot[0], w, density));
    view.setPivotY(pivot.length < 2 ? h / 2 : position(pivot[1], h, density));
    float tiltX = 0, tiltY = 0, perspective = 0;
    Matrix matrix = new Matrix();
    for (String[] call : calls(transform)) {
      String name = call[0];
      String[] args = call[1].trim().split("[,\\s]+");
      String second = args.length > 1 ? args[1] : null;
      if (name.equals("rotatex")) {
        tiltX = degrees(args[0]);
      } else if (name.equals("rotatey")) {
        tiltY = degrees(args[0]);
      } else if (name.equals("perspective")) {
        perspective = length(args[0], w, density);
      } else if (name.equals("translate")) {
        matrix.preTranslate(length(args[0], w, density), second == null ? 0 : length(second, h, density));
      } else if (name.equals("translatex")) {
        matrix.preTranslate(length(args[0], w, density), 0);
      } else if (name.equals("translatey")) {
        matrix.preTranslate(0, length(args[0], h, density));
      } else if (name.equals("rotate")) {
        matrix.preRotate(degrees(args[0]));
      } else if (name.equals("scale")) {
        matrix.preScale(number(args[0]), number(second == null ? args[0] : second));
      } else if (name.equals("scalex")) {
        matrix.preScale(number(args[0]), 1);
      } else if (name.equals("scaley")) {
        matrix.preScale(1, number(args[0]));
      } else if (name.equals("skew")) {
        matrix.preSkew(tangent(args[0]), second == null ? 0 : tangent(second));
      } else if (name.equals("skewx")) {
        matrix.preSkew(tangent(args[0]), 0);
      } else if (name.equals("skewy")) {
        matrix.preSkew(0, tangent(args[0]));
      } else if (name.equals("matrix") && args.length == 6) {
        Matrix step = new Matrix();
        step.setValues(new float[] {
          number(args[0]), number(args[2]), number(args[4]) * density,
          number(args[1]), number(args[3]), number(args[5]) * density,
          0, 0, 1
        });
        matrix.preConcat(step);
      } else {
        Host.unsupported("unsupported value transform: " + name);
      }
    }
    view.setRenderEffect(blur > 0 ? gaussian(blur * density, Shader.TileMode.DECAL) : null);
    view.setRotationX(tiltX);
    view.setRotationY(tiltY);
    view.setCameraDistance(perspective > 0 ? perspective : 1280 * density);
    float[] m = new float[9];
    matrix.getValues(m);
    float a = m[Matrix.MSCALE_X], c = m[Matrix.MSKEW_X], b = m[Matrix.MSKEW_Y], d = m[Matrix.MSCALE_Y];
    boolean sheared = Math.abs(a * c + b * d) > 0.0001f;
    float sx = (float) Math.hypot(a, b);
    float x = sheared ? 0 : m[Matrix.MTRANS_X];
    float y = sheared ? 0 : m[Matrix.MTRANS_Y];
    shear = sheared ? matrix : null;
    view.setTranslationX(view.getTranslationX() - appliedX + x);
    view.setTranslationY(view.getTranslationY() - appliedY + y);
    appliedX = x;
    appliedY = y;
    view.setRotation(sheared ? 0 : (float) Math.toDegrees(Math.atan2(b, a)));
    view.setScaleX(sheared ? 1 : sx);
    view.setScaleY(sheared || sx == 0 ? 1 : (a * d - b * c) / sx);
  }

  int begin(Canvas canvas, View child) {
    int save = mask.isEmpty() ? canvas.save() : canvas.saveLayer(null, null);
    if (shear != null) {
      float x = child.getLeft() + child.getTranslationX() + child.getPivotX();
      float y = child.getTop() + child.getTranslationY() + child.getPivotY();
      canvas.translate(x, y);
      canvas.concat(shear);
      canvas.translate(-x, -y);
    }
    drawShadow(canvas, child);
    if (hidden) {
      Path path;
      if (child.getBackground() instanceof Skin) {
        path = ((Skin) child.getBackground()).outline(child.getWidth(), child.getHeight());
      } else {
        path = new Path();
        float r = radius * child.getResources().getDisplayMetrics().density;
        path.addRoundRect(new RectF(0, 0, child.getWidth(), child.getHeight()), r, r, Path.Direction.CW);
      }
      clip(canvas, child, path);
    }
    Path shape = shape(child);
    if (shape != null) clip(canvas, child, shape);
    drawBackdrop(canvas, child);
    return save;
  }

  private void drawShadow(Canvas canvas, View child) {
    String[] words = shadow.replaceAll("\\([^)]*\\)", "").trim().split("\\s+");
    if (shadow.isEmpty() || words.length < 2 || shadow.startsWith("inset")) return;
    float density = child.getResources().getDisplayMetrics().density;
    int color = 0x66000000;
    int open = shadow.indexOf("rgba(");
    if (open < 0) open = shadow.indexOf("rgb(");
    if (open >= 0) {
      int close = shadow.indexOf(')', open);
      if (close > open) color = Skin.parse(shadow.substring(open, close + 1), color);
    } else {
      for (String word : shadow.split("\\s+")) {
        if (word.startsWith("#")) color = Skin.parse(word, color);
      }
    }
    shadowPaint.setColor(color);
    float blur = words.length > 2 && !words[2].startsWith("#") && !words[2].startsWith("rgb") ? number(words[2]) * density : 0;
    shadowPaint.setMaskFilter(blur > 0 ? new BlurMaskFilter(blur / 2, BlurMaskFilter.Blur.NORMAL) : null);
    Path path = child.getBackground() instanceof Skin
        ? ((Skin) child.getBackground()).outline(child.getWidth(), child.getHeight())
        : new Path();
    path.transform(child.getMatrix());
    path.offset(child.getLeft() + number(words[0]) * density, child.getTop() + number(words[1]) * density);
    canvas.drawPath(path, shadowPaint);
  }

  void end(Canvas canvas, View child, int save) {
    Shader shader = mask.isEmpty() ? null : gradient(child.getWidth(), child.getHeight());
    if (shader != null) {
      maskPaint.setShader(shader);
      maskPaint.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.DST_IN));
      canvas.translate(child.getLeft(), child.getTop());
      canvas.concat(child.getMatrix());
      canvas.drawRect(0, 0, child.getWidth(), child.getHeight(), maskPaint);
    }
    canvas.restoreToCount(save);
  }

  private static void clip(Canvas canvas, View child, Path path) {
    path.transform(child.getMatrix());
    path.offset(child.getLeft(), child.getTop());
    canvas.clipPath(path);
  }

  private Path shape(View view) {
    List<String[]> calls = calls(clip);
    if (calls.isEmpty()) return null;
    String name = calls.get(0)[0];
    String body = calls.get(0)[1].trim();
    float density = view.getResources().getDisplayMetrics().density;
    float w = view.getWidth();
    float h = view.getHeight();
    Path path = new Path();
    if (name.equals("path")) {
      String[] t = body.split(" ");
      if (t[0].equals("evenodd")) path.setFillType(Path.FillType.EVEN_ODD);
      for (int i = 1; i < t.length; i++) {
        if (t[i].equals("M")) path.moveTo(number(t[++i]) * density, number(t[++i]) * density);
        else if (t[i].equals("L")) path.lineTo(number(t[++i]) * density, number(t[++i]) * density);
        else if (t[i].equals("C")) path.cubicTo(number(t[++i]) * density, number(t[++i]) * density,
            number(t[++i]) * density, number(t[++i]) * density, number(t[++i]) * density, number(t[++i]) * density);
        else if (t[i].equals("Z")) path.close();
      }
    } else if (name.equals("ellipse")) {
      String[] parts = (" " + body + " ").split(" at ");
      String[] size = parts[0].trim().split("\\s+");
      String[] at = parts.length > 1 ? parts[1].trim().split("\\s+") : new String[] {"50%", "50%"};
      float rx = length(size[0], w, density), ry = length(size[size.length - 1], h, density);
      float cx = position(at[0], w, density), cy = position(at[at.length - 1], h, density);
      path.addOval(new RectF(cx - rx, cy - ry, cx + rx, cy + ry), Path.Direction.CW);
    } else if (name.equals("circle")) {
      String[] parts = (" " + body + " ").split(" at ");
      float size = (float) (Math.hypot(w, h) / Math.sqrt(2));
      float r = parts[0].trim().isEmpty() ? Math.min(w, h) / 2 : length(parts[0].trim(), size, density);
      float cx = w / 2, cy = h / 2;
      if (parts.length > 1) {
        String[] at = parts[1].trim().split("\\s+");
        cx = position(at[0], w, density);
        if (at.length > 1) cy = position(at[1], h, density);
      }
      path.addCircle(cx, cy, r, Path.Direction.CW);
    } else if (name.equals("inset")) {
      String[] parts = body.split(" round ");
      String[] edges = parts[0].trim().split("\\s+");
      String top = edges[0];
      String right = edges.length > 1 ? edges[1] : top;
      String bottom = edges.length > 2 ? edges[2] : top;
      String left = edges.length > 3 ? edges[3] : right;
      RectF rect = new RectF(length(left, w, density), length(top, h, density),
          w - length(right, w, density), h - length(bottom, h, density));
      float r = parts.length > 1 ? length(parts[1].trim().split("\\s+")[0], w, density) : 0;
      path.addRoundRect(rect, r, r, Path.Direction.CW);
    } else if (name.equals("polygon")) {
      boolean first = true;
      for (String point : body.split(",")) {
        String[] at = point.trim().split("\\s+");
        if (at.length < 2) continue;
        float x = length(at[0], w, density);
        float y = length(at[1], h, density);
        if (first) path.moveTo(x, y);
        else path.lineTo(x, y);
        first = false;
      }
      path.close();
    } else {
      Host.unsupported("unsupported value clipPath: " + name);
      return null;
    }
    return path;
  }

  private Shader gradient(float w, float h) {
    if (!mask.startsWith("linear-gradient(")) return null;
    if (mask.length() < 18 || !mask.endsWith(")")) return null;
    List<String> parts = Skin.splitTopLevel(mask.substring(16, mask.length() - 1), ',');
    if (parts.isEmpty()) return null;
    String head = parts.get(0);
    float angle = 180;
    if (head.startsWith("to ")) {
      angle = head.equals("to top") ? 0 : head.equals("to right") ? 90 : head.equals("to left") ? 270 : 180;
      parts.remove(0);
    } else if (head.endsWith("deg") || head.endsWith("turn") || head.endsWith("rad")) {
      angle = degrees(head);
      parts.remove(0);
    }
    int count = parts.size();
    if (count < 2) return null;
    int[] colors = new int[count];
    float[] stops = new float[count];
    for (int i = 0; i < count; i++) {
      String raw = parts.get(i);
      String colorToken = raw;
      String posToken = "";
      int closeParen = raw.lastIndexOf(')');
      if (raw.contains("(") && closeParen >= 0) {
        colorToken = raw.substring(0, closeParen + 1).trim();
        posToken = raw.substring(closeParen + 1).trim();
      } else {
        String[] stop = raw.split("\\s+");
        colorToken = stop[0];
        if (stop.length > 1) posToken = stop[1];
      }
      colors[i] = Color.alpha(Skin.parse(colorToken, Color.BLACK)) << 24;
      stops[i] = posToken.endsWith("%") ? number(posToken) / 100 : (float) i / (count - 1);
    }
    float dx = (float) Math.sin(Math.toRadians(angle));
    float dy = (float) -Math.cos(Math.toRadians(angle));
    float half = (Math.abs(w * dx) + Math.abs(h * dy)) / 2;
    return new LinearGradient(w / 2 - dx * half, h / 2 - dy * half, w / 2 + dx * half, h / 2 + dy * half,
        colors, stops, Shader.TileMode.CLAMP);
  }

  private static int alpha(String color) {
    if (color.equals("transparent")) return 0;
    if (color.startsWith("#") && color.length() == 5) return Integer.parseInt(color.substring(4), 16) * 17;
    if (color.startsWith("#") && color.length() == 9) return Integer.parseInt(color.substring(7), 16);
    return 255;
  }

  private static List<String[]> calls(String text) {
    List<String[]> out = new ArrayList<>();
    if (text == null || text.isEmpty()) return out;
    int i = 0;
    while (i < text.length()) {
      int open = text.indexOf('(', i);
      if (open < 0) break;
      String name = text.substring(i, open).trim().toLowerCase();
      int depth = 1;
      int j = open + 1;
      while (j < text.length() && depth > 0) {
        char c = text.charAt(j);
        if (c == '(') depth++;
        else if (c == ')') depth--;
        j++;
      }
      if (!name.isEmpty() && depth == 0) {
        out.add(new String[] {name, text.substring(open + 1, j - 1)});
      }
      i = j;
    }
    return out;
  }

  private static float number(String text) {
    try {
      return Float.parseFloat(text.replaceAll("[a-z%]+$", ""));
    } catch (NumberFormatException e) {
      return 0;
    }
  }

  private static float degrees(String text) {
    float value = number(text);
    if (text.endsWith("turn")) return value * 360;
    if (text.endsWith("rad") && !text.endsWith("grad")) return (float) Math.toDegrees(value);
    return value;
  }

  private static float tangent(String text) {
    return (float) Math.tan(Math.toRadians(degrees(text)));
  }

  private static float length(String text, float total, float density) {
    return text.endsWith("%") ? total * number(text) / 100 : number(text) * density;
  }

  private static float position(String text, float total, float density) {
    if (text.equals("center")) return total / 2;
    if (text.equals("left") || text.equals("top")) return 0;
    if (text.equals("right") || text.equals("bottom")) return total;
    return length(text, total, density);
  }
}
