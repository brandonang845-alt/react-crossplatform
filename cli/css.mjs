import { execFileSync } from 'node:child_process'
import { mkdtemp, readFile, rm } from 'node:fs/promises'
import os from 'node:os'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import colorNames from 'color-name'

const tailwindCli = path.join(
  path.dirname(fileURLToPath(import.meta.resolve('@tailwindcss/cli/package.json'))),
  'dist',
  'index.mjs'
)

const COLOR_FNS = new Set(['rgb', 'rgba', 'hsl', 'hsla', 'hwb', 'lab', 'lch', 'oklab', 'oklch', 'color-mix'])

const clamp01 = (v) => Math.max(0, Math.min(1, v))
const clamp255 = (v) => Math.max(0, Math.min(255, Math.round(v)))
const hex2 = (v) => clamp255(v).toString(16).padStart(2, '0')
const fmtAlpha = (a) => Number(clamp01(a).toFixed(4)).toString()

function formatRgba([r, g, b, a = 1]) {
  if (a >= 0.9999) return `#${hex2(r)}${hex2(g)}${hex2(b)}`
  return `rgba(${clamp255(r)},${clamp255(g)},${clamp255(b)},${fmtAlpha(a)})`
}

function srgbToLinear(c) {
  const v = c / 255
  return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
}

function linearToSrgb(c) {
  const v = clamp01(c)
  return (v <= 0.0031308 ? 12.92 * v : 1.055 * Math.pow(v, 1 / 2.4) - 0.055) * 255
}

function parseAngleDeg(tok) {
  const m = /^([+-]?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)(deg|grad|rad|turn)?$/i.exec(tok.trim())
  if (!m) return NaN
  const n = parseFloat(m[1])
  const u = (m[2] || 'deg').toLowerCase()
  if (u === 'grad') return n * 0.9
  if (u === 'rad') return (n * 180) / Math.PI
  if (u === 'turn') return n * 360
  return n
}

function parseNumOrPct(tok, full) {
  const s = tok.trim()
  const n = parseFloat(s)
  if (!Number.isFinite(n)) return NaN
  return s.endsWith('%') ? (n / 100) * full : n
}

function parseAlpha(tok) {
  if (tok == null) return 1
  return clamp01(parseNumOrPct(tok, 1))
}

function splitTopLevel(str, delim) {
  const out = []
  let cur = ''
  let depth = 0
  let quote = ''
  for (let i = 0; i < str.length; i++) {
    const ch = str[i]
    if (quote) {
      cur += ch
      if (ch === '\\' && i + 1 < str.length) cur += str[++i]
      else if (ch === quote) quote = ''
      continue
    }
    if (ch === '"' || ch === "'") {
      quote = ch
      cur += ch
    } else if (ch === '(') {
      depth++
      cur += ch
    } else if (ch === ')') {
      if (depth > 0) depth--
      cur += ch
    } else if (ch === delim && depth === 0) {
      out.push(cur.trim())
      cur = ''
    } else {
      cur += ch
    }
  }
  if (cur.trim()) out.push(cur.trim())
  return out
}

function splitWsTopLevel(str) {
  const out = []
  let cur = ''
  let depth = 0
  for (let i = 0; i < str.length; i++) {
    const ch = str[i]
    if (ch === '(') {
      depth++
      cur += ch
    } else if (ch === ')') {
      if (depth > 0) depth--
      cur += ch
    } else if (/\s/.test(ch) && depth === 0) {
      if (cur) {
        out.push(cur)
        cur = ''
      }
    } else {
      cur += ch
    }
  }
  if (cur) out.push(cur)
  return out
}

function hslToRgb(h, s, l) {
  h = ((h % 360) + 360) % 360
  s = clamp01(s)
  l = clamp01(l)
  const c = (1 - Math.abs(2 * l - 1)) * s
  const x = c * (1 - Math.abs(((h / 60) % 2) - 1))
  const m = l - c / 2
  let r = 0, g = 0, b = 0
  if (h < 60) [r, g] = [c, x]
  else if (h < 120) [r, g] = [x, c]
  else if (h < 180) [g, b] = [c, x]
  else if (h < 240) [g, b] = [x, c]
  else if (h < 300) [r, b] = [x, c]
  else [r, b] = [c, x]
  return [(r + m) * 255, (g + m) * 255, (b + m) * 255]
}

function hwbToRgb(h, w, b) {
  w = clamp01(w)
  b = clamp01(b)
  if (w + b >= 1) {
    const gray = (w / (w + b)) * 255
    return [gray, gray, gray]
  }
  const [r, g, bl] = hslToRgb(h, 1, 0.5).map((v) => v / 255)
  const factor = 1 - w - b
  return [(r * factor + w) * 255, (g * factor + w) * 255, (bl * factor + w) * 255]
}

