import 'core-js/web/url'
import 'core-js/web/url-search-params'
import 'core-js/web/structured-clone'
import { AbortController, AbortSignal } from 'abort-controller'

globalThis.AbortController = AbortController
globalThis.AbortSignal = AbortSignal
const timers = new Map()
let nextTimer = 1

function schedule(fn, ms, repeat, args) {
  const id = nextTimer++
  timers.set(id, { fn, ms: ms || 0, repeat, args })
  globalThis.__rcxTimer(id, ms || 0)
  return id
}

globalThis.__rcxFire = (id) => {
  const timer = timers.get(id)
  if (!timer) return
  if (timer.repeat) globalThis.__rcxTimer(id, timer.ms)
  else timers.delete(id)
  timer.fn(...timer.args)
}
globalThis.setTimeout = (fn, ms, ...args) => schedule(fn, ms, false, args)
globalThis.setInterval = (fn, ms, ...args) => schedule(fn, ms, true, args)
globalThis.clearTimeout = (id) => timers.delete(id)
globalThis.clearInterval = globalThis.clearTimeout
globalThis.console = Object.fromEntries(['log', 'info', 'warn', 'error', 'debug'].map((level) => [level, (...args) => globalThis.__rcxLog(args.join(' '))]))
globalThis.HermesInternal?.enablePromiseRejectionTracker?.({
  allRejections: true,
  onUnhandled: (id, error) =>
    setTimeout(() => {
      throw error
    })
})
