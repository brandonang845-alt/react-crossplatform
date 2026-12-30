import names from 'color-name'

export function color(value) {
  if (value === 'transparent') return '#00000000'
  if (names[value]) return '#' + names[value].map((n) => n.toString(16).padStart(2, '0')).join('') + 'ff'
  const hex = /^#([0-9a-f]{3,8})$/i.exec(value)?.[1]
  if (!hex) return value
  const full = hex.length < 5 ? [...hex].map((c) => c + c).join('') : hex
  return '#' + full.padEnd(8, 'f')
}
