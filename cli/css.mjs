import { transform } from 'lightningcss'
import { color } from '../src/color.js'
import * as csstree from 'css-tree'
import { readFile } from 'node:fs/promises'
import { fileURLToPath } from 'node:url'

const sides = ['top', 'right', 'bottom', 'left']

const camel = (name) => name.replace(/-(\w)/g, (_, c) => c.toUpperCase())

const words = (value) =>
  [...csstree.parse(value, { context: 'value' }).children].filter((n) => n.type !== 'WhiteSpace').map((n) => csstree.generate(n))

function flex(parts) {
  const [first] = parts
  if (first === 'none') return ['0', '0', 'auto']
  if (first === 'auto') return ['1', '1', 'auto']
  if (first === 'initial') return ['0', '1', 'auto']
  const isNumber = (part) => /^[\d.]+$/.test(part)
  const basis = parts.find((part) => !isNumber(part)) ?? '0%'
  const [grow = '1', shrink = '1'] = parts.filter(isNumber)
  return [grow, shrink, basis]
}

function expand(property, value) {
  const parts = words(value)
  if (property === 'margin' || property === 'padding') {
    const [t, r = t, b = t, l = r] = parts
    return [t, r, b, l].map((v, i) => [`${property}-${sides[i]}`, v])
  }
  if (property === 'gap') return [['row-gap', parts[0]], ['column-gap', parts[1] ?? parts[0]]]
  if (property === 'background') return [['background-color', value]]
  if (property === 'flex') {
    const [grow, shrink, basis] = flex(parts)
    return [['flex-grow', grow], ['flex-shrink', shrink], ['flex-basis', basis]]
  }
  if (property === 'flex-flow') return parts.map((p) => [p.includes('wrap') ? 'flex-wrap' : 'flex-direction', p])
  if (property === 'border') {
    return parts.filter((p) => p !== 'solid').map((p) => [/^[\d.]/.test(p) ? 'border-width' : 'border-color', p])
  }
  return [[property, value]]
}

function declaration(property, value, baseFontSize, rootFontSize) {
  if (property === 'font-weight') return value === 'bold' ? 700 : value === 'normal' ? 400 : Number(value)
  const number = /^(-?[\d.]+)([a-z]*)$/.exec(value)
  if (number) {
    const n = Number(number[1])
    const unit = number[2]
    if (!unit || unit === 'px') return n
    if (unit === 'rem') return n * rootFontSize
    if (unit === 'em') return n * baseFontSize
    return value
  }
  return color(value)
}

function extractRootFontSize(ast) {
  for (const rule of ast.children) {
    if (rule.type !== 'Rule' || !rule.prelude?.children) continue
    const text = csstree.generate(rule.prelude).trim()
    if (text !== ':root' && text !== 'html') continue
    for (const node of rule.block.children) {
      if (node.type === 'Declaration' && node.property === 'font-size') {
        const match = /^([\d.]+)px$/.exec(node.value.value.trim())
        if (match) return Number(match[1])
      }
    }
  }
  return 16
}

function extractRuleFontSize(rule, rootFontSize) {
  for (const node of rule.block.children) {
    if (node.type === 'Declaration' && node.property === 'font-size') {
      const value = node.value.value.trim()
      const match = /^([\d.]+)([a-z]*)$/.exec(value)
      if (!match) continue
      const n = Number(match[1])
      if (match[2] === 'rem') return n * rootFontSize
      if (!match[2] || match[2] === 'px') return n
    }
  }
  return rootFontSize
}

function nativeStyles(source) {
  const ast = csstree.parse(source, { parseValue: false })
  const rootFontSize = extractRootFontSize(ast)
  const styles = {}
  for (const rule of ast.children) {
    if (rule.type !== 'Rule' || !rule.prelude?.children) continue
    const ruleFontSize = extractRuleFontSize(rule, rootFontSize)
    for (const selector of rule.prelude.children) {
      const parts = [...selector.children]
      const target = [...parts].reverse().find((p) => p.type === 'ClassSelector')
      if (!target) continue
      const style = (styles[target.name] ??= {})
      for (const node of rule.block.children) {
        if (node.type !== 'Declaration') continue
        for (const [key, value] of expand(node.property, node.value.value.trim())) {
          style[camel(key)] = declaration(key, value, ruleFontSize, rootFontSize)
        }
      }
    }
  }
  return styles
}

export function css(target) {
  return {
    name: 'css',
    resolveId(source) {
      if (source === '\0rcx-styles') return source
    },
    async load(id) {
      if (!id.endsWith('.css')) return
      const result = transform({ filename: id, code: await readFile(id), minify: true })
      const source = result.code.toString()
      const code =
        target === 'web'
          ? `const s = document.createElement('style'); s.textContent = ${JSON.stringify(source)}; document.head.appendChild(s)`
          : `import { register } from ${JSON.stringify(fileURLToPath(new URL('../src/styles.js', import.meta.url)))}; register(${JSON.stringify(nativeStyles(source))})`
      return { code, moduleType: 'js', moduleSideEffects: true }
    }
  }
}
