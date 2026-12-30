package dev.rcx.modules;

import android.app.Activity;
import android.content.pm.PackageManager;
import java.lang.reflect.Method;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.Consumer;
import org.json.JSONArray;
import org.json.JSONObject;

public final class Modules {
  public interface Dispatch {
    void later(boolean background, int call, String replies);
  }

  private static final Map<Integer, Consumer<Boolean>> permissionRequests = new ConcurrentHashMap<>();
  private static final AtomicInteger nextRequest = new AtomicInteger(1);
  private static final AtomicInteger nextRef = new AtomicInteger(1);

  private final Activity activity;
  private final Dispatch dispatch;
  private final Map<String, NativeModule> modules = new ConcurrentHashMap<>();
  private final Map<String, Object> refs = new ConcurrentHashMap<>();
  private final Map<String, Runnable> cancellers = new ConcurrentHashMap<>();

  public Modules(Activity activity, Dispatch dispatch) {
    this.activity = activity;
    this.dispatch = dispatch;
  }

  public String registerRef(Object target) {
    String id = "ref_" + nextRef.getAndIncrement();
    refs.put(id, target);
    return id;
  }

  public Object getRef(String id) {
    return refs.get(id);
  }

  public void releaseRef(String id) {
    if (id != null) refs.remove(id);
  }

  public Object callRefDirect(String id, String methodName, Object[] args) throws Exception {
    Object target = refs.get(id);
    if (target == null) throw new IllegalStateException("Released or unknown native reference: " + id);
    int argCount = args == null ? 0 : args.length;
    for (Method m : target.getClass().getMethods()) {
      if (m.getName().equals(methodName) && m.getParameterCount() == argCount) {
        return m.invoke(target, args);
      }
    }
    throw new NoSuchMethodException(target.getClass().getSimpleName() + "." + methodName);
  }

  private Object callRef(String id, String methodName, JSONArray payload) throws Exception {
    Object target = refs.get(id);
    if (target == null) throw new IllegalStateException("Released or unknown native reference: " + id);
    int argCount = payload.length() - 2;
    Object[] args = new Object[argCount];
    for (int i = 0; i < argCount; i++) {
      args[i] = payload.isNull(i + 2) ? null : payload.get(i + 2);
    }
    for (Method m : target.getClass().getMethods()) {
      if (m.getName().equals(methodName) && m.getParameterCount() == argCount) {
        return m.invoke(target, args);
      }
    }
    throw new NoSuchMethodException(target.getClass().getSimpleName() + "." + methodName);
  }

  public String invoke(boolean background, int call, String name, String method, String args) {
    JSONArray immediate = new JSONArray();
    Thread caller = Thread.currentThread();
    boolean[] open = {true};
    Reply reply = (status, value) -> {
      JSONArray entry = new JSONArray().put(status).put(value == null ? JSONObject.NULL : value);
      if (Thread.currentThread() == caller && open[0]) immediate.put(entry);
      else dispatch.later(background, call, new JSONArray().put(entry).toString());
    };
    String key = background + ":" + call;
    try {
      if (method.equals("$cancel")) {
        Runnable cancel = cancellers.remove(key);
        if (cancel != null) cancel.run();
      } else if (method.equals("$release")) {
        JSONArray payload = new JSONArray(args);
        if (payload.length() > 0) refs.remove(payload.getString(0));
        reply.send(0, null);
      } else if (method.equals("$refCall")) {
        JSONArray payload = new JSONArray(args);
        Object result = callRef(payload.getString(0), payload.getString(1), payload);
        reply.send(0, result);
      } else {
        Runnable cancel = module(name).invoke(method, new JSONArray(args), reply);
        if (cancel != null) cancellers.put(key, cancel);
      }
    } catch (Exception error) {
      reply.send(1, error.toString());
    } finally {
      open[0] = false;
    }
    return immediate.toString();
  }

  private NativeModule module(String name) {
    return modules.computeIfAbsent(name, key -> {
      NativeModule module = Registry.create(key);
      module.activity = activity;
      module.owner = this;
      return module;
    });
  }

  void requestPermissions(String[] permissions, Consumer<Boolean> done) {
    activity.runOnUiThread(() -> {
      int code = nextRequest.getAndIncrement();
      permissionRequests.put(code, done);
      activity.requestPermissions(permissions, code);
    });
  }

  public static void onPermissions(int code, int[] results) {
    Consumer<Boolean> done = permissionRequests.remove(code);
    if (done == null) return;
    boolean granted = results.length > 0;
    for (int result : results) granted &= result == PackageManager.PERMISSION_GRANTED;
    done.accept(granted);
  }
}
