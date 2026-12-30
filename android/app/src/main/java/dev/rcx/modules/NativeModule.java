package dev.rcx.modules;

import android.app.Activity;
import java.util.function.Consumer;
import org.json.JSONArray;

public abstract class NativeModule {
  protected Activity activity;
  Modules owner;

  abstract Runnable invoke(String method, JSONArray args, Reply reply) throws Exception;

  protected void requestPermissions(String[] permissions, Consumer<Boolean> done) {
    owner.requestPermissions(permissions, done);
  }
}
