import { color } from './color.js'

const sheet = {
  'rcx-h1': { fontSize: 32, fontWeight: 700 },
  'rcx-h2': { fontSize: 24, fontWeight: 700 },
  'rcx-h3': { fontSize: 18.72, fontWeight: 700 },
  'rcx-h4': { fontSize: 16, fontWeight: 700 },
  'rcx-h5': { fontSize: 13.28, fontWeight: 700 },
  'rcx-h6': { fontSize: 10.72, fontWeight: 700 },
  'rcx-link': { color: '#2563ebff' },
  'rcx-button': { paddingTop: 10, paddingBottom: 10, paddingLeft: 16, paddingRight: 16, borderRadius: 8, backgroundColor: '#2563ebff', display: 'flex', flexDirection: 'column', alignItems: 'center' },
  'rcx-button-disabled': { opacity: 0.5 },
  'rcx-button-text': { color: '#ffffffff', fontWeight: 600 }
}
const order = ['rcx-h1', 'rcx-h2', 'rcx-h3', 'rcx-h4', 'rcx-h5', 'rcx-h6', 'rcx-link', 'rcx-button', 'rcx-button-disabled', 'rcx-button-text']

export function register(styles) {
  for (const name in styles) {
    sheet[name] = { ...sheet[name], ...styles[name] }
    if (!order.includes(name)) order.push(name)
  }
}

export function resolve(className = '', style) {
  const names = className.split(/\s+/).filter((n) => sheet[n])
  names.sort((a, b) => order.indexOf(a) - order.indexOf(b))
  const merged = Object.assign({}, ...names.map((n) => sheet[n]), style)
  for (const key in merged) {
    if (/color$/i.test(key)) merged[key] = color(merged[key])
  }
  return merged
}