function parseColor(raw) {
  const s = raw.trim().toLowerCase()
  if (s === 'transparent') return [0, 0, 0, 0]
  if (colorNames[s]) return [...colorNames[s], 1]
  if (s.startsWith('#')) {
    let h = s.slice(1)
    if (!/^[0-9a-f]+$/.test(h)) return null
    if (h.length === 3 || h.length === 4) h = [...h].map((c) => c + c).join('')
    if (h.length === 6) h += 'ff'
    if (h.length !== 8) return null
    return [
      parseInt(h.slice(0, 2), 16),
      parseInt(h.slice(2, 4), 16),
      parseInt(h.slice(4, 6), 16),
      parseInt(h.slice(6, 8), 16) / 255
    ]
  }
  const open = s.indexOf('(')
  if (open === -1 || !s.endsWith(')')) return null
  const fn = s.slice(0, open).trim()
  const inner = s.slice(open + 1, -1).trim()

  if (/^from\s+/i.test(inner)) {
    const body = inner.slice(4).trim()
    const slashParts = splitTopLevel(body, '/')
    const mainToks = splitWsTopLevel(slashParts[0])
    if (mainToks.length >= 4) {
      const baseRgba = parseColor(mainToks[0])
      if (baseRgba) {
        const evalArith = (expr) => {
          let pos = 0
          const skip = () => { while (pos < expr.length && /\s/.test(expr[pos])) pos++ }
          const parseExpr = () => {
            let v = parseTerm()
            while (true) {
              skip()
              if (expr[pos] === '+') { pos++; v += parseTerm() }
              else if (expr[pos] === '-') { pos++; v -= parseTerm() }
              else break
            }
            return v
          }
          const parseTerm = () => {
            let v = parseFactor()
            while (true) {
              skip()
              if (expr[pos] === '*') { pos++; v *= parseFactor() }
              else if (expr[pos] === '/') { pos++; const d = parseFactor(); v = d === 0 ? NaN : v / d }
              else break
            }
            return v
          }
          const parseFactor = () => {
            skip()
            if (expr[pos] === '(') { pos++; const v = parseExpr(); skip(); if (expr[pos] === ')') pos++; return v }
            if (expr[pos] === '-') { pos++; return -parseFactor() }
            if (expr[pos] === '+') { pos++; return parseFactor() }
            const m = /^(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?/i.exec(expr.slice(pos))
            if (!m) return NaN
            pos += m[0].length
            return parseFloat(m[0])
          }
          const res = parseExpr()
          skip()
          return pos === expr.length && Number.isFinite(res) ? res : NaN
        }
        const evalRel = (expr, env, pctScale = 1) => {
          const e = expr.trim().toLowerCase()
          if (e === 'none') return 0
          if (Object.prototype.hasOwnProperty.call(env, e)) return env[e]
          if (e.endsWith('%')) {
            const p = parseFloat(e.slice(0, -1))
            return Number.isFinite(p) ? (p / 100) * pctScale : NaN
          }
          const replaced = e.replace(/\b(r|g|b|h|s|l|w|c|a|alpha)\b/g, (m) =>
            Object.prototype.hasOwnProperty.call(env, m) ? String(env[m]) : m
          )
          if (replaced.startsWith('calc(') && replaced.endsWith(')')) {
            return evalArith(replaced.slice(5, -1))
          }
          const n = parseFloat(replaced)
          return Number.isFinite(n) ? n : NaN
        }
        const [br, bg, bb, ba] = baseRgba
        const rl = srgbToLinear(br), gl = srgbToLinear(bg), bl = srgbToLinear(bb)
        if (fn === 'rgb' || fn === 'rgba') {
          const env = { r: br, g: bg, b: bb, alpha: ba, a: ba }
          const c1 = evalRel(mainToks[1], env, 255)
          const c2 = evalRel(mainToks[2], env, 255)
          const c3 = evalRel(mainToks[3], env, 255)
          const ca = slashParts.length > 1 ? clamp01(evalRel(slashParts[1], env, 1)) : ba
          if ([c1, c2, c3, ca].every(Number.isFinite)) return [c1, c2, c3, ca]
        } else if (fn === 'hsl' || fn === 'hsla' || fn === 'hwb') {
          const rn = br / 255, gn = bg / 255, bn = bb / 255
          const mx = Math.max(rn, gn, bn), mn = Math.min(rn, gn, bn), d = mx - mn
          const blig = (mx + mn) / 2
          const bs = d === 0 ? 0 : (blig > 0.5 ? d / (2 - mx - mn) : d / (mx + mn))
          let bh = 0
          if (d !== 0) {
            if (mx === rn) bh = ((gn - bn) / d + (gn < bn ? 6 : 0)) * 60
            else if (mx === gn) bh = ((bn - rn) / d + 2) * 60
            else bh = ((rn - gn) / d + 4) * 60
          }
          const env = { h: bh, s: bs * 100, l: blig * 100, w: mn * 100, b: (1 - mx) * 100, alpha: ba, a: ba }
          const c1 = evalRel(mainToks[1], env, 360)
          const c2 = evalRel(mainToks[2], env, 100)
          const c3 = evalRel(mainToks[3], env, 100)
          const ca = slashParts.length > 1 ? clamp01(evalRel(slashParts[1], env, 1)) : ba
          if ([c1, c2, c3, ca].every(Number.isFinite)) {
            if (fn === 'hsl' || fn === 'hsla') return [...hslToRgb(c1, c2 / 100, c3 / 100), ca]
            return [...hwbToRgb(c1, c2 / 100, c3 / 100), ca]
          }
        } else if (fn === 'oklab' || fn === 'oklch') {
          const ol = Math.cbrt(0.4122214708 * rl + 0.5363325363 * gl + 0.0514459929 * bl)
          const om = Math.cbrt(0.2119034982 * rl + 0.6806995451 * gl + 0.1073969566 * bl)
          const os = Math.cbrt(0.0883024619 * rl + 0.2817188376 * gl + 0.6299787005 * bl)
          const okL = 0.2104542553 * ol + 0.7936177850 * om - 0.0040720468 * os
          const okA = 1.9779984951 * ol - 2.4285922050 * om + 0.4505937099 * os
          const okB = 0.0259040371 * ol + 0.7827717662 * om - 0.8086757660 * os
          const okC = Math.hypot(okA, okB)
          const okH = (Math.atan2(okB, okA) * 180 / Math.PI + 360) % 360
          const env = { l: okL, a: okA, b: okB, c: okC, h: okH, alpha: ba }
          const lOut = evalRel(mainToks[1], env, 1)
          let aOut, bOut
          if (fn === 'oklab') {
            aOut = evalRel(mainToks[2], env, 0.4)
            bOut = evalRel(mainToks[3], env, 0.4)
          } else {
            const cOut = evalRel(mainToks[2], env, 0.4)
            const hOut = evalRel(mainToks[3], env, 360) * Math.PI / 180
            aOut = cOut * Math.cos(hOut)
            bOut = cOut * Math.sin(hOut)
          }
          const ca = slashParts.length > 1 ? clamp01(evalRel(slashParts[1], env, 1)) : ba
          if ([lOut, aOut, bOut, ca].every(Number.isFinite)) {
            const x = Math.pow(lOut + 0.3963377774 * aOut + 0.2158037573 * bOut, 3)
            const y = Math.pow(lOut - 0.1055613458 * aOut - 0.0638541728 * bOut, 3)
            const z = Math.pow(lOut - 0.0894841775 * aOut - 1.2914855480 * bOut, 3)
            return [
              linearToSrgb(4.0767416621 * x - 3.3077115913 * y + 0.2309699292 * z),
              linearToSrgb(-1.2684380046 * x + 2.6097574011 * y - 0.3413193965 * z),
              linearToSrgb(-0.0041960863 * x - 0.7034186147 * y + 1.7076147010 * z),
              ca
            ]
          }
        }
      }
    }
  }

  if (fn === 'rgb' || fn === 'rgba') {
    const parts = splitWsTopLevel(inner.replaceAll('/', ' ').replaceAll(',', ' '))
    if (parts.length < 3) return null
    const r = parseNumOrPct(parts[0], 255)
    const g = parseNumOrPct(parts[1], 255)
    const b = parseNumOrPct(parts[2], 255)
    const a = parts.length >= 4 ? parseAlpha(parts[3]) : 1
    if ([r, g, b, a].some(Number.isNaN)) return null
    return [r, g, b, a]
  }

  if (fn === 'hsl' || fn === 'hsla') {
    const parts = splitWsTopLevel(inner.replaceAll('/', ' ').replaceAll(',', ' '))
    if (parts.length < 3) return null
    const h = parseAngleDeg(parts[0])
    const sat = parseNumOrPct(parts[1], 1)
    const lig = parseNumOrPct(parts[2], 1)
    const a = parts.length >= 4 ? parseAlpha(parts[3]) : 1
    if ([h, sat, lig, a].some(Number.isNaN)) return null
    return [...hslToRgb(h, sat, lig), a]
  }

  if (fn === 'hwb') {
    const parts = splitWsTopLevel(inner.replaceAll('/', ' '))
    if (parts.length < 3) return null
    const h = parseAngleDeg(parts[0])
    const w = parseNumOrPct(parts[1], 1)
    const b = parseNumOrPct(parts[2], 1)
    const a = parts.length >= 4 ? parseAlpha(parts[3]) : 1
    if ([h, w, b, a].some(Number.isNaN)) return null
    return [...hwbToRgb(h, w, b), a]
  }

  if (fn === 'lab' || fn === 'lch' || fn === 'oklab' || fn === 'oklch') {
    const parts = splitWsTopLevel(inner.replaceAll('/', ' '))
    if (parts.length < 3) return null
    const ok = fn.startsWith('ok')
    const polar = fn.endsWith('lch')
    const l = parseNumOrPct(parts[0], ok ? 1 : 100)
    let a = parseNumOrPct(parts[1], ok ? 0.4 : polar ? 150 : 125)
    let b = polar ? 0 : parseNumOrPct(parts[2], ok ? 0.4 : 125)
    if (polar) {
      const hue = (parseAngleDeg(parts[2]) * Math.PI) / 180
      const c = a
      a = c * Math.cos(hue)
      b = c * Math.sin(hue)
    }
    const alpha = parts.length >= 4 ? parseAlpha(parts[3]) : 1
    if ([l, a, b, alpha].some(Number.isNaN)) return null
    let rl, gl, bl
    if (ok) {
      const x = Math.pow(l + 0.3963377774 * a + 0.2158037573 * b, 3)
      const y = Math.pow(l - 0.1055613458 * a - 0.0638541728 * b, 3)
      const z = Math.pow(l - 0.0894841775 * a - 1.291485548 * b, 3)
      rl = 4.0767416621 * x - 3.3077115913 * y + 0.2309699292 * z
      gl = -1.2684380046 * x + 2.6097574011 * y - 0.3413193965 * z
      bl = -0.0041960863 * x - 0.7034186147 * y + 1.707614701 * z
    } else {
      const fy = (l + 16) / 116
      const inv = (f) => (f * f * f > 0.008856452 ? f * f * f : (116 * f - 16) / 903.2963)
      const x = 0.96422 * inv(fy + a / 500)
      const y = inv(fy)
      const z = 0.82521 * inv(fy - b / 200)
      rl = 3.1338561 * x - 1.6168667 * y - 0.4906146 * z
      gl = -0.9787684 * x + 1.9161415 * y + 0.033454 * z
      bl = 0.0719453 * x - 0.2289914 * y + 1.4052427 * z
    }
    return [linearToSrgb(rl), linearToSrgb(gl), linearToSrgb(bl), alpha]
  }

  if (fn === 'color-mix') {
    const args = splitTopLevel(inner, ',')
    if (args.length !== 3) return null
    const spaceTokens = splitWsTopLevel(args[0].replace(/^in\s+/i, '').trim())
    const space = (spaceTokens[0] || 'srgb').toLowerCase()
    const hueMethod = (spaceTokens[1] || 'shorter').toLowerCase()
    const parseStop = (part) => {
      const toks = splitWsTopLevel(part)
      if (!toks.length) return null
      let colorTok = toks[0]
      let pct = null
      if (toks.length >= 2 && toks[toks.length - 1].endsWith('%')) {
        pct = parseFloat(toks[toks.length - 1]) / 100
        colorTok = toks.slice(0, -1).join(' ')
      } else if (toks.length >= 2 && toks[0].endsWith('%')) {
        pct = parseFloat(toks[0]) / 100
        colorTok = toks.slice(1).join(' ')
      }
      const rgba = parseColor(colorTok)
      return rgba ? { rgba, pct } : null
    }
    const c1 = parseStop(args[1])
    const c2 = parseStop(args[2])
    if (!c1 || !c2) return null
    let p1 = c1.pct
    let p2 = c2.pct
    if (p1 == null && p2 == null) { p1 = 0.5; p2 = 0.5 }
    else if (p1 == null) p1 = Math.max(0, 1 - p2)
    else if (p2 == null) p2 = Math.max(0, 1 - p1)
    const sum = p1 + p2
    if (sum <= 0) return null
    const w1 = p1 / sum
    const w2 = p2 / sum
    const a1 = c1.rgba[3], a2 = c2.rgba[3]
    const alpha = a1 * w1 + a2 * w2
    if (alpha <= 1e-6) return [0, 0, 0, 0]

    const mixHue = (h1, h2) => {
      let a = ((h1 % 360) + 360) % 360
      let b = ((h2 % 360) + 360) % 360
      let diff = b - a
      if (hueMethod === 'longer') {
        if (diff > 0 && diff < 180) a += 360
        else if (diff > -180 && diff <= 0) b += 360
      } else if (hueMethod === 'increasing') {
        if (b < a) b += 360
      } else if (hueMethod === 'decreasing') {
        if (a < b) a += 360
      } else {
        if (diff > 180) a += 360
        else if (diff < -180) b += 360
      }
      return ((a * w1 + b * w2) % 360 + 360) % 360
    }

    const rgbToOklab = ([r, g, b]) => {
      const rl = srgbToLinear(r), gl = srgbToLinear(g), bl = srgbToLinear(b)
      const l = Math.cbrt(0.4122214708 * rl + 0.5363325363 * gl + 0.0514459929 * bl)
      const m = Math.cbrt(0.2119034982 * rl + 0.6806995451 * gl + 0.1073969566 * bl)
      const s = Math.cbrt(0.0883024619 * rl + 0.2817188376 * gl + 0.6299787005 * bl)
      return [
        0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
        1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
        0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s
      ]
    }
    const oklabToLinearRgb = (L, A, B) => {
      const x = Math.pow(L + 0.3963377774 * A + 0.2158037573 * B, 3)
      const y = Math.pow(L - 0.1055613458 * A - 0.0638541728 * B, 3)
      const z = Math.pow(L - 0.0894841775 * A - 1.2914855480 * B, 3)
      return [
        4.0767416621 * x - 3.3077115913 * y + 0.2309699292 * z,
        -1.2684380046 * x + 2.6097574011 * y - 0.3413193965 * z,
        -0.0041960863 * x - 0.7034186147 * y + 1.7076147010 * z
      ]
    }
    const inSrgbGamut = ([r, g, b]) => r >= -1e-4 && r <= 1.0001 && g >= -1e-4 && g <= 1.0001 && b >= -1e-4 && b <= 1.0001
    const gamutMapOklabToRgb = (L, A, B) => {
      let lin = oklabToLinearRgb(L, A, B)
      if (!inSrgbGamut(lin)) {
        const C0 = Math.hypot(A, B)
        const H = Math.atan2(B, A)
        let lo = 0, hi = C0
        for (let iter = 0; iter < 16; iter++) {
          const mid = (lo + hi) * 0.5
          const test = oklabToLinearRgb(L, mid * Math.cos(H), mid * Math.sin(H))
          if (inSrgbGamut(test)) { lo = mid; lin = test }
          else hi = mid
        }
      }
      return [linearToSrgb(lin[0]), linearToSrgb(lin[1]), linearToSrgb(lin[2])]
    }
    const oklabToRgb = (L, A, B) => gamutMapOklabToRgb(L, A, B)
    const rgbToHsl = ([r, g, b]) => {
      const rn = clamp01(r / 255), gn = clamp01(g / 255), bn = clamp01(b / 255)
      const mx = Math.max(rn, gn, bn), mn = Math.min(rn, gn, bn), d = mx - mn
      const l = (mx + mn) / 2
      if (d === 0) return [0, 0, l]
      const s = l > 0.5 ? d / (2 - mx - mn) : d / (mx + mn)
      let h = 0
      if (mx === rn) h = ((gn - bn) / d + (gn < bn ? 6 : 0)) * 60
      else if (mx === gn) h = ((bn - rn) / d + 2) * 60
      else h = ((rn - gn) / d + 4) * 60
      return [h, s, l]
    }
    const rgbToHwb = ([r, g, b]) => {
      const rn = clamp01(r / 255), gn = clamp01(g / 255), bn = clamp01(b / 255)
      const [h] = rgbToHsl([r, g, b])
      return [h, Math.min(rn, gn, bn), 1 - Math.max(rn, gn, bn)]
    }
    const rgbToLab = ([r, g, b]) => {
      const rl = srgbToLinear(r), gl = srgbToLinear(g), bl = srgbToLinear(b)
      const x = (0.4360747 * rl + 0.3850649 * gl + 0.1430804 * bl) / 0.96422
      const y = (0.2225045 * rl + 0.7168786 * gl + 0.0606169 * bl)
      const z = (0.0139322 * rl + 0.0971045 * gl + 0.7141733 * bl) / 0.82521
      const f = (t) => (t > 0.008856452 ? Math.cbrt(t) : (903.2963 * t + 16) / 116)
      const fx = f(x), fy = f(y), fz = f(z)
      return [116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)]
    }
    const linearRgbToOklab = (rl, gl, bl) => {
      const l = Math.cbrt(0.4122214708 * rl + 0.5363325363 * gl + 0.0514459929 * bl)
      const m = Math.cbrt(0.2119034982 * rl + 0.6806995451 * gl + 0.1073969566 * bl)
      const s = Math.cbrt(0.0883024619 * rl + 0.2817188376 * gl + 0.6299787005 * bl)
      return [
        0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
        1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
        0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s
      ]
    }
    const labToRgb = (L, A, B) => {
      const fy = (L + 16) / 116
      const inv = (f) => (f * f * f > 0.008856452 ? f * f * f : (116 * f - 16) / 903.2963)
      const x = 0.96422 * inv(fy + A / 500)
      const y = inv(fy)
      const z = 0.82521 * inv(fy - B / 200)
      const rl = 3.1338561 * x - 1.6168667 * y - 0.4906146 * z
      const gl = -0.9787684 * x + 1.9161415 * y + 0.0334540 * z
      const bl = 0.0719453 * x - 0.2289914 * y + 1.4052427 * z
      if (inSrgbGamut([rl, gl, bl])) return [linearToSrgb(rl), linearToSrgb(gl), linearToSrgb(bl)]
      const [okL, okA, okB] = linearRgbToOklab(rl, gl, bl)
      return gamutMapOklabToRgb(okL, okA, okB)
    }
    const premul = (v1, v2) => (v1 * a1 * w1 + v2 * a2 * w2) / alpha

    if (space === 'oklab') {
      const x = rgbToOklab(c1.rgba), y = rgbToOklab(c2.rgba)
      return [...oklabToRgb(premul(x[0], y[0]), premul(x[1], y[1]), premul(x[2], y[2])), alpha]
    }
    if (space === 'oklch') {
      const x = rgbToOklab(c1.rgba), y = rgbToOklab(c2.rgba)
      const C1 = Math.hypot(x[1], x[2]), C2 = Math.hypot(y[1], y[2])
      const H1 = Math.atan2(x[2], x[1]) * 180 / Math.PI
      const H2 = Math.atan2(y[2], y[1]) * 180 / Math.PI
      const L = premul(x[0], y[0]), C = premul(C1, C2)
      const H = (C1 < 1e-4 ? H2 : C2 < 1e-4 ? H1 : mixHue(H1, H2)) * Math.PI / 180
      return [...oklabToRgb(L, C * Math.cos(H), C * Math.sin(H)), alpha]
    }
    if (space === 'lab') {
      const x = rgbToLab(c1.rgba), y = rgbToLab(c2.rgba)
      return [...labToRgb(premul(x[0], y[0]), premul(x[1], y[1]), premul(x[2], y[2])), alpha]
    }
    if (space === 'lch') {
      const x = rgbToLab(c1.rgba), y = rgbToLab(c2.rgba)
      const C1 = Math.hypot(x[1], x[2]), C2 = Math.hypot(y[1], y[2])
      const H1 = Math.atan2(x[2], x[1]) * 180 / Math.PI
      const H2 = Math.atan2(y[2], y[1]) * 180 / Math.PI
      const L = premul(x[0], y[0]), C = premul(C1, C2)
      const H = (C1 < 1e-4 ? H2 : C2 < 1e-4 ? H1 : mixHue(H1, H2)) * Math.PI / 180
      return [...labToRgb(L, C * Math.cos(H), C * Math.sin(H)), alpha]
    }
    if (space === 'hsl') {
      const x = rgbToHsl(c1.rgba), y = rgbToHsl(c2.rgba)
      const H = x[1] < 1e-4 ? y[0] : y[1] < 1e-4 ? x[0] : mixHue(x[0], y[0])
      return [...hslToRgb(H, premul(x[1], y[1]), premul(x[2], y[2])), alpha]
    }
    if (space === 'hwb') {
      const x = rgbToHwb(c1.rgba), y = rgbToHwb(c2.rgba)
      const p1Achro = x[1] + x[2] >= 0.999
      const p2Achro = y[1] + y[2] >= 0.999
      const H = p1Achro ? y[0] : p2Achro ? x[0] : mixHue(x[0], y[0])
      return [...hwbToRgb(H, premul(x[1], y[1]), premul(x[2], y[2])), alpha]
    }
    const mixChan = (i) => {
      const v1 = space === 'srgb-linear' ? srgbToLinear(c1.rgba[i]) : c1.rgba[i]
      const v2 = space === 'srgb-linear' ? srgbToLinear(c2.rgba[i]) : c2.rgba[i]
      const mixed = premul(v1, v2)
      return space === 'srgb-linear' ? linearToSrgb(mixed) : mixed
    }
    return [mixChan(0), mixChan(1), mixChan(2), alpha]
  }

  return null
}

