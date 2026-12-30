const pending = new Map()
const sharedBuffers = new WeakMap()
let nextCall = 1

function bytesToBase64(bytes) {
  let binary = ''
  for (let i = 0; i < bytes.length; i++) binary += String.fromCharCode(bytes[i])
  if (typeof globalThis.btoa === 'function') return globalThis.btoa(binary)
  return Buffer.from(bytes).toString('base64')
}

function base64ToBytes(encoded) {
  if (typeof globalThis.atob === 'function') {
    const binary = globalThis.atob(encoded)
    const out = new Uint8Array(binary.length)
    for (let i = 0; i < binary.length; i++) out[i] = binary.charCodeAt(i)
    return out
  }
  return new Uint8Array(Buffer.from(encoded, 'base64'))
}

const direct = () => globalThis.__rcxDirect

export function createSharedBuffer(byteLength) {
  const api = direct()
  if (api && typeof api.createBuffer === 'function') {
    const { id, buffer } = api.createBuffer(byteLength)
    sharedBuffers.set(buffer, id)
    return buffer
  }
  if (typeof globalThis.__rcxCreateBuffer === 'function') {
    const { id, buffer } = globalThis.__rcxCreateBuffer(byteLength)
    sharedBuffers.set(buffer, id)
    return buffer
  }
  return new ArrayBuffer(byteLength)
}

export function releaseSharedBuffer(buffer) {
  const id = sharedBuffers.get(buffer)
  if (id === undefined) return
  sharedBuffers.delete(buffer)
  const api = direct()
  if (api && typeof api.releaseBuffer === 'function') api.releaseBuffer(id)
  else globalThis.__rcxReleaseBuffer?.(id)
}

function encodeValue(value) {
  if (value instanceof ArrayBuffer) {
    const sharedId = sharedBuffers.get(value)
    if (sharedId !== undefined) return { __rcxType: 'sharedBuffer', id: sharedId }
    return { __rcxType: 'buffer', data: bytesToBase64(new Uint8Array(value)) }
  }
  if (ArrayBuffer.isView(value)) {
    const sharedId = sharedBuffers.get(value.buffer)
    if (sharedId !== undefined) {
      return { __rcxType: 'sharedBuffer', id: sharedId, byteOffset: value.byteOffset, byteLength: value.byteLength }
    }
    return { __rcxType: 'buffer', data: bytesToBase64(new Uint8Array(value.buffer, value.byteOffset, value.byteLength)) }
  }
  if (value && typeof value === 'object' && typeof value.__rcxRef === 'string') {
    return { __rcxType: 'ref', id: value.__rcxRef }
  }
  if (Array.isArray(value)) return value.map(encodeValue)
  if (value && typeof value === 'object') {
    const out = {}
    for (const key in value) out[key] = encodeValue(value[key])
    return out
  }
  return value
}

function decodeValue(value, module) {
  if (Array.isArray(value)) return value.map((item) => decodeValue(item, module))
  if (value && typeof value === 'object') {
    if (value.__rcxType === 'sharedBuffer' && typeof value.id === 'number') {
      const api = direct()
      const getter = api && typeof api.getBuffer === 'function' ? api.getBuffer : globalThis.__rcxGetBuffer
      if (typeof getter === 'function') {
        const buffer = getter(value.id)
        if (buffer) sharedBuffers.set(buffer, value.id)
        return buffer
      }
    }
    if (value.__rcxType === 'buffer' && typeof value.data === 'string') {
      return base64ToBytes(value.data).buffer
    }
    if (value.__rcxType === 'ref' && typeof value.id === 'string') {
      return createRef(module, value.id, value.methods ?? [])
    }
    const out = {}
    for (const key in value) out[key] = decodeValue(value[key], module)
    return out
  }
  return value
}

function createRef(module, id, methods = []) {
  const api = direct()
  if (api && typeof api.wrapObject === 'function') {
    return api.wrapObject(module, id, methods)
  }
  if (typeof globalThis.__rcxWrapObject === 'function') {
    return globalThis.__rcxWrapObject(module, id, methods)
  }
  let released = false
  const ref = {
    __rcxRef: id,
    release() {
      if (released) return
      released = true
      if (api && typeof api.releaseRef === 'function') api.releaseRef(module, id)
      else send(module, '$release', nextCall++, [id])
    }
  }
  for (const method of methods) {
    ref[method] = (...args) => {
      const [[status, value]] = normalizeReplies(send(module, '$refCall', nextCall++, [id, method, ...args]))
      if (status === 1) throw new Error(value)
      return decodeValue(value, module)
    }
  }
  return ref
}

function normalizeReplies(raw) {
  if (typeof raw === 'string') return JSON.parse(raw)
  if (Array.isArray(raw)) return raw
  return [[0, raw]]
}

function deliver(id, replies) {
  for (const [status, value] of normalizeReplies(replies)) {
    const handler = pending.get(id)
    if (!handler) return
    if (status !== 2 && status !== 3) pending.delete(id)
    handler(status, value)
  }
}

globalThis.__rcxNative = deliver

function send(module, method, id, args) {
  const api = direct()
  if (api && api.hasDirectInvoke && typeof api.invoke === 'function') {
    const encoded = args.map((arg) => {
      if (arg instanceof ArrayBuffer || ArrayBuffer.isView(arg)) {
        const buf = arg instanceof ArrayBuffer ? arg : arg.buffer
        const sharedId = sharedBuffers.get(buf)
        if (sharedId !== undefined) return { __rcxBufferId: sharedId }
      }
      return arg
    })
    return api.invoke(module, method, id, encoded)
  }
  if (!globalThis.__rcxInvoke) throw new Error(`${module}.${method} has no web implementation. Add modules/<name>/index.web.ts`)
  return globalThis.__rcxInvoke(module, method, id, JSON.stringify(args.map(encodeValue)))
}

const callers = {
  sync(module, method, args) {
    const [[status, value]] = normalizeReplies(send(module, method, nextCall++, args))
    if (status === 1) throw new Error(value)
    return decodeValue(value, module)
  },
  async(module, method, args) {
    return new Promise((resolve, reject) => {
      const id = nextCall++
      pending.set(id, (status, value) => (status === 1 ? reject(new Error(value)) : resolve(decodeValue(value, module))))
      try {
        deliver(id, send(module, method, id, args))
      } catch (error) {
        pending.delete(id)
        reject(error)
      }
    })
  },
  event(module, method, args) {
    const listener = args.at(-1)
    const id = nextCall++
    pending.set(id, (status, value) => {
      if (status === 1) throw new Error(value)
      listener(decodeValue(value, module))
    })
    deliver(id, send(module, method, id, args.slice(0, -1)))
    return () => {
      pending.delete(id)
      send(module, '$cancel', id, [])
    }
  },
  stream(module, method, args) {
    const handlers = args.at(-1) ?? {}
    const id = nextCall++
    pending.set(id, (status, value) => {
      if (status === 1) handlers.onError?.(new Error(value))
      else if (status === 3 || status === 0) handlers.onEnd?.(decodeValue(value, module))
      else handlers.onData?.(decodeValue(value, module))
    })
    deliver(id, send(module, method, id, args.slice(0, -1)))
    return () => {
      pending.delete(id)
      send(module, '$cancel', id, [])
    }
  }
}

export function native(module, kinds) {
  return Object.fromEntries(Object.entries(kinds).map(([method, kind]) => [method, (...args) => callers[kind](module, method, args)]))
}
