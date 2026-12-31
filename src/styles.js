import { color } from './color.js'

const pending = []

export function normalizeInlineStyle(style) {
  if (!style) return undefined
  const out = {}
  for (const key in style) {
    const val = style[key]
    out[key] = /color$/i.test(key) && typeof val === 'string' ? color(val) : val
  }
  return out
}

export function loadStylesheet(css) {
  if (typeof globalThis.__rcxLoadStylesheet === 'function') {
    globalThis.__rcxLoadStylesheet(css)
  } else {
    pending.push(css)
  }
}

export function flushPendingStylesheets() {
  if (typeof globalThis.__rcxLoadStylesheet !== 'function' || pending.length === 0) return
  globalThis.__rcxLoadStylesheet(pending.join('\n'))
  pending.length = 0
}

export function setDarkMode(dark) {
  globalThis.__rcxSetDarkMode?.(Boolean(dark))
}

export function setNodeState(id, state) {
  globalThis.__rcxSetNodeState?.(id, state)
}

// Thin delegate to the C++ CSS engine so rich-text <Text> runs and imperative lookups
// resolve through the exact same specificity/media/var/index engine as native layout.
export function resolve(className = '', style, tag = '', nodeId = -1) {
  const fromCss =
    className && typeof globalThis.__rcxResolveStyle === 'function'
      ? globalThis.__rcxResolveStyle(className, tag, nodeId)
      : {}
  return Object.assign({}, fromCss, normalizeInlineStyle(style))
}

export function resolvePseudoStyle(nodeId, pseudo) {
  if (typeof globalThis.__rcxResolvePseudoStyle !== 'function') return {}
  return globalThis.__rcxResolvePseudoStyle(nodeId, pseudo) || {}
}

export function sampleKeyframe(name, progress, easing = 'linear') {
  if (typeof globalThis.__rcxSampleKeyframe !== 'function') return {}
  return globalThis.__rcxSampleKeyframe(name, progress, easing) || {}
}

export function getFontFaces() {
  if (typeof globalThis.__rcxGetFontFaces !== 'function') return []
  return globalThis.__rcxGetFontFaces() || []
}