function lowerColorsInValue(value) {
  let out = ''
  let i = 0
  let quote = ''
  while (i < value.length) {
    const ch = value[i]
    if (quote) {
      out += ch
      if (ch === '\\' && i + 1 < value.length) out += value[++i]
      else if (ch === quote) quote = ''
      i++
      continue
    }
    if (ch === '"' || ch === "'") {
      quote = ch
      out += ch
      i++
      continue
    }
    if (/[a-z-]/i.test(ch) && (i === 0 || !/[a-z0-9_-]/i.test(value[i - 1]))) {
      let j = i
      while (j < value.length && /[a-z0-9-]/i.test(value[j])) j++
      const ident = value.slice(i, j).toLowerCase()
      if (value[j] === '(' && COLOR_FNS.has(ident)) {
        let depth = 0
        let k = j
        let q = ''
        while (k < value.length) {
          const c = value[k]
          if (q) {
            if (c === '\\' && k + 1 < value.length) k++
            else if (c === q) q = ''
          } else if (c === '"' || c === "'") q = c
          else if (c === '(') depth++
          else if (c === ')') {
            depth--
            if (depth === 0) break
          }
          k++
        }
        if (k < value.length && depth === 0) {
          const call = value.slice(i, k + 1)
          const parsed = parseColor(call)
          if (parsed) {
            out += formatRgba(parsed)
            i = k + 1
            continue
          }
        }
      }
      out += value.slice(i, j)
      i = j
      continue
    }
    out += ch
    i++
  }
  return out
}

