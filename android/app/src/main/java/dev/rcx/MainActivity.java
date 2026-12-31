package dev.rcx;

import android.app.Activity;
import android.os.Bundle;
import android.view.KeyEvent;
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
    setContentView(host.root);
    CrashReport.showAfterCrash(this);
  }
}
