package dev.rcx.modules

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator

class Device : DeviceSpec() {
  override fun model(): String = Build.MODEL

  override fun battery(promise: Promise<Battery>) {
    val intent = activity.registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
    if (intent == null) promise.reject("Battery unavailable") else promise.resolve(read(intent))
  }

  override fun vibrate(milliseconds: Double) {
    val vibrator = activity.getSystemService(Vibrator::class.java)
    vibrator.vibrate(VibrationEffect.createOneShot(milliseconds.toLong(), VibrationEffect.DEFAULT_AMPLITUDE))
  }

  override fun watchBattery(emitter: Emitter<Battery>): Runnable {
    val receiver = object : BroadcastReceiver() {
      override fun onReceive(context: Context, intent: Intent) = emitter.emit(read(intent))
    }
    val app = activity.applicationContext
    app.registerReceiver(receiver, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
    return Runnable { app.unregisterReceiver(receiver) }
  }

  private fun read(intent: Intent): Battery {
    val level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, 0)
    val scale = intent.getIntExtra(BatteryManager.EXTRA_SCALE, 100)
    val status = intent.getIntExtra(BatteryManager.EXTRA_STATUS, -1)
    return Battery(level.toDouble() / scale, status == BatteryManager.BATTERY_STATUS_CHARGING)
  }
}
