import { rolldown } from 'rolldown'
import { transformAsync } from '@babel/core'
import { mkdir, writeFile } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { css } from './css.mjs'
import { platformBlocks } from './platform.mjs'
import { injectKinds } from './spec.mjs'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const src = (file) => path.join(root, 'src', file)

const hermes = {
  name: 'hermes-lowering',
  async renderChunk(code) {
    const result = await transformAsync(code, {
      babelrc: false,
      configFile: false,
      sourceType: 'script',
      compact: false,
      plugins: [
        '@babel/plugin-transform-async-generator-functions',
        '@babel/plugin-transform-async-to-generator',
        '@babel/plugin-transform-class-static-block',
        '@babel/plugin-transform-private-property-in-object',
        '@babel/plugin-transform-private-methods',
        '@babel/plugin-transform-class-properties',
        '@babel/plugin-transform-classes',
        '@babel/plugin-transform-block-scoping'
      ]
    })
    return { code: result.code, map: null }
  }
}

function nativeSpecs(modules) {
  const files = new Set(modules.map((m) => m.file))
  return {
    name: 'native-specs',
    transform(code, id) {
      if (files.has(id)) return { code: injectKinds(code, id), map: null }
    }
  }
}

function mainReact() {
  const stub = src('platform/react-main.cjs')
  return {
    name: 'main-react',
    resolveId(source, importer) {
      if (source === 'react' && importer !== stub) return stub
      return null
    }
  }
}

function nativeEntry(entry) {
  const id = '\0rcx-entry'
  return {
    name: 'native-entry',
    resolveId: (source) => (source === id ? id : null),
    load: (source) =>
      source === id ? `import ${JSON.stringify(src('platform/polyfills.js'))}\nimport ${JSON.stringify(entry)}` : null
  }
}

function ssrEntry(entry) {
  const id = '\0rcx-ssr-entry'
  return {
    name: 'ssr-entry',
    resolveId: (source) => (source === id ? id : null),
    load: (source) =>
      source === id
        ? `import { createElement } from 'react'\nimport { renderToString } from 'react-dom/server'\nimport App from ${JSON.stringify(entry)}\nexport function renderHTML() { return renderToString(createElement(App)) }`
        : null
  }
}

async function bundleTarget(entry, modules, target, output, projectRoot) {
  const web = target === 'web'
  const ssr = target === 'ssr'
  const bundle = await rolldown({
    input: web ? entry : ssr ? '\0rcx-ssr-entry' : '\0rcx-entry',
    onLog(level, log, handler) {
      if (log.code === 'UNRESOLVED_IMPORT') throw new Error(log.message)
      handler(level, log)
    },
    platform: web ? 'browser' : ssr ? 'node' : 'neutral',
    moduleTypes: { '.png': 'dataurl', '.jpg': 'dataurl', '.jpeg': 'dataurl', '.webp': 'dataurl' },
    resolve: {
      ...(!web && !ssr && { mainFields: ['module', 'main'], conditionNames: ['import', 'default'] }),
      extensions: [...['.tsx', '.ts', '.jsx', '.js'].map((e) => (web || ssr ? '.web' : '.native') + e), '.tsx', '.ts', '.jsx', '.js'],
      alias: {
        'rcx/jsx-runtime': src('jsx-runtime.js'),
        'rcx/primitives': src(web || ssr ? 'platform/primitives.web.js' : 'platform/primitives.native.js'),
        'rcx/render': src(web || ssr ? 'platform/render.web.js' : 'platform/render.native.js'),
        rcx: src('index.js')
      },
      modules: [path.join(root, 'node_modules'), 'node_modules']
    },
    transform: {
      jsx: { runtime: 'automatic', importSource: 'rcx', development: false },
      define: { 'process.env.NODE_ENV': '"production"' }
    },
    plugins: [
      !web && !ssr && nativeEntry(entry),
      target === 'main' && mainReact(),
      ssr && ssrEntry(entry),
      nativeSpecs(modules),
      platformBlocks(target),
      css(target, projectRoot),
      !web && !ssr && hermes
    ].filter(Boolean)
  })
  if (web) {
    await bundle.write({ dir: output, format: 'esm', minify: false, codeSplitting: true })
  } else if (ssr) {
    await bundle.write({ file: output, format: 'esm', minify: false })
  } else {
    await bundle.write({ file: output, format: 'iife', minify: false })
  }
  await bundle.close()
}

export async function bundleWeb({ entry, modules, dir, projectRoot }) {
  await mkdir(dir, { recursive: true })
  await bundleTarget(entry, modules, 'web', dir, projectRoot)
  const entryName = path.basename(entry, path.extname(entry)) + '.js'
  await writeFile(
    path.join(dir, 'index.html'),
    `<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><div id="root"></div><script type="module" src="${entryName}"></script>`
  )
}

export async function bundleSSR({ entry, modules, dir, projectRoot }) {
  await mkdir(dir, { recursive: true })
  await bundleTarget(entry, modules, 'ssr', path.join(dir, 'server.js'), projectRoot)
}

export async function bundleNative({ entry, modules, dir, projectRoot }) {
  await mkdir(dir, { recursive: true })
  await bundleTarget(entry, modules, 'main', path.join(dir, 'main.js'), projectRoot)
  await bundleTarget(entry, modules, 'background', path.join(dir, 'background.js'), projectRoot)
}
