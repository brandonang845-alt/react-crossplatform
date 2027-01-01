package dev.rcx;

import android.app.Activity;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.Intent;
import android.net.Uri;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.graphics.Typeface;
import android.text.Editable;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.style.AbsoluteSizeSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.StrikethroughSpan;
import android.text.style.StyleSpan;
import android.text.style.UnderlineSpan;
import android.text.TextWatcher;
import android.util.Base64;
import android.util.LruCache;
import android.util.SparseArray;
import android.util.TypedValue;
import android.view.Choreographer;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import dev.rcx.modules.Modules;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.HashSet;
import java.util.Set;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

public class Host {
  static {
    System.loadLibrary("rcx");
  }

  private final Context context;
  private final Modules modules;
  private final float density;
  private final SparseArray<View> views = new SparseArray<>();
  private final Handler main = new Handler(Looper.getMainLooper());
  private final Handler background;
  private final ExecutorService loader = Executors.newFixedThreadPool(3);
  private final Set<Integer> scrollers = new HashSet<>();
  private final Set<Integer> pendingScrolls = new HashSet<>();
  private boolean scrollFlushScheduled;
  private final SparseArray<String> skinKeys = new SparseArray<>();
  private final SparseArray<Integer> nodeStates = new SparseArray<>();
  private final java.util.Map<String, Typeface> customFonts = new java.util.HashMap<>();
  private final LruCache<String, Bitmap> images = new LruCache<String, Bitmap>(32 * 1024 * 1024) {
    @Override
    protected int sizeOf(String key, Bitmap bitmap) {
      return bitmap.getByteCount();
    }
  };
  private volatile long handle;
  private boolean applying;
  public final Box root;

  public Host(Activity context) {
    this.context = context;
    modules = new Modules(context, this::reply);
    density = context.getResources().getDisplayMetrics().density;
    HandlerThread thread = new HandlerThread("rcx-background");
    thread.start();
    background = new Handler(thread.getLooper());
    root = new Box(context);
    views.put(0, root);
  }

  public void start(int width, int height) {
    if (handle == 0) {
      handle = nativeStart(asset("main.js"), asset("background.js"), width / density, height / density);
    } else {
      nativeResize(handle, width / density, height / density);
    }
    syncViewportPrefs();
  }

  private byte[] asset(String name) {
    try (InputStream in = context.getAssets().open(name)) {
      return in.readAllBytes();
    } catch (IOException error) {
      throw new IllegalStateException(error);
    }
  }

  private byte[] fetchStylesheet(String url) {
    if (url == null || url.isEmpty() || url.startsWith("http://") || url.startsWith("https://")) return null;
    String clean = url.startsWith("/") ? url.substring(1) : url;
    try (InputStream in = context.getAssets().open(clean)) {
      return in.readAllBytes();
    } catch (IOException ignored) {
      return null;
    }
  }

  private void registerFont(String family, String src, String weight, String style) {
    if (family == null || family.isEmpty() || src == null || src.isEmpty()) return;
    String key = family.replace("\"", "").replace("'", "").trim();
    if (key.isEmpty() || customFonts.containsKey(key)) return;
    int urlIdx = src.indexOf("url(");
    if (urlIdx < 0) return;
    int closeIdx = src.indexOf(')', urlIdx + 4);
    if (closeIdx <= urlIdx + 4) return;
    String path = src.substring(urlIdx + 4, closeIdx).trim().replace("\"", "").replace("'", "");
    if (path.startsWith("/")) path = path.substring(1);
    if (path.isEmpty() || path.startsWith("http://") || path.startsWith("https://")) return;
    try {
      Typeface tf = Typeface.createFromAsset(context.getAssets(), path);
      if (tf != null) customFonts.put(key, tf);
    } catch (RuntimeException ignored) {

    }
  }

  private static String string(byte[] bytes) {
    return new String(bytes, StandardCharsets.UTF_8);
  }

  private void emit(int id, String name, String json) {
    if (!applying && handle != 0) nativeEvent(handle, id, name.getBytes(StandardCharsets.UTF_8), json.getBytes(StandardCharsets.UTF_8));
  }

