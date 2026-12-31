package dev.rcx;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.os.Build;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class CrashReport {
  static boolean enabled(Activity activity) {
    return (activity.getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0;
  }

  static void showAfterCrash(Activity activity) {
    if (!enabled(activity)) return;
    ApplicationExitInfo exit = lastExit(activity);
    if (exit == null) return;
    int reason = exit.getReason();
    if (reason != ApplicationExitInfo.REASON_CRASH && reason != ApplicationExitInfo.REASON_CRASH_NATIVE) return;
    SharedPreferences seen = activity.getSharedPreferences("crash", Context.MODE_PRIVATE);
    if (seen.getLong("time", 0) == exit.getTimestamp()) return;
    seen.edit().putLong("time", exit.getTimestamp()).apply();
    show(activity);
  }

  static void show(Activity activity) {
    String report = build(activity);
    new AlertDialog.Builder(activity)
        .setTitle("Crash report")
        .setMessage(report)
        .setPositiveButton("Copy", (dialog, which) -> activity.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("crash", report)))
        .setNegativeButton("Close", null)
        .show();
  }

  private static ApplicationExitInfo lastExit(Activity activity) {
    List<ApplicationExitInfo> exits = activity.getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 1);
    return exits.isEmpty() ? null : exits.get(0);
  }

  private static String build(Activity activity) {
    StringBuilder out = new StringBuilder(Build.MANUFACTURER + " " + Build.MODEL + ", Android " + Build.VERSION.RELEASE + "\n");
    ApplicationExitInfo exit = lastExit(activity);
    if (exit != null) out.append("Last exit: reason ").append(exit.getReason()).append(", status ").append(exit.getStatus()).append(", ").append(exit.getDescription()).append('\n');
    try {
      Process process = new ProcessBuilder("logcat", "-d", "-t", "200", "-s", "rcx:*", "AndroidRuntime:E", "libc:F", "chromium:W").redirectErrorStream(true).start();
      try (InputStream in = process.getInputStream()) {
        out.append(tail(new String(in.readAllBytes(), StandardCharsets.UTF_8), 8000));
      }
      if (exit != null && exit.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE) {
        try (InputStream in = exit.getTraceInputStream()) {
          if (in != null) {
            out.append("\nNative trace:\n");
            Matcher words = Pattern.compile("[ -~]{4,}").matcher(new String(in.readAllBytes(), StandardCharsets.ISO_8859_1));
            int limit = out.length() + 6000;
            while (out.length() < limit && words.find()) out.append(words.group()).append('\n');
          }
        }
      }
    } catch (IOException error) {
      out.append(error);
    }
    return out.toString();
  }

  private static String tail(String text, int length) {
    return text.substring(Math.max(0, text.length() - length));
  }
}
