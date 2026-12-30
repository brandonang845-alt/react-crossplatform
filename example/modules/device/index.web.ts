import type { Battery, DeviceSpec } from './index'

async function manager() {
  const get = (navigator as any).getBattery
  if (!get) throw new Error('This browser has no battery API')
  return get.call(navigator)
}

const read = (battery: any): Battery => ({ level: battery.level, charging: battery.charging })

const Device: DeviceSpec = {
  model: () => navigator.userAgent,
  battery: async () => read(await manager()),
  vibrate: (milliseconds) => {
    navigator.vibrate?.(milliseconds)
  },
  watchBattery(listener) {
    let stop = () => {}
    let stopped = false
    manager().then((battery) => {
      if (stopped) return
      const report = () => listener(read(battery))
      battery.addEventListener('levelchange', report)
      battery.addEventListener('chargingchange', report)
      stop = () => {
        battery.removeEventListener('levelchange', report)
        battery.removeEventListener('chargingchange', report)
      }
      report()
    }, console.warn)
    return () => {
      stopped = true
      stop()
    }
  }
}

export default Device
