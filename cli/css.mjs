import { transform } from 'lightningcss'
import { readFile } from 'node:fs/promises'
import { fileURLToPath } from 'node:url'

const LEGACY_COLOR_TARGETS = {
  chrome: 60 << 16,
  safari: 11 << 16,
  firefox: 55 << 16
}

export function compileCss(code, filename = 'styles.css') {
  const result = transform({
    filename,
    code: typeof code === 'string' ? Buffer.from(code) : code,
    minify: true,
    targets: LEGACY_COLOR_TARGETS
  })
  return result.code.toString()
}

export function css(target) {
  return {
    name: 'css',
    resolveId(source) {
      if (source === '\0rcx-styles') return source
    },
    async load(id) {
      if (!id.endsWith('.css')) return
      const source = compileCss(await readFile(id), id)
      const stylesModule = fileURLToPath(new URL('../src/styles.js', import.meta.url))
      const code =
        target === 'web'
          ? `const s = document.createElement('style'); s.textContent = ${JSON.stringify(source)}; document.head.appendChild(s)`
          : `import { loadStylesheet } from ${JSON.stringify(stylesModule)}; loadStylesheet(${JSON.stringify(source)})`
      return { code, moduleType: 'js', moduleSideEffects: true }
    }
  }
}
