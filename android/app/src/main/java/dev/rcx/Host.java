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
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.ScrollView;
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
  private final Set<Integer> forcedScrolls = new HashSet<>();
  private boolean scrollFlushScheduled;
  private final SparseArray<Float> scrollEventSteps = new SparseArray<>();
  private final SparseArray<Float> lastScrollOffsets = new SparseArray<>();
  private final SparseArray<String> skinKeys = new SparseArray<>();
  private final SparseArray<Integer> nodeStates = new SparseArray<>();
  private final java.util.Map<String, Typeface> customFonts = new java.util.HashMap<>();
  private final java.util.Map<String, Typeface> typefaceCache = new java.util.HashMap<>();
  private static final byte[] SCROLL_EVENT_BYTES = "scroll".getBytes(StandardCharsets.UTF_8);
  private final LruCache<String, Bitmap> images = new LruCache<String, Bitmap>(32 * 1024 * 1024) {
    @Override
    protected int sizeOf(String key, Bitmap bitmap) {
      return bitmap.getByteCount();
    }
  };
  private volatile long handle;
  private boolean applying;
  private final Set<View> blended = java.util.Collections.newSetFromMap(new java.util.WeakHashMap<>());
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

  private static final Set<String> loggedUnsupported = java.util.Collections.synchronizedSet(new HashSet<>());

  private static void configureScroll(ViewGroup scroll) {
    scroll.setClipChildren(true);
    scroll.setClipToPadding(true);
    scroll.setClipToOutline(true);
  }

  static void unsupported(String message) {
    if (loggedUnsupported.add(message)) {
      android.util.Log.w("rcx", message);
    }
  }

  private static String one(JSONObject props, String key, String fallback, String... accepted) {
    String value = props.optString(key, fallback);
    if (value.isEmpty() || value.equals(fallback)) return fallback;
    for (String option : accepted) {
      if (option.equals(value)) return value;
    }
    unsupported("unsupported value " + key + ": " + value);
    return fallback;
  }

  private float length(JSONObject props, String key) {
    if (!props.has(key) || "normal".equals(props.optString(key))) return 0;
    double value = props.optDouble(key);
    if (Double.isNaN(value)) unsupported("unsupported value " + key + ": " + props.optString(key));
    return Double.isNaN(value) ? 0 : (float) value * density;
  }

  private void textStyles(TextView text, JSONObject props) {
    String space = one(props, "whiteSpace", "normal", "nowrap", "pre-wrap");
    String overflow = one(props, "textOverflow", "clip", "ellipsis");
    if (!(text instanceof EditText)) {
      boolean single = space.equals("nowrap");
      text.setMaxLines(single ? 1 : Integer.MAX_VALUE);
      text.setHorizontallyScrolling(single);
      text.setEllipsize(single && overflow.equals("ellipsis") ? android.text.TextUtils.TruncateAt.END : null);
    }
    text.getPaint().setWordSpacing(length(props, "wordSpacing"));
    float indent = length(props, "textIndent");
    if (text instanceof EditText) {
      Editable editable = ((EditText) text).getText();
      for (Object old : editable.getSpans(0, editable.length(), android.text.style.LeadingMarginSpan.Standard.class)) editable.removeSpan(old);
      if (indent != 0) editable.setSpan(new android.text.style.LeadingMarginSpan.Standard((int) indent, 0), 0, editable.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
    } else if (indent != 0) {
      SpannableStringBuilder indented = new SpannableStringBuilder(text.getText());
      for (Object old : indented.getSpans(0, indented.length(), android.text.style.LeadingMarginSpan.Standard.class)) indented.removeSpan(old);
      indented.setSpan(new android.text.style.LeadingMarginSpan.Standard((int) indent, 0), 0, indented.length(), Spanned.SPAN_INCLUSIVE_INCLUSIVE);
      text.setText(indented);
    }
    String shadow = props.optString("textShadow", "none").trim();
    if (shadow.isEmpty() || shadow.equals("none")) {
      text.setShadowLayer(0, 0, 0, 0);
      return;
    }
    int color = Color.BLACK;
    java.util.regex.Matcher rgba = java.util.regex.Pattern.compile("rgba?\\(([^)]*)\\)").matcher(shadow);
    if (rgba.find()) {
      String[] c = rgba.group(1).split(",");
      float alpha = c.length > 3 ? Float.parseFloat(c[3].trim()) : 1;
      color = Color.argb((int) (alpha * 255), Integer.parseInt(c[0].trim()), Integer.parseInt(c[1].trim()), Integer.parseInt(c[2].trim()));
      shadow = rgba.replaceAll("").trim();
    }
    java.util.List<Float> sizes = new java.util.ArrayList<>();
    for (String word : shadow.split("\\s+")) {
      if (word.startsWith("#")) color = Skin.parse(word, color);
      else if (word.matches("-?[0-9.]+(px)?")) sizes.add(Float.parseFloat(word.replace("px", "")) * density);
      else unsupported("unsupported value textShadow: " + word);
    }
    if (sizes.size() < 2) return;
    float blur = sizes.size() > 2 ? sizes.get(2) : 0;
    text.setShadowLayer(Math.max(0.01f, blur), sizes.get(0), sizes.get(1), color);
  }

  private void blend(View view, JSONObject props) {
    String mode = props.optString("mixBlendMode", "normal");
    if (mode.isEmpty() || mode.equals("normal")) {
      if (blended.remove(view)) view.setLayerType(View.LAYER_TYPE_NONE, null);
      return;
    }
    try {
      android.graphics.Paint paint = new android.graphics.Paint();
      paint.setBlendMode(android.graphics.BlendMode.valueOf(mode.replace('-', '_').toUpperCase(java.util.Locale.ROOT)));
      view.setLayerType(View.LAYER_TYPE_HARDWARE, paint);
      blended.add(view);
    } catch (IllegalArgumentException error) {
      unsupported("unsupported value mixBlendMode: " + mode);
    }
  }

  private static String string(byte[] bytes) {
    return new String(bytes, StandardCharsets.UTF_8);
  }

  private void emit(int id, String name, String json) {
    if (!applying && handle != 0) nativeEvent(handle, id, name.getBytes(StandardCharsets.UTF_8), json.getBytes(StandardCharsets.UTF_8));
  }

  private void reply(boolean onBackground, int call, String replies) {
    reply(onBackground, call, replies, 0);
  }

  private void reply(boolean onBackground, int call, String replies, int attempt) {
    Handler target = onBackground ? background : main;
    Runnable task = () -> {
      if (handle == 0) {
        if (attempt < 50) reply(onBackground, call, replies, attempt + 1);
        else android.util.Log.w("rcx", "dropped reply; runtime handle not initialized");
      } else {
        nativeReply(handle, onBackground, call, replies.getBytes(StandardCharsets.UTF_8));
      }
    };
    if (attempt == 0) target.post(task);
    else target.postDelayed(task, 16);
  }

  byte[] invoke(boolean onBackground, int call, byte[] module, byte[] method, byte[] args) {
    String mod = string(module);
    String fn = string(method);
    String payload = string(args);
    if ("$system".equals(mod) && "openUrl".equals(fn)) {
      main.post(() -> {
        Uri uri = Uri.parse(payload);
        String scheme = uri.getScheme() == null ? "" : uri.getScheme().toLowerCase(java.util.Locale.ROOT);
        if (!scheme.equals("http") && !scheme.equals("https") && !scheme.equals("mailto") && !scheme.equals("tel") && !scheme.equals("sms")) {
          android.util.Log.w("rcx", "blocked unsupported URL scheme: " + scheme);
          return;
        }
        Intent intent = new Intent(Intent.ACTION_VIEW, uri);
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
    fire(onBackground, timer, 0);
  }

  private void fire(boolean onBackground, int timer, int attempt) {
    if (handle == 0) {
      if (attempt < 50) (onBackground ? background : main).postDelayed(() -> fire(onBackground, timer, attempt + 1), 16);
      else android.util.Log.w("rcx", "dropped timer " + timer + "; runtime handle not initialized");
    } else {
      nativeFire(handle, onBackground, timer);
    }
  }

  void create(int id, byte[] type) {
    View view;
    switch (string(type)) {
      case "scroll": {
        ScrollView scroll = new ScrollView(context);
        configureScroll(scroll);
        Box inner = new Box(context);
        inner.setClipChildren(true);
        inner.setClipToPadding(true);
        scroll.addView(inner);
        scroll.setOnScrollChangeListener((v, x, y, oldX, oldY) -> scrolled(id));
        view = scroll;
        break;
      }
      case "image":
        view = new Picture(context);
        break;
      case "webview": {
        WebView web = new WebView(context);
        android.webkit.WebSettings settings = web.getSettings();
        settings.setJavaScriptEnabled(false);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);
        web.setWebViewClient(new WebViewClient() {
          @Override
          public boolean shouldOverrideUrlLoading(WebView v, android.webkit.WebResourceRequest request) {
            Uri uri = request.getUrl();
            String scheme = uri != null && uri.getScheme() != null ? uri.getScheme().toLowerCase(java.util.Locale.ROOT) : "";
            return !(scheme.equals("http") || scheme.equals("https") || scheme.equals("about"));
          }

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
    scrolled(id, false);
  }

  private void scrolled(int id, boolean force) {
    if (handle == 0 || !scrollers.contains(id)) return;
    if (force) forcedScrolls.add(id);
    if (!pendingScrolls.add(id) && scrollFlushScheduled) return;
    if (scrollFlushScheduled) return;
    scrollFlushScheduled = true;
    Choreographer.getInstance().postFrameCallback(frame -> flushScrolls());
  }

  private void flushScrolls() {
    scrollFlushScheduled = false;
    if (handle == 0 || pendingScrolls.isEmpty()) {
      pendingScrolls.clear();
      forcedScrolls.clear();
      return;
    }
    if (Effects.hasBackdrop()) Effects.refresh();
    Integer[] ids = pendingScrolls.toArray(new Integer[0]);
    pendingScrolls.clear();
    for (int id : ids) {
      View view = views.get(id);
      if (view == null || !scrollers.contains(id)) continue;
      boolean force = forcedScrolls.remove(id);
      float offset = (view instanceof HorizontalScrollView ? view.getScrollX() : view.getScrollY()) / density;
      float step = scrollEventSteps.get(id, 0f);
      Float previousOffset = lastScrollOffsets.get(id);
      if (!force && step > 0 && previousOffset != null &&
          Math.floor(offset / step) == Math.floor(previousOffset / step)) continue;
      lastScrollOffsets.put(id, offset);
      ViewGroup.LayoutParams lp = view.getLayoutParams();
      float width = (view.getWidth() > 0 ? view.getWidth() : (lp != null && lp.width > 0 ? lp.width : 0)) / density;
      float height = (view.getHeight() > 0 ? view.getHeight() : (lp != null && lp.height > 0 ? lp.height : 0)) / density;
      String json = "{\"x\":" + view.getScrollX() / density + ",\"y\":" + view.getScrollY() / density + ",\"width\":" + width + ",\"height\":" + height + "}";
      nativeEvent(handle, id, SCROLL_EVENT_BYTES, json.getBytes(StandardCharsets.UTF_8));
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
          int comma = src.indexOf(',');
          if (comma < 0) return;
          data = Base64.decode(src.substring(comma + 1), Base64.DEFAULT);
        } else if (src.startsWith("http://") || src.startsWith("https://")) {
          java.net.URLConnection conn = new URL(src).openConnection();
          conn.setConnectTimeout(10000);
          conn.setReadTimeout(15000);
          try (InputStream in = conn.getInputStream()) {
            data = in.readAllBytes();
          }
        } else {
          return;
        }
        if (!src.equals(view.getTag())) return;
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
      case "checkbox":
      case "switch":
        return View.class.getName();
      case "image":
        return ImageView.class.getName();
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
    return Skin.parse(props.optString(key), fallback);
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
    float scrollEventStep = (float) props.optDouble("scrollEventStep", 0);
    Float previousScrollEventStep = scrollEventSteps.get(id);
    if (scrollEventStep > 0) scrollEventSteps.put(id, scrollEventStep);
    else scrollEventSteps.remove(id);
    if (previousScrollEventStep == null || previousScrollEventStep != scrollEventStep) lastScrollOffsets.remove(id);
    applying = true;
    if (view instanceof ScrollView || view instanceof HorizontalScrollView) {
      boolean wantsHorizontal = props.optBoolean("horizontal", false);
      boolean isHorizontal = view instanceof HorizontalScrollView;
      if (wantsHorizontal != isHorizontal) {
        ViewGroup oldParent = (ViewGroup) view.getParent();
        int idx = oldParent != null ? oldParent.indexOfChild(view) : -1;
        View childBox = ((ViewGroup) view).getChildAt(0);
        if (childBox instanceof ViewGroup) {
          ((ViewGroup) childBox).setClipChildren(true);
          ((ViewGroup) childBox).setClipToPadding(true);
        }
        ((ViewGroup) view).removeViewAt(0);
        View nextScroll;
        lastScrollOffsets.remove(id);
        if (wantsHorizontal) {
          HorizontalScrollView hs = new HorizontalScrollView(context);
          configureScroll(hs);
          hs.addView(childBox);
          hs.setOnScrollChangeListener((v, x, y, oldX, oldY) -> scrolled(id));
          nextScroll = hs;
        } else {
          ScrollView vs = new ScrollView(context);
          configureScroll(vs);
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
        skinKeys.remove(id);
        view = nextScroll;
      }
    }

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
          + props.optString("borderLeftColor") + "|"
          + props.optString("borderStyle") + "|"
          + props.optString("borderTopStyle") + "|"
          + props.optString("borderRightStyle") + "|"
          + props.optString("borderBottomStyle") + "|"
          + props.optString("borderLeftStyle") + "|"
          + props.optString("outlineWidth") + "|"
          + props.optString("outlineStyle") + "|"
          + props.optString("outlineColor") + "|"
          + props.optString("outlineOffset");
      if (!skinKey.equals(skinKeys.get(id))) {
        skinKeys.put(id, skinKey);
        view.setBackground(new Skin(props, density));
      }
    }
    float nextAlpha = (float) props.optDouble("opacity", 1);
    if (view.getAlpha() != nextAlpha) view.setAlpha(nextAlpha);
    float nextZ = (float) props.optDouble("zIndex", 0) * density;
    if (view.getTranslationZ() != nextZ) view.setTranslationZ(nextZ);
    boolean clipHidden = "hidden".equals(props.optString("overflow"));
    if (view instanceof ViewGroup && !(view instanceof ScrollView) && !(view instanceof HorizontalScrollView)) {
      ((ViewGroup) view).setClipChildren(clipHidden);
    }
    Effects.set(view, props.optString("transform"), props.optString("clipPath"), props.optString("maskImage"),
        clipHidden, (float) props.optDouble("borderRadius", 0),
        props.optString("transformOrigin"), props.optString("boxShadow"),
        props.optString("filter"), props.optString("backdropFilter"));
    String display = one(props, "display", "flex", "block", "grid", "none");
    String visibility = one(props, "visibility", "visible", "hidden");
    one(props, "overflow", "visible", "hidden", "scroll");
    int nextVis = display.equals("none") ? View.GONE : visibility.equals("hidden") ? View.INVISIBLE : View.VISIBLE;
    if (view.getVisibility() != nextVis) view.setVisibility(nextVis);
    boolean rtl = one(props, "direction", "ltr", "rtl").equals("rtl");
    int nextDir = rtl ? View.TEXT_DIRECTION_RTL : View.TEXT_DIRECTION_LTR;
    if (view.getTextDirection() != nextDir) view.setTextDirection(nextDir);
    blend(view, props);
    Box.order(view, props.optInt("order", 0));

    JSONObject a11yState = props.optJSONObject("accessibilityState");
    boolean disabled = props.optBoolean("disabled", false) || (a11yState != null && a11yState.optBoolean("disabled", false));
    if (view.isEnabled() != !disabled) view.setEnabled(!disabled);
    boolean pressable = !disabled && props.optBoolean("pressable");
    view.setOnClickListener(pressable ? v -> emit(id, "press", "null") : null);
    boolean nextClickable = pressable || view instanceof EditText || view instanceof WebView;
    if (view.isClickable() != nextClickable) view.setClickable(nextClickable);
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
    if (view instanceof Picture) {
      ((Picture) view).fit(one(props, "objectFit", "cover", "contain", "fill"));
      load((Picture) view, props.optString("src"));
    }
    if (view instanceof WebView) {
      WebView web = (WebView) view;
      web.getSettings().setJavaScriptEnabled(props.optBoolean("javaScriptEnabled", false));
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
      int weight = Math.max(1, Math.min(1000, props.optInt("fontWeight", 400)));
      boolean slant = "italic".equals(props.optString("fontStyle"));
      Typeface custom = face.isEmpty() ? null : customFonts.get(face);
      Typeface base = custom != null ? custom : (face.isEmpty() ? Typeface.DEFAULT : Typeface.create(face, Typeface.NORMAL));
      text.setLetterSpacing(0);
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
          int runWeight = Math.max(1, Math.min(1000, run.optInt("fontWeight", weight)));
          boolean italic = run.has("fontStyle") ? "italic".equals(run.optString("fontStyle")) : slant;
          if (run.has("letterSpacing")) {
            final float emSpacing = (float) (run.optDouble("letterSpacing", 0) / Math.max(1.0, run.optDouble("fontSize", props.optDouble("fontSize", 16))));
            builder.setSpan(new android.text.style.MetricAffectingSpan() {
              @Override
              public void updateDrawState(android.text.TextPaint tp) {
                tp.setLetterSpacing(emSpacing);
              }
              @Override
              public void updateMeasureState(android.text.TextPaint tp) {
                tp.setLetterSpacing(emSpacing);
              }
            }, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
          }
          builder.setSpan(new android.text.style.TypefaceSpan(Typeface.create(base, runWeight, italic)), start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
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
      String nextHint = props.optString("placeholder");
      CharSequence currentHint = text.getHint();
      if (!nextHint.equals(currentHint == null ? "" : currentHint.toString())) text.setHint(nextHint);
      int nextColor = color(props, "color", Color.BLACK);
      if (text.getCurrentTextColor() != nextColor) text.setTextColor(nextColor);
      float nextSizePx = (float) props.optDouble("fontSize", 16) * density;
      if (Math.abs(text.getTextSize() - nextSizePx) > 0.01f) text.setTextSize(TypedValue.COMPLEX_UNIT_PX, nextSizePx);
      String tfKey = face + "|" + weight + "|" + slant;
      Typeface resolvedTf = typefaceCache.get(tfKey);
      if (resolvedTf == null) {
        resolvedTf = Typeface.create(base, weight, slant);
        typefaceCache.put(tfKey, resolvedTf);
      }
      if (text.getTypeface() != resolvedTf) text.setTypeface(resolvedTf);
      double line = props.optDouble("lineHeight", 0);
      if (line > 0) {
        double size = props.optDouble("fontSize", 16);
        int nextLineHeight = (int) Math.round((line < 4 ? line * size : line) * density);
        if (text.getLineHeight() != nextLineHeight) text.setLineHeight(nextLineHeight);
      } else if (text.getLineSpacingExtra() != 0f || text.getLineSpacingMultiplier() != 1f) {
        text.setLineSpacing(0, 1);
      }
      String align = one(props, "textAlign", "left", "start", "center", "right", "end");
      one(props, "fontStyle", "normal", "italic");
      int horizontal = align.equals("center") ? Gravity.CENTER_HORIZONTAL : align.equals("right") || align.equals("end") ? Gravity.END : Gravity.START;
      int nextGravity = horizontal | (view instanceof EditText ? Gravity.CENTER_VERTICAL : Gravity.TOP);
      if (text.getGravity() != nextGravity) text.setGravity(nextGravity);
      int pl = inset(props, "Left"), pt = inset(props, "Top"), pr = inset(props, "Right"), pb = inset(props, "Bottom");
      if (text.getPaddingLeft() != pl || text.getPaddingTop() != pt || text.getPaddingRight() != pr || text.getPaddingBottom() != pb) {
        text.setPadding(pl, pt, pr, pb);
      }
      textStyles(text, props);
      if (view instanceof EditText) {
        boolean multiline = props.optBoolean("multiline", false);
        text.setSingleLine(!multiline);
        if (multiline) text.setHorizontallyScrolling("nowrap".equals(props.optString("whiteSpace")));
      }
    }
    applyAccessibility(view, props, disabled);
    applying = false;
    JSONArray unhandled = props.getJSONArray("unhandled");
    for (int i = 0; i < unhandled.length(); i++) {
      String key = unhandled.getString(i);
      if (!read.contains(key)) {
        String message = view.getClass().getSimpleName() + " does not support style " + key;
        unsupported(message);
      }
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
    forcedScrolls.remove(id);
    scrollEventSteps.remove(id);
    lastScrollOffsets.remove(id);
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
    if (resized && (view instanceof ScrollView || view instanceof HorizontalScrollView)) scrolled(id, true);
  }

  private int inset(JSONObject props, String side) {
    double padding = props.optDouble("padding" + side, props.optDouble("padding", 0));
    double border = props.optDouble("border" + side + "Width", props.optDouble("borderWidth", 0));
    return (int) Math.round((padding + border) * density);
  }

  float[] measure(int id, float maxWidth) {
    View view = views.get(id);
    int horizontal = view.getPaddingLeft() + view.getPaddingRight();
    int vertical = view.getPaddingTop() + view.getPaddingBottom();
    int limit = View.MeasureSpec.makeMeasureSpec((int) Math.ceil(maxWidth * density) + horizontal, View.MeasureSpec.AT_MOST);
    view.measure(limit, View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
    float width = (float) Math.ceil((view.getMeasuredWidth() - horizontal) / density);
    float height = (float) Math.ceil((view.getMeasuredHeight() - vertical) / density);
    return new float[] {width, height};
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
