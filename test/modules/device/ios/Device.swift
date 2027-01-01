import AudioToolbox
import UIKit

final class Device: DeviceSpec {
  func model() throws -> String {
    var info = utsname()
    uname(&info)
    return withUnsafeBytes(of: &info.machine) { String(decoding: $0.prefix(while: { $0 != 0 }), as: UTF8.self) }
  }

  func battery(promise: Promise<Battery>) throws {
    DispatchQueue.main.async {
      UIDevice.current.isBatteryMonitoringEnabled = true
      promise.resolve(Self.read())
    }
  }

  func vibrate(milliseconds: Double) throws {
    AudioServicesPlaySystemSound(kSystemSoundID_Vibrate)
  }

  func watchBattery(emitter: Emitter<Battery>) throws -> () -> Void {
    var tokens: [NSObjectProtocol] = []
    var stopped = false
    DispatchQueue.main.async {
      if stopped { return }
      UIDevice.current.isBatteryMonitoringEnabled = true
      for name in [UIDevice.batteryLevelDidChangeNotification, UIDevice.batteryStateDidChangeNotification] {
        tokens.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { _ in
          emitter.emit(Self.read())
        })
      }
      emitter.emit(Self.read())
    }
    return {
      DispatchQueue.main.async {
        stopped = true
        tokens.forEach(NotificationCenter.default.removeObserver)
      }
    }
  }

  private static func read() -> Battery {
    let device = UIDevice.current
    return Battery(level: Double(device.batteryLevel), charging: device.batteryState == .charging || device.batteryState == .full)
  }
}
