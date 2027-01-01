import { native } from 'rcx'

export interface Battery {
  level: number
  charging: boolean
}

export interface DeviceSpec {
  model(): string
  battery(): Promise<Battery>
  vibrate(milliseconds: number): void
  watchBattery(listener: (battery: Battery) => void): () => void
}

export default native<DeviceSpec>('Device')
