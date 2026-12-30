import { cp, writeFile } from 'node:fs/promises'
import { existsSync, readdirSync } from 'node:fs'
import path from 'node:path'
import { createInterface } from 'node:readline/promises'

const packagePattern = /^[a-z]\w*(\.[a-z]\w*)+$/i

async function promptPackageName(defaultId) {
  const rl = createInterface({ input: process.stdin, output: process.stdout })
  try {
    while (true) {
      const answer = (await rl.question(`Package name (${defaultId}): `)).trim()
      const id = answer || defaultId
      if (packagePattern.test(id)) return id
      console.log('Package name must be dotted (e.g. com.example.myapp)')
    }
  } finally {
    rl.close()
  }
}

export async function createProject(framework, target, packageName) {
  if (existsSync(target) && readdirSync(target).length) throw new Error(`${target} is not empty`)
  const slug = path.basename(target).toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '') || 'app'
  const defaultId = `com.example.${/^[a-z]/.test(slug) ? '' : 'app'}${slug.replace(/-/g, '')}`
  let id
  if (packageName) {
    if (!packagePattern.test(packageName)) throw new Error('Package name must be dotted (e.g. com.example.myapp)')
    id = packageName
  } else {
    id = await promptPackageName(defaultId)
  }
  const skip = new Set(['node_modules', 'dist'])
  await cp(path.join(framework, 'example'), target, { recursive: true, filter: (file) => !skip.has(path.basename(file)) })
  const json = (file, value) => writeFile(path.join(target, file), JSON.stringify(value, null, 2) + '\n')
  await json('rcx.config.json', { name: path.basename(target), id, entry: 'index.jsx' })
  await json('package.json', {
    name: slug,
    version: '0.1.0',
    private: true,
    type: 'module',
    scripts: { build: 'rcx build', 'build:web': 'rcx build web', 'build:android': 'rcx build android', 'build:ios': 'rcx build ios' },
    dependencies: { 'react-crossplatform': `file:${path.relative(target, framework) || '.'}` }
  })
  await writeFile(path.join(target, '.gitignore'), 'node_modules\ndist\n')
  await json('tsconfig.json', {
    compilerOptions: {
      strict: true,
      noEmit: true,
      target: 'ES2022',
      module: 'ESNext',
      moduleResolution: 'Bundler',
      jsx: 'react-jsx',
      jsxImportSource: 'rcx',
      paths: {
        rcx: ['./node_modules/react-crossplatform/src/index.d.ts'],
        'rcx/jsx-runtime': ['./node_modules/react-crossplatform/src/jsx-runtime.d.ts']
      }
    },
    include: ['modules', '*.ts', '*.tsx', 'src']
  })
}