function stripCommentsAndNormalize(css) {
  let out = ''
  let i = 0
  let quote = ''
  let prevSpace = false
  while (i < css.length) {
    const ch = css[i]
    if (quote) {
      out += ch
      if (ch === '\\' && i + 1 < css.length) out += css[++i]
      else if (ch === quote) quote = ''
      i++
      continue
    }
    if (ch === '"' || ch === "'") {
      quote = ch
      out += ch
      prevSpace = false
      i++
      continue
    }
    if (ch === '/' && css[i + 1] === '*') {
      const end = css.indexOf('*/', i + 2)
      if (end === -1) break
      i = end + 2
      if (!prevSpace && out.length) {
        out += ' '
        prevSpace = true
      }
      continue
    }
    if (/\s/.test(ch)) {
      if (!prevSpace && out.length) {
        out += ' '
        prevSpace = true
      }
      i++
      continue
    }
    out += ch
    prevSpace = false
    i++
  }
  return out.trim()
}

function minifyValue(raw) {
  const lowered = lowerColorsInValue(raw.trim())
  let out = ''
  let quote = ''
  let parenDepth = 0
  for (let i = 0; i < lowered.length; i++) {
    const ch = lowered[i]
    if (quote) {
      out += ch
      if (ch === '\\' && i + 1 < lowered.length) out += lowered[++i]
      else if (ch === quote) quote = ''
      continue
    }
    if (ch === '"' || ch === "'") { quote = ch; out += ch; continue }
    if (ch === '(') { parenDepth++; out += ch; continue }
    if (ch === ')') { if (parenDepth > 0) parenDepth--; out += ch; continue }
    if (ch === ' ') {
      const prev = out[out.length - 1]
      const next = lowered[i + 1]
      if (!next) continue
      if (prev === ',' || prev === '(' || next === ',' || next === ')') continue
      out += ' '
      continue
    }
    out += ch
  }

  {
    const mathStack = []
    let depth = 0
    let folded = ''
    let q = ''
    for (let i = 0; i < out.length; ) {
      const ch = out[i]
      if (q) {
        folded += ch
        if (ch === '\\' && i + 1 < out.length) folded += out[++i]
        else if (ch === q) q = ''
        i++
        continue
      }
      if (ch === '"' || ch === "'") { q = ch; folded += ch; i++; continue }
      if (ch === '(') {
        depth++
        const tail = folded.toLowerCase()
        const isMath = /(?:^|[^a-z0-9_-])(?:calc|min|max|clamp|sin|cos|tan|pow|mod|abs|round|floor|ceil|sqrt)$/.test(tail)
        mathStack.push(isMath ? depth : 0)
        folded += ch
        i++
        continue
      }
      if (ch === ')') {
        if (mathStack.length) mathStack.pop()
        if (depth > 0) depth--
        folded += ch
        i++
        continue
      }
      const inMath = mathStack.some((d) => d > 0)
      if (!inMath) {
        const m = /^([+-]?0)(?:px|em|rem|vw|vh|vmin|vmax|pt|cm|mm|in|ch|ex)(?=[\s,;)!]|$)/i.exec(out.slice(i))
        const prev = folded[folded.length - 1]
        if (m && (!prev || /[\s,:]/.test(prev))) {
          folded += '0'
          i += m[0].length
          continue
        }
      }
      folded += ch
      i++
    }
    out = folded
  }
  return out
}