  private void reply(boolean onBackground, int call, String replies) {
    (onBackground ? background : main).post(() -> {
      if (handle == 0) reply(onBackground, call, replies);
      else nativeReply(handle, onBackground, call, replies.getBytes(StandardCharsets.UTF_8));
    });
  }

  byte[] invoke(boolean onBackground, int call, byte[] module, byte[] method, byte[] args) {
    String mod = string(module);
    String fn = string(method);
    String payload = string(args);
    if ("$system".equals(mod) && "openUrl".equals(fn)) {
      main.post(() -> {
        Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(payload));
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
          context.startActivity(intent);
        } catch (RuntimeException error) {
          android.util.Log.w("rcx", "cannot open " + payload, error);
        }
      });
      return "[[0,null]]".getBytes(StandardCharsets.UTF_8);
    }
    return modules.invoke(onBackground, call, mod, fn, payload).getBytes(StandardCharsets.UTF_8);
  }

  void releaseRef(String module, String id) {
    try {
      modules.releaseRef(id);
    } catch (Exception ignored) {
    }
  }

  Object callRef(String module, String id, String method, Object[] args) {
    try {
      return modules.callRefDirect(id, method, args);
    } catch (Exception error) {
      throw new RuntimeException(error);
    }
  }

  void post(boolean onBackground, long task) {
    (onBackground ? background : main).post(() -> nativeRun(task));
  }

  void delay(boolean onBackground, int timer, double ms) {
    (onBackground ? background : main).postDelayed(() -> fire(onBackground, timer), (long) ms);
  }

  private void fire(boolean onBackground, int timer) {

    if (handle == 0) (onBackground ? background : main).post(() -> fire(onBackground, timer));
    else nativeFire(handle, onBackground, timer);
  }

  void create(int id, byte[] type) {
    View view;
    switch (string(type)) {
      case "scroll": {
        ScrollView scroll = new ScrollView(context);
        scroll.addView(new Box(context));
        scroll.setOnScrollChangeListener((v, x, y, oldX, oldY) -> scrolled(id));
        view = scroll;
        break;
      }
      case "image":
        view = new Picture(context);
        break;
      case "webview": {
        WebView web = new WebView(context);
        web.getSettings().setJavaScriptEnabled(true);
        web.setWebViewClient(new WebViewClient() {
          @Override
          public void onPageFinished(WebView v, String url) {
            emit(id, "load", JSONObject.quote(url == null ? "" : url));
          }
        });
        view = web;
        break;
      }
      case "text":
        view = new TextView(context);
        break;
      case "textbox": {
        EditText input = new EditText(context);
        input.addTextChangedListener(new TextWatcher() {
          public void beforeTextChanged(CharSequence s, int a, int b, int c) {}

          public void onTextChanged(CharSequence s, int a, int b, int c) {}

          public void afterTextChanged(Editable s) {
            emit(id, "change", JSONObject.quote(s.toString()));
          }
        });
        view = input;
        break;
      }
      default:
        view = new Box(context);
    }
    views.put(id, view);
  }

  private void scrolled(int id) {

    if (handle == 0) {
      main.post(() -> scrolled(id));
      return;
    }
    if (!pendingScrolls.add(id) && scrollFlushScheduled) return;
    if (scrollFlushScheduled) return;
    scrollFlushScheduled = true;
    Choreographer.getInstance().postFrameCallback(frame -> flushScrolls());
  }

  private void flushScrolls() {
    scrollFlushScheduled = false;
    if (handle == 0 || pendingScrolls.isEmpty()) {
      pendingScrolls.clear();
      return;
    }
    if (Effects.hasBackdrop()) Effects.refresh();
    Integer[] ids = pendingScrolls.toArray(new Integer[0]);
    pendingScrolls.clear();
    for (int id : ids) {
      View view = views.get(id);
      if (view == null || !scrollers.contains(id)) continue;
      ViewGroup.LayoutParams lp = view.getLayoutParams();
      float width = (view.getWidth() > 0 ? view.getWidth() : (lp != null && lp.width > 0 ? lp.width : 0)) / density;
      float height = (view.getHeight() > 0 ? view.getHeight() : (lp != null && lp.height > 0 ? lp.height : 0)) / density;
      String json = "{\"x\":" + view.getScrollX() / density + ",\"y\":" + view.getScrollY() / density + ",\"width\":" + width + ",\"height\":" + height + "}";
      nativeEvent(handle, id, "scroll".getBytes(StandardCharsets.UTF_8), json.getBytes(StandardCharsets.UTF_8));
    }
  }

  private void load(Picture view, String src) {
    if (src.equals(view.getTag())) return;
    view.setTag(src);
    view.show(images.get(src));
    if (src.isEmpty() || images.get(src) != null) return;
    loader.execute(() -> {
      try {
        byte[] data;
        if (src.startsWith("data:")) {
          data = Base64.decode(src.substring(src.indexOf(',') + 1), Base64.DEFAULT);
        } else {
          try (InputStream in = new URL(src).openStream()) {
            data = in.readAllBytes();
          }
        }
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(data, 0, data.length, options);
        options.inSampleSize = 1;
        while (Math.max(options.outWidth, options.outHeight) / options.inSampleSize > 2048) options.inSampleSize *= 2;
        options.inJustDecodeBounds = false;
        Bitmap bitmap = BitmapFactory.decodeByteArray(data, 0, data.length, options);
        if (bitmap == null) return;
        main.post(() -> {
          images.put(src, bitmap);
          if (src.equals(view.getTag())) view.show(bitmap);
        });
      } catch (IOException | IllegalArgumentException error) {
        android.util.Log.w("rcx", "image failed", error);
      }
    });
  }

  private static String roleClass(String role) {
    switch (role) {
      case "button":
      case "imagebutton":
        return Button.class.getName();
      case "image":
        return ImageView.class.getName();
      case "checkbox":
        return CheckBox.class.getName();
      case "switch":
        return Switch.class.getName();
      case "text":
      case "header":
        return TextView.class.getName();
      default:
        return null;
    }
  }

  private void applyAccessibility(View view, JSONObject props, boolean disabled) {
    String label = props.optString("accessibilityLabel", "");
    String hint = props.optString("accessibilityHint", "");
    String role = props.optString("accessibilityRole", "");
    String liveRegion = props.optString("accessibilityLiveRegion", "");
    String importance = props.optString("importantForAccessibility", "");
    boolean hidden = props.optBoolean("accessibilityElementsHidden", false);
    boolean hasAccessible = props.has("accessible");
    boolean accessible = props.optBoolean("accessible", true);
    JSONObject state = props.optJSONObject("accessibilityState");
    JSONObject value = props.optJSONObject("accessibilityValue");

    if (!label.isEmpty()) view.setContentDescription(label);
    else if (props.has("accessibilityLabel")) view.setContentDescription(null);

    if (hidden || "no-hide-descendants".equals(importance)) {
      view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
    } else if ("no".equals(importance) || (hasAccessible && !accessible)) {
      view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
    } else if ("yes".equals(importance) || (hasAccessible && accessible)) {
      view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
    } else {
      view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_AUTO);
    }

    if ("polite".equals(liveRegion)) {
      view.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
    } else if ("assertive".equals(liveRegion)) {
      view.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_ASSERTIVE);
    } else if (props.has("accessibilityLiveRegion")) {
      view.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_NONE);
    }

    if (role.isEmpty() && hint.isEmpty() && state == null && value == null) {
      view.setAccessibilityDelegate(null);
      return;
    }

    view.setAccessibilityDelegate(new View.AccessibilityDelegate() {
      @Override
      public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info) {
        super.onInitializeAccessibilityNodeInfo(host, info);
        String className = roleClass(role);
        if (className != null) info.setClassName(className);
        if ("header".equals(role)) info.setHeading(true);
        if (!hint.isEmpty()) info.setHintText(hint);
        info.setEnabled(!disabled);
        if (state != null) {
          if (state.has("selected")) info.setSelected(state.optBoolean("selected"));
          if (state.has("checked")) {
            info.setCheckable(true);
            info.setChecked(state.optBoolean("checked"));
          }
          if (state.has("disabled")) info.setEnabled(!state.optBoolean("disabled"));
        }
        if (value != null) {
          String text = value.optString("text", "");
          if (!text.isEmpty()) info.setStateDescription(text);
          else if (value.has("now")) info.setStateDescription(String.valueOf(value.opt("now")));
        }
      }
    });
  }

  private static int color(JSONObject props, String key, int fallback) {
    String value = props.optString(key);
    if (value.length() != 9) return fallback;
    long rgba = Long.parseLong(value.substring(1), 16);
    return Color.argb((int) (rgba & 255), (int) (rgba >> 24 & 255), (int) (rgba >> 16 & 255), (int) (rgba >> 8 & 255));
  }

  private void feedback(View view, boolean pressable, float radius) {
    if (!pressable) {
      view.setForeground(null);
      return;
    }
    if (!(view.getForeground() instanceof RippleDrawable)) {
      GradientDrawable mask = new GradientDrawable();
      mask.setColor(Color.WHITE);
      view.setForeground(new RippleDrawable(ColorStateList.valueOf(0x33000000), null, mask));
    }
    RippleDrawable ripple = (RippleDrawable) view.getForeground();
    ((GradientDrawable) ripple.findDrawableByLayerId(android.R.id.mask)).setCornerRadius(radius);
  }

  void update(int id, byte[] json) throws JSONException {
    View view = views.get(id);
    Set<String> read = new HashSet<>();
    JSONObject props = new JSONObject(string(json)) {
      @Override
      public Object opt(String name) {
        read.add(name);
        return super.opt(name);
      }

      @Override
      public boolean has(String name) {
        read.add(name);
        return super.has(name);
      }
    };
    applying = true;
    if (!(view instanceof WebView)) {
      String skinKey = props.optString("backgroundColor") + "|"
          + props.optString("backgroundImage") + "|"
          + props.optString("borderRadius") + "|"
          + props.optString("borderTopLeftRadius") + "|"
          + props.optString("borderTopRightRadius") + "|"
          + props.optString("borderBottomRightRadius") + "|"
          + props.optString("borderBottomLeftRadius") + "|"
          + props.optString("borderWidth") + "|"
          + props.optString("borderTopWidth") + "|"
          + props.optString("borderRightWidth") + "|"
          + props.optString("borderBottomWidth") + "|"
          + props.optString("borderLeftWidth") + "|"
          + props.optString("borderColor") + "|"
          + props.optString("borderTopColor") + "|"
          + props.optString("borderRightColor") + "|"
          + props.optString("borderBottomColor") + "|"
          + props.optString("borderLeftColor");
      if (!skinKey.equals(skinKeys.get(id))) {
        skinKeys.put(id, skinKey);
        view.setBackground(new Skin(props, density));
      }
    }
    view.setAlpha((float) props.optDouble("opacity", 1));
    float zIndex = (float) props.optDouble("zIndex", 0);
    view.setTranslationZ(zIndex * density);
    boolean clipHidden = "hidden".equals(props.optString("overflow"));
    if (view instanceof ViewGroup && !(view instanceof ScrollView) && !(view instanceof HorizontalScrollView)) {
      ((ViewGroup) view).setClipChildren(clipHidden);
    }
    Effects.set(view, props.optString("transform"), props.optString("clipPath"), props.optString("maskImage"),
        clipHidden, (float) props.optDouble("borderRadius", 0),
        props.optString("transformOrigin"), props.optString("boxShadow"),
        props.optString("filter"), props.optString("backdropFilter"));
    view.setVisibility("none".equals(props.optString("display")) ? View.GONE : View.VISIBLE);

    JSONObject a11yState = props.optJSONObject("accessibilityState");
    boolean disabled = props.optBoolean("disabled", false) || (a11yState != null && a11yState.optBoolean("disabled", false));
    view.setEnabled(!disabled);
    boolean pressable = !disabled && props.optBoolean("pressable");
    view.setOnClickListener(pressable ? v -> emit(id, "press", "null") : null);
    view.setClickable(pressable || view instanceof EditText || view instanceof WebView);
    feedback(view, pressable, (float) props.optDouble("borderRadius", 0) * density);
    view.setOnTouchListener(!pressable ? null : (v, event) -> {
      int action = event.getActionMasked();
      if (action == android.view.MotionEvent.ACTION_DOWN) setNodeStateFlag(id, STATE_ACTIVE, true);
      else if (action == android.view.MotionEvent.ACTION_UP || action == android.view.MotionEvent.ACTION_CANCEL) setNodeStateFlag(id, STATE_ACTIVE, false);
      return false;
    });
    if (view instanceof EditText) view.setOnFocusChangeListener((v, focused) -> setNodeStateFlag(id, STATE_FOCUS, focused));
    if (props.optBoolean("scrollable")) scrollers.add(id);
    else scrollers.remove(id);
    if (view instanceof ScrollView || view instanceof HorizontalScrollView) {
      boolean wantsHorizontal = props.optBoolean("horizontal", false);
      boolean isHorizontal = view instanceof HorizontalScrollView;
      if (wantsHorizontal != isHorizontal) {
        ViewGroup oldParent = (ViewGroup) view.getParent();
        int idx = oldParent != null ? oldParent.indexOfChild(view) : -1;
        View childBox = ((ViewGroup) view).getChildAt(0);
        ((ViewGroup) view).removeViewAt(0);
        View nextScroll;
        if (wantsHorizontal) {
          HorizontalScrollView hs = new HorizontalScrollView(context);
          hs.addView(childBox);
          hs.setOnScrollChangeListener((v, x, y, oldX, oldY) -> scrolled(id));
          nextScroll = hs;
        } else {
          ScrollView vs = new ScrollView(context);
          vs.addView(childBox);
          vs.setOnScrollChangeListener((v, x, y, oldX, oldY) -> scrolled(id));
          nextScroll = vs;
        }
        nextScroll.setLayoutParams(view.getLayoutParams());
        nextScroll.setX(view.getX());
        nextScroll.setY(view.getY());
        if (oldParent != null) {
          oldParent.removeViewAt(idx);
          oldParent.addView(nextScroll, idx);
        }
        views.put(id, nextScroll);
        view = nextScroll;
      }
    }

    if (view instanceof Picture) {
      ((Picture) view).fit(props.optString("objectFit"));
      load((Picture) view, props.optString("src"));
    }
    if (view instanceof WebView) {
      WebView web = (WebView) view;
      web.getSettings().setJavaScriptEnabled(props.optBoolean("javaScriptEnabled", true));
      String html = props.optString("html", "");
      String src = props.optString("src", "");
      String tag = !html.isEmpty() ? "html:" + src + "\0" + html : "src:" + src;
      if (!tag.equals(web.getTag())) {
        web.setTag(tag);
        if (!html.isEmpty()) web.loadDataWithBaseURL(src.isEmpty() ? null : src, html, "text/html", "UTF-8", null);
        else if (!src.isEmpty()) web.loadUrl(src);
      }
    }
    if (view instanceof TextView) {
      TextView text = (TextView) view;
      String face = props.optString("fontFamily").split(",")[0].replace("\"", "").trim();
      double line = props.optDouble("lineHeight", 0);
      if (line > 0) {
        double size = props.optDouble("fontSize", 16);
        float target = (float) ((line < 4 ? line * size : line) * density);
        text.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, (float) size * density);
        text.setLineSpacing(target - text.getPaint().getFontMetricsInt(null), 1);
      } else {
        text.setLineSpacing(0, 1);
      }
      JSONArray runs = view instanceof EditText ? null : props.optJSONArray("runs");
      if (runs != null && runs.length() > 0) {
        SpannableStringBuilder builder = new SpannableStringBuilder();
        for (int i = 0; i < runs.length(); i++) {
          JSONObject run = runs.optJSONObject(i);
          if (run == null) continue;
          int start = builder.length();
          String piece = run.optString("text", "");
          builder.append(piece);
          int end = builder.length();
          if (run.has("color")) {
            builder.setSpan(new ForegroundColorSpan(color(run, "color", Color.BLACK)), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          }
          if (run.has("fontSize")) {
            builder.setSpan(new AbsoluteSizeSpan((int) (run.optDouble("fontSize", 16) * density)), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          }
          boolean bold = run.optInt("fontWeight", 400) >= 600;
          boolean italic = "italic".equals(run.optString("fontStyle"));
          String family = props.optString("fontFamily");
          if (!family.isEmpty()) builder.setSpan(new android.text.style.TypefaceSpan(family.split(",")[0].replace("\"", "").trim()), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          if (run.has("letterSpacing")) text.setLetterSpacing((float) (run.optDouble("letterSpacing", 0) / run.optDouble("fontSize", 16)));
          if (bold && italic) {
            builder.setSpan(new StyleSpan(Typeface.BOLD_ITALIC), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          } else if (bold) {
            builder.setSpan(new StyleSpan(Typeface.BOLD), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          } else if (italic) {
            builder.setSpan(new StyleSpan(Typeface.ITALIC), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          }
          String decoration = run.optString("textDecorationLine");
          if (decoration.contains("underline")) {
            builder.setSpan(new UnderlineSpan(), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          }
          if (decoration.contains("line-through")) {
            builder.setSpan(new StrikethroughSpan(), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          }
        }
        text.setText(builder);
      } else {
        String next = props.optString(view instanceof EditText ? "value" : "text");
        if (!text.getText().toString().equals(next)) {
          text.setText(next);
          if (view instanceof EditText) ((EditText) view).setSelection(next.length());
        }
      }
      text.setHint(props.optString("placeholder"));
      text.setTextColor(color(props, "color", Color.BLACK));
      text.setTextSize(TypedValue.COMPLEX_UNIT_DIP, (float) props.optDouble("fontSize", 16));
      Typeface custom = face.isEmpty() ? null : customFonts.get(face);
      text.setTypeface(custom != null ? custom : (face.isEmpty() ? null : android.graphics.Typeface.create(face, 0)), props.optInt("fontWeight", 400) >= 600 ? 1 : 0);
      String align = props.optString("textAlign");
      int horizontal = align.equals("center") ? Gravity.CENTER_HORIZONTAL : align.equals("right") ? Gravity.END : Gravity.START;
      text.setGravity(horizontal | (view instanceof EditText ? Gravity.CENTER_VERTICAL : Gravity.TOP));
      if (view instanceof EditText) {
        boolean multiline = props.optBoolean("multiline", false);
        text.setSingleLine(!multiline);
        int pad = (int) (props.optDouble("paddingLeft", 0) * density);
        text.setPadding(pad, 0, pad, 0);
      }
    }
    applyAccessibility(view, props, disabled);
    applying = false;
    JSONArray unhandled = props.getJSONArray("unhandled");
    for (int i = 0; i < unhandled.length(); i++) {
      String key = unhandled.getString(i);
      if (!read.contains(key)) android.util.Log.d("rcx", "Ignored key on " + view.getClass().getSimpleName() + ": " + key);
    }
  }

  private ViewGroup container(int id) {
    View view = views.get(id);
    return (view instanceof ScrollView || view instanceof HorizontalScrollView) ? (ViewGroup) ((ViewGroup) view).getChildAt(0) : (ViewGroup) view;
  }

  void insert(int parent, int child, int index) {
    View view = views.get(child);
    if (view.getParent() != null) ((ViewGroup) view.getParent()).removeView(view);
    container(parent).addView(view, index);
  }

  void remove(int id) {
    View view = views.get(id);
    if (view.getParent() != null) ((ViewGroup) view.getParent()).removeView(view);
    views.remove(id);
    scrollers.remove(id);
    pendingScrolls.remove(id);
    skinKeys.remove(id);
    nodeStates.remove(id);
  }

  void frame(int id, float x, float y, float width, float height, float contentWidth, float contentHeight) {
    View view = views.get(id);
    if (view == null) return;
    int w = Math.round(width * density);
    int h = Math.round(height * density);
    float px = x * density;
    float py = y * density;
    ViewGroup.LayoutParams lp = view.getLayoutParams();
    boolean resized = lp == null || lp.width != w || lp.height != h;
    boolean moved = view.getX() != px || view.getY() != py;
    boolean needsLayout = resized;
    if (resized) {
      view.setLayoutParams(new ViewGroup.LayoutParams(w, h));
    }
    if (moved) {
      view.setX(px);
      view.setY(py);
    }
    if (resized || moved) {
      Effects.placed(view);
    }
    if (view instanceof ScrollView) {
      ViewGroup content = container(id);
      int ch = Math.max(h, Math.round(contentHeight * density));
      ViewGroup.LayoutParams clp = content.getLayoutParams();
      if (clp == null || clp.width != w || clp.height != ch) {
        content.setLayoutParams(new ScrollView.LayoutParams(w, ch));
        needsLayout = true;
      }
    } else if (view instanceof HorizontalScrollView) {
      ViewGroup content = container(id);
      int cw = Math.max(w, Math.round(contentWidth * density));
      ViewGroup.LayoutParams clp = content.getLayoutParams();
      if (clp == null || clp.width != cw || clp.height != h) {
        content.setLayoutParams(new HorizontalScrollView.LayoutParams(cw, h));
        needsLayout = true;
      }
    }
    if (needsLayout) {
      view.requestLayout();
    }
    if (resized && (view instanceof ScrollView || view instanceof HorizontalScrollView)) scrolled(id);
  }

  float[] measure(int id, float maxWidth) {
    View view = views.get(id);
    int limit = View.MeasureSpec.makeMeasureSpec((int) (maxWidth * density), View.MeasureSpec.AT_MOST);
    view.setLayoutParams(new ViewGroup.LayoutParams(-2, -2));
    view.measure(limit, View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
    return new float[] {view.getMeasuredWidth() / density, view.getMeasuredHeight() / density};
  }

  private native long nativeStart(byte[] main, byte[] background, float width, float height);
  private native void nativeRun(long task);
  private native void nativeFire(long handle, boolean onBackground, int timer);
  private native void nativeEvent(long handle, int id, byte[] name, byte[] json);
  private native void nativeReply(long handle, boolean onBackground, int call, byte[] replies);
  public int createBuffer(int size) {
    return nativeCreateBuffer(handle, size);
  }

  public ByteBuffer buffer(int id) {
    return nativeBuffer(handle, id);
  }

  public void retainBuffer(int id) {
    nativeRetainBuffer(handle, id);
  }

  public void releaseBuffer(int id) {
    nativeReleaseBuffer(handle, id);
  }

  public static final int STATE_NONE = 0;
  public static final int STATE_ACTIVE = 1 << 0;
  public static final int STATE_FOCUS = 1 << 1;
  public static final int STATE_DISABLED = 1 << 2;
  public static final int STATE_HOVER = 1 << 3;
  public static final int STATE_CHECKED = 1 << 4;

  public void syncViewportPrefs() {
    if (handle == 0) return;
    android.content.res.Configuration cfg = context.getResources().getConfiguration();
    int night = cfg.uiMode & android.content.res.Configuration.UI_MODE_NIGHT_MASK;
    setDarkMode(night == android.content.res.Configuration.UI_MODE_NIGHT_YES);
    float animScale = android.provider.Settings.Global.getFloat(
        context.getContentResolver(), android.provider.Settings.Global.ANIMATOR_DURATION_SCALE, 1.0f);
    boolean reducedMotion = animScale == 0.0f;
    float fontScale = cfg.fontScale > 0.0f ? cfg.fontScale : 1.0f;
    nativeSetViewportPrefs(handle, reducedMotion, false, false, fontScale);
  }

  public void setDarkMode(boolean dark) {
    if (handle != 0) nativeSetDarkMode(handle, dark);
  }

  public void setNodeState(int id, int state) {
    nodeStates.put(id, state);
    if (handle != 0) nativeSetNodeState(handle, id, state);
  }

  public void setNodeStateFlag(int id, int flag, boolean on) {
    int prev = nodeStates.get(id, 0);
    int next = on ? (prev | flag) : (prev & ~flag);
    if (next == prev) return;
    setNodeState(id, next);
  }

  private native void nativeSetDarkMode(long handle, boolean dark);
  private native void nativeSetViewportPrefs(long handle, boolean reducedMotion, boolean canHover, boolean finePointer, float fontScale);
  private native void nativeSetNodeState(long handle, int id, int state);
  private native void nativeResize(long handle, float width, float height);
  private native int nativeCreateBuffer(long handle, int size);
  private native ByteBuffer nativeBuffer(long handle, int id);
  private native void nativeRetainBuffer(long handle, int id);
  private native void nativeReleaseBuffer(long handle, int id);
}
