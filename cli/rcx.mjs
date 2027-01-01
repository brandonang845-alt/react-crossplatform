#!/usr/bin/env node
import { spawnSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import { readFile, rm } from 'node:fs/promises'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { parseArgs } from 'node:util'
import { bundleNative, bundleSSR, bundleWeb } from './build.mjs'
import { androidProject, iosProject } from './native.mjs'
import { createProject } from './scaffold.mjs'
import { findModules } from './spec.mjs'

const framework = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')

const help = `rcx create <directory> [--package com.example.app]
rcx build [web|ssr|android|ios|all] [--project dir]`

function run(command, args, cwd) {
  const result = spawnSync(command, args, { cwd, stdio: 'inherit' })
  if (result.error?.code === 'ENOENT') throw new Error(`${command} is not installed`)
  if (result.status !== 0) throw new Error(`${command} failed`)
}

function typecheck(project) {
  if (!existsSync(path.join(project, 'tsconfig.json'))) return
  const result = spawnSync('tsc', ['--noEmit'], { cwd: project, stdio: 'inherit' })
  if (result.error?.code === 'ENOENT') {
    throw new Error('TypeScript compiler (tsc) is required to type-check this project. Install typescript.')
  }
  if (result.status !== 0) throw new Error('TypeScript type check failed')
}

function compileAndroid(dir) {
  const { RCX_YOGA_DIR: yoga, RCX_HERMES_DIR: hermes, RCX_HERMES_LIBS: libs } = process.env
  if (!yoga || !hermes || !libs) return console.log(`Android project written to ${dir}. Set RCX_YOGA_DIR, RCX_HERMES_DIR and RCX_HERMES_LIBS to compile it.`)
  run('gradle', ['assembleDebug', `-PyogaDir=${path.resolve(yoga)}`, `-PhermesDir=${path.resolve(hermes)}`, `-PhermesLibs=${path.resolve(libs)}`], dir)
}

function compileIos(dir) {
  const { RCX_YOGA_DIR: yoga, RCX_HERMES_DIR: hermes, RCX_HERMES_FRAMEWORK: binary } = process.env
  if (process.platform !== 'darwin' || !yoga || !hermes || !binary) {
    return console.log(`iOS project written to ${dir}. On macOS set RCX_YOGA_DIR, RCX_HERMES_DIR and RCX_HERMES_FRAMEWORK to compile it.`)
  }
  Object.assign(process.env, { YOGA_DIR: path.resolve(yoga), HERMES_DIR: path.resolve(hermes), HERMES_FRAMEWORK: path.resolve(binary) })
  run('xcodegen', [], dir)
  run('xcodebuild', ['-project', 'App.xcodeproj', '-scheme', 'App', '-sdk', 'iphonesimulator', '-derivedDataPath', 'build', 'build'], dir)
}

async function build(project, target) {
  if (!['web', 'ssr', 'android', 'ios', 'all'].includes(target)) throw new Error(`Unknown target "${target}"`)
  const file = path.join(project, 'rcx.config.json')
  if (!existsSync(file)) throw new Error(`No rcx.config.json in ${project}`)
  const config = JSON.parse(await readFile(file, 'utf8'))
  if (!config.name || !/^[a-z]\w*(\.[a-z]\w*)+$/i.test(config.id ?? '')) throw new Error('rcx.config.json needs "name" and a dotted "id"')
  typecheck(project)
  const modules = await findModules(project)
  const entry = path.resolve(project, config.entry ?? 'index.jsx')
  const dist = path.join(project, 'dist')
  const wants = (name) => target === name || target === 'all'

  if (wants('web')) {
    await rm(path.join(dist, 'web'), { recursive: true, force: true })
    await bundleWeb({ entry, modules, dir: path.join(dist, 'web'), projectRoot: project })
  }
  if (wants('ssr')) {
    await rm(path.join(dist, 'ssr'), { recursive: true, force: true })
    await bundleSSR({ entry, modules, dir: path.join(dist, 'ssr'), projectRoot: project })
  }
  for (const [name, generate, assets, compile] of [
    ['android', androidProject, 'app/src/main/assets', compileAndroid],
    ['ios', iosProject, 'Resources', compileIos]
  ]) {
    if (!wants(name)) continue
    const out = path.join(dist, name)
    for (const stale of ['app/src', 'Sources', 'Generated', 'Modules', 'Resources']) await rm(path.join(out, stale), { recursive: true, force: true })
    await generate({ framework, out, config, modules })
    await bundleNative({ entry, modules, dir: path.join(out, assets), projectRoot: project })
    compile(out)
  }
}

try {
  const { values, positionals } = parseArgs({
    allowPositionals: true,
    options: {
      project: { type: 'string', default: '.' },
      package: { type: 'string' }
    }
  })
  const [command, argument] = positionals
  const project = path.resolve(values.project)
  if (command === 'create' && argument) {
    await createProject(framework, path.resolve(argument), values.package)
    console.log(`Created ${argument}. Next: cd ${argument} && npm install && npm run build`)
  } else if (command === 'build') {
    await build(project, argument ?? 'all')
  } else {
    console.log(help)
    process.exitCode = command ? 1 : 0
  }
} catch (error) {
  console.error(error.message)
  process.exitCode = 1
}