function minifySelector(raw) {
  let out = ''
  let quote = ''
  for (let i = 0; i < raw.length; i++) {
    const ch = raw[i]
    if (quote) {
      out += ch
      if (ch === '\\' && i + 1 < raw.length) out += raw[++i]
      else if (ch === quote) quote = ''
      continue
    }
    if (ch === '"' || ch === "'") { quote = ch; out += ch; continue }
    if (ch === ' ') {
      const prev = out[out.length - 1]
      const next = raw[i + 1]
      if (!prev || !next) continue
      if (',>+~('.includes(prev) || ',>+~)'.includes(next)) continue
      out += ' '
      continue
    }
    out += ch
  }
  return out.trim()
}

function findMatchingBrace(s, openPos) {
  let depth = 0
  let quote = ''
  for (let i = openPos; i < s.length; i++) {
    const ch = s[i]
    if (quote) {
      if (ch === '\\' && i + 1 < s.length) i++
      else if (ch === quote) quote = ''
      continue
    }
    if (ch === '"' || ch === "'") quote = ch
    else if (ch === '{') depth++
    else if (ch === '}') {
      depth--
      if (depth === 0) return i
    }
  }
  return -1
}

function hasTopLevelAmp(sel) {
  let quote = ''
  for (let i = 0; i < sel.length; i++) {
    const ch = sel[i]
    if (quote) {
      if (ch === '\\' && i + 1 < sel.length) i++
      else if (ch === quote) quote = ''
      continue
    }
    if (ch === '"' || ch === "'") quote = ch
    else if (ch === '&') return true
  }
  return false
}

