import { readFile, writeFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')

const NON_STYLE_PROPS = new Set([
  'id',
  'class-name',
  'style',
  'children',
  'unhandled',
  'text',
  'runs',
  'href',
  'value',
  'checked',
  'placeholder',
  'multiline',
  'horizontal',
  'src',
  'html',
  'java-script-enabled',
  'disabled',
  'accessible',
  'accessibility-label',
  'accessibility-hint',
  'accessibility-role',
  'accessibility-state',
  'accessibility-value',
  'accessibility-live-region',
  'accessibility-elements-hidden',
  'important-for-accessibility',
  'pressable',
  'scrollable',
  'container-name'
])

const CSS_PREFIXES = [
  'align-', 'animation', 'aspect-', 'backdrop-', 'background', 'border', 'bottom',
  'box-', 'clip-', 'color', 'column-', 'container-', 'content', 'direction',
  'display', 'end', 'filter', 'flex', 'font-', 'gap', 'grid-', 'height',
  'justify-', 'left', 'letter-', 'line-', 'margin', 'mask-', 'max-', 'min-',
  'mix-', 'object-', 'opacity', 'order', 'overflow', 'padding', 'perspective',
  'position', 'right', 'rotate', 'row-', 'scale', 'start', 'text-', 'top',
  'transform', 'transition', 'translate', 'visibility', 'white-', 'width',
  'word-', 'z-index'
]

function isPlausibleCssProp(kebab) {
  return CSS_PREFIXES.some((p) => (p.endsWith('-') ? kebab.startsWith(p) : kebab === p || kebab.startsWith(`${p}-`)))
}

function toKebab(prop) {
  return prop.replace(/([a-z0-9])([A-Z])/g, '$1-$2').toLowerCase()
}

function addProp(set, raw, { strict = true } = {}) {
  if (!raw || !/^[a-zA-Z][a-zA-Z0-9-]*$/.test(raw)) return
  const kebab = toKebab(raw)
  if (NON_STYLE_PROPS.has(kebab)) return
  if (strict && !isPlausibleCssProp(kebab)) return
  set.add(kebab)
}

function extractFromMatches(text, regex, set, opts) {
  for (const match of text.matchAll(regex)) {
    addProp(set, match[1], opts)
  }
}

function extractAnnotations(text, set) {
  for (const match of text.matchAll(/@rcx-prop:\s*([a-zA-Z0-9-,\s]+)/g)) {
    for (const part of match[1].split(',')) {
      addProp(set, part.trim(), { strict: false })
    }
  }
}

function extractArrayConstants(text, name) {
  const m = text.match(new RegExp(`\\b${name}\\s*=\\s*[\\{\\[]([^\\}\\]]+)[\\}\\]]`))
  if (!m) return []
  return [...m[1].matchAll(/"([a-zA-Z]+)"/g)].map((x) => x[1])
}

function expandLoopPatterns(text, set) {
  const sides = extractArrayConstants(text, '(?:SIDES|sides)')
  const corners = extractArrayConstants(text, '(?:CORNERS|corners)')
  if (sides.length) {
    for (const m of text.matchAll(/border(?:\"\s*\+\s*(?:SIDES|sides)\[\w+\]\s*\+\s*\"|\\\(\$0\))(Width|Color|Style)/g)) {
      for (const s of sides) addProp(set, `border${s}${m[1]}`)
    }
  }
  if (corners.length) {
    for (const m of text.matchAll(/border(?:\"\s*\+\s*(?:CORNERS|corners)\[\w+\]\s*\+\s*\"|\\\(\$0\))(Radius)/g)) {
      for (const c of corners) addProp(set, `border${c}${m[1]}`)
    }
  }
}

function formatCppSet(set) {
  return [...set].sort().map((p) => `      "${p}",`).join('\n')
}

export async function generateSupportedProps() {
  const common = new Set()
  const android = new Set()
  const ios = new Set()

  // 1. Shared C++ core / Yoga layout properties
  const rcxCpp = await readFile(path.join(root, 'core/rcx.cpp'), 'utf8')
  extractFromMatches(rcxCpp, /\bkey\s*==\s*"([a-zA-Z][a-zA-Z0-9]*)"/g, common)
  extractFromMatches(rcxCpp, /\bsize\("([a-zA-Z][a-zA-Z0-9]*)"/g, common)
  extractFromMatches(rcxCpp, /\bbox\("([a-zA-Z][a-zA-Z0-9]*)"/g, common)
  extractFromMatches(rcxCpp, /\btext\("([a-zA-Z][a-zA-Z0-9]*)"\)/g, common)
  extractFromMatches(rcxCpp, /\bread\("([a-zA-Z][a-zA-Z0-9]*)"\)/g, common)
  extractAnnotations(rcxCpp, common)

  for (const prefix of ['margin', 'padding']) {
    common.add(prefix)
    for (const side of ['top', 'right', 'bottom', 'left', 'horizontal', 'vertical', 'start', 'end']) {
      common.add(`${prefix}-${side}`)
    }
  }
  for (const side of ['top', 'right', 'bottom', 'left', 'start', 'end']) common.add(side)

  // Properties handled directly by ssi.hpp / rcx.cpp engine (animations, transitions, pseudo, container, shorthands)
  for (const extra of [
    'animation', 'animation-name', 'animation-duration', 'animation-timing-function',
    'animation-delay', 'animation-iteration-count', 'animation-direction', 'animation-fill-mode',
    'transition', 'transition-property', 'transition-duration', 'transition-timing-function',
    'transition-delay', 'content', 'container-type', 'container-name',
    'background', 'border', 'border-style', 'color'
  ]) {
    common.add(extra)
  }

  // 2. Android host sources
  for (const file of [
    'android/app/src/main/java/dev/rcx/Host.java',
    'android/app/src/main/java/dev/rcx/Skin.java',
    'android/app/src/main/java/dev/rcx/Effects.java'
  ]) {
    const java = await readFile(path.join(root, file), 'utf8')
    extractFromMatches(java, /\bprops\.opt(?:String|Double|Int|Boolean|JSONObject|JSONArray)\("([a-zA-Z][a-zA-Z0-9]*)"/g, android)
    extractFromMatches(java, /\bprops\.has\("([a-zA-Z][a-zA-Z0-9]*)"\)/g, android)
    expandLoopPatterns(java, android)
    extractAnnotations(java, android)
  }

  // 3. iOS host sources
  const swift = await readFile(path.join(root, 'ios/Sources/App.swift'), 'utf8')
  extractFromMatches(swift, /\bread\("([a-zA-Z][a-zA-Z0-9]*)"\)/g, ios)
  extractFromMatches(swift, /\bnumber\("([a-zA-Z][a-zA-Z0-9]*)"\)/g, ios)
  extractFromMatches(swift, /\bvalue\("([a-zA-Z][a-zA-Z0-9]*)"\)/g, ios)
  extractFromMatches(swift, /\bprops\["([a-zA-Z][a-zA-Z0-9]*)"\]/g, ios)
  expandLoopPatterns(swift, ios)
  extractAnnotations(swift, ios)

  // Merge common into each platform set
  for (const p of common) {
    android.add(p)
    ios.add(p)
  }

  const all = new Set([...android, ...ios])

  const header = `// Auto-generated by cli/gen-supported-props.mjs — do not edit manually.
// Discovers supported CSS properties per platform from core/rcx.cpp, Android, and iOS sources.
// Use "
#pragma once

#include <string>
#include <unordered_set>

namespace rcx {

inline bool isGeneratedSupportedProperty(const std::string& lowerKebabProp) {
#if defined(__ANDROID__)
  static const std::unordered_set<std::string> kSupported = {
${formatCppSet(android)}
  };
#elif defined(__APPLE__)
  static const std::unordered_set<std::string> kSupported = {
${formatCppSet(ios)}
  };
#else
  static const std::unordered_set<std::string> kSupported = {
${formatCppSet(all)}
  };
#endif
  return kSupported.count(lowerKebabProp) > 0;
}

inline bool isGeneratedSupportedValue(const std::string& lowerKebabProp, const std::string& lowerVal) {
  if (lowerKebabProp == "display") {
    return lowerVal == "flex" || lowerVal == "block" || lowerVal == "grid" || lowerVal == "none";
  }
  if (lowerKebabProp == "overflow") {
    return lowerVal == "visible" || lowerVal == "hidden" || lowerVal == "scroll";
  }
  if (lowerKebabProp == "position") {
    return lowerVal == "relative" || lowerVal == "absolute" || lowerVal == "static";
  }
  if (lowerKebabProp == "flex-direction") {
    return lowerVal == "row" || lowerVal == "column" || lowerVal == "row-reverse" || lowerVal == "column-reverse";
  }
  if (lowerKebabProp == "flex-wrap") {
    return lowerVal == "nowrap" || lowerVal == "wrap" || lowerVal == "wrap-reverse";
  }
  if (lowerKebabProp == "object-fit") {
    return lowerVal == "cover" || lowerVal == "contain" || lowerVal == "fill";
  }
  return true;
}

}
`
  const outPath = path.join(root, 'core/generated_supported_props.hpp')
  await writeFile(outPath, header, 'utf8')
  return {
    common: common.size,
    android: android.size,
    ios: ios.size,
    all: all.size,
    outPath
  }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const stats = await generateSupportedProps()
  console.log(
    `Generated ${stats.outPath} (common: ${stats.common}, android: ${stats.android}, ios: ${stats.ios}, union: ${stats.all}).`
  )
}
