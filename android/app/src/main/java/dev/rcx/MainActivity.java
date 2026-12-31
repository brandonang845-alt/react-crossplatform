package dev.rcx;

import android.app.Activity;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.FrameLayout;
import dev.rcx.modules.Modules;

public class MainActivity extends Activity {
  @Override
  public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
    super.onRequestPermissionsResult(code, permissions, results);
    Modules.onPermissions(code, results);
  }

  @Override
  public boolean onKeyDown(int code, KeyEvent event) {
    if (code != KeyEvent.KEYCODE_VOLUME_DOWN || !CrashReport.enabled(this)) return super.onKeyDown(code, event);
    if (event.getRepeatCount() == 0) CrashReport.show(this);
    return true;
  }

  @Override
  protected void onCreate(Bundle state) {
    super.onCreate(state);
    Host host = new Host(this);
    host.root.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> {
      if (r - l != or - ol || b - t != ob - ot) v.post(() -> host.start(r - l, b - t));
    });
    FrameLayout safeArea = new FrameLayout(this);
    safeArea.addView(host.root, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
    safeArea.setOnApplyWindowInsetsListener((view, insets) -> {
      android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
      view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
      return WindowInsets.CONSUMED;
    });
    setContentView(safeArea);
    int lightBars = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
    getWindow().getInsetsController().setSystemBarsAppearance(lightBars, lightBars);
    CrashReport.showAfterCrash(this);
  }
}