function replaceAmpOutsideQuotes(sel, parent) {
  let out = ''
  let quote = ''
  for (let i = 0; i < sel.length; i++) {
    const ch = sel[i]
    if (quote) {
      out += ch
      if (ch === '\\' && i + 1 < sel.length) out += sel[++i]
      else if (ch === quote) quote = ''
      continue
    }
    if (ch === '"' || ch === "'") { quote = ch; out += ch; continue }
    if (ch === '&') out += parent
    else out += ch
  }
  return out
}

function combineSelectors(parentList, childList) {
  const parents = splitTopLevel(parentList, ',')
  const children = splitTopLevel(childList, ',')
  const out = []
  for (const p of parents) {
    for (const c of children) {
      if (hasTopLevelAmp(c)) out.push(replaceAmpOutsideQuotes(c, p))
      else out.push(`${p} ${c}`)
    }
  }
  return minifySelector(out.join(','))
}

function compileBlock(src, parentSel = '') {
  let decls = []
  let nested = ''
  let i = 0
  while (i < src.length) {
    while (i < src.length && src[i] === ' ') i++
    if (i >= src.length) break

    let semi = -1
    let brace = -1
    let quote = ''
    let pdepth = 0
    for (let k = i; k < src.length; k++) {
      const ch = src[k]
      if (quote) {
        if (ch === '\\' && k + 1 < src.length) k++
        else if (ch === quote) quote = ''
        continue
      }
      if (ch === '"' || ch === "'") quote = ch
      else if (ch === '(') pdepth++
      else if (ch === ')' && pdepth > 0) pdepth--
      else if (pdepth === 0 && ch === ';' && semi === -1) { semi = k; break }
      else if (pdepth === 0 && ch === '{' && brace === -1) { brace = k; break }
    }

    if (semi !== -1) {
      const stmt = src.slice(i, semi).trim()
      i = semi + 1
      if (!stmt) continue
      if (stmt.startsWith('@')) {
        nested += `${minifySelector(stmt)};`
      } else {
        const colon = stmt.indexOf(':')
        if (colon === -1) continue
        const prop = stmt.slice(0, colon).trim()
        const val = minifyValue(stmt.slice(colon + 1))
        if (prop) decls.push(`${prop}:${val}`)
      }
      continue
    }

    if (brace !== -1) {
      const close = findMatchingBrace(src, brace)
      if (close === -1) break
      const prelude = minifySelector(src.slice(i, brace))
      const rawBody = src.slice(brace + 1, close)
      i = close + 1
      if (!prelude) continue
      if (prelude.startsWith('@')) {
        const low = prelude.toLowerCase()
        if (low.startsWith('@keyframes') || low.startsWith('@font-face')) {
          nested += `${prelude}{${compileBlock(rawBody, '')}}`
        } else if (parentSel) {
          nested += `${prelude}{${compileBlock(rawBody, parentSel)}}`
        } else {
          nested += `${prelude}{${compileBlock(rawBody, '')}}`
        }
      } else {
        const fullSel = parentSel ? combineSelectors(parentSel, prelude) : prelude
        nested += compileBlock(rawBody, fullSel)
      }
      continue
    }

    const tail = src.slice(i).trim()
    if (tail && !tail.startsWith('@')) {
      const colon = tail.indexOf(':')
      if (colon !== -1) {
        const prop = tail.slice(0, colon).trim()
        const val = minifyValue(tail.slice(colon + 1))
        if (prop) decls.push(`${prop}:${val}`)
      }
    }
    break
  }

  let out = ''
  if (parentSel) {
    if (decls.length) out += `${parentSel}{${decls.join(';')}}`
    out += nested
  } else {
    if (decls.length) out += decls.join(';')
    out += nested
  }
  return out
}

export function compileCss(code, _filename = 'styles.css') {
  const input = typeof code === 'string' ? code : code.toString('utf8')
  return compileBlock(stripCommentsAndNormalize(input))
}

async function compileTailwind(id, projectRoot) {
  const dir = await mkdtemp(path.join(os.tmpdir(), 'rcx-tailwind-'))
  const output = path.join(dir, 'styles.css')
  try {
    execFileSync(process.execPath, [tailwindCli, '--input', id, '--output', output], {
      cwd: projectRoot,
      stdio: 'inherit'
    })
    return await readFile(output, 'utf8')
  } finally {
    await rm(dir, { recursive: true, force: true })
  }
}

export function css(target, projectRoot) {
  return {
    name: 'css',
    resolveId(source) {
      if (source === '\0rcx-styles') return source
    },
    async load(id) {
      if (!id.endsWith('.css')) return
      const input = await readFile(id, 'utf8')
      const css = /@import\s+["']tailwindcss["']/.test(input)
        ? await compileTailwind(id, projectRoot)
        : input
      const source = compileCss(css, id)
      const stylesModule = fileURLToPath(new URL('../src/styles.js', import.meta.url))
      const code =
        target === 'web'
          ? `const s = document.createElement('style'); s.textContent = ${JSON.stringify(source)}; document.head.appendChild(s)`
          : `import { loadStylesheet } from ${JSON.stringify(stylesModule)}; loadStylesheet(${JSON.stringify(source)})`
      return { code, moduleType: 'js', moduleSideEffects: true }
    }
  }
}
