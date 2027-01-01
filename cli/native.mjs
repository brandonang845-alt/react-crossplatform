import { cp, mkdir, readFile, readdir, writeFile } from 'node:fs/promises'
import { existsSync } from 'node:fs'
import path from 'node:path'
import { java } from './generate/java.mjs'
import { swiftRegistry, swiftSpec } from './generate/swift.mjs'
import { objcHeader, objcSource } from './generate/objc.mjs'

const write = async (file, text) => {
  await mkdir(path.dirname(file), { recursive: true })
  await writeFile(file, text)
}

async function sources(module, platform, pattern) {
  const dir = path.join(module.dir, platform)
  const files = existsSync(dir) ? (await readdir(dir, { recursive: true })).filter((f) => pattern.test(f)) : []
  if (!files.length) throw new Error(`${module.name} has no ${platform} implementation. Add sources to ${dir}`)
  return files.map((f) => path.join(dir, f))
}

const unique = (modules, pick) => [...new Set(modules.flatMap((m) => pick(m.config) ?? []))]

const xml = (text) => String(text).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c])

const groovyString = (text) => String(text).replace(/\\/g, '\\\\').replace(/'/g, "\\'")

export async function androidProject({ framework, out, config, modules }) {
  const main = path.join(out, 'app/src/main')
  await cp(path.join(framework, 'android/app/src/main'), main, { recursive: true })
  await cp(path.join(framework, 'core'), path.join(out, '../core'), { recursive: true })

  let kotlin = false
  for (const module of modules) {
    for (const file of await sources(module, 'android', /\.(java|kt)$/)) {
      if (!/^\s*package\s+dev\.rcx\.modules\b/m.test(await readFile(file, 'utf8'))) throw new Error(`${file}: must declare "package dev.rcx.modules"`)
      kotlin ||= file.endsWith('.kt')
      await cp(file, path.join(main, 'java/dev/rcx/modules/app', module.name, path.basename(file)))
    }
  }
  for (const [name, text] of Object.entries(java(modules))) await write(path.join(main, 'java/dev/rcx/modules', name), text)

  const defaultPermissions = config.android?.internet === false ? [] : ['android.permission.INTERNET']
  const permissions = [...new Set([...defaultPermissions, ...unique(modules, (c) => c.android?.permissions)])]
  await write(
    path.join(main, 'AndroidManifest.xml'),
    `<manifest xmlns:android="http://schemas.android.com/apk/res/android">
${permissions.map((p) => `  <uses-permission android:name="${xml(p)}" />`).join('\n')}
  <application android:label="${xml(config.name)}" android:theme="@android:style/Theme.Material.Light.NoActionBar">
    <activity android:name=".MainActivity" android:exported="true" android:configChanges="orientation|screenSize|screenLayout|keyboardHidden|uiMode" android:windowSoftInputMode="adjustResize">
      <intent-filter>
        <action android:name="android.intent.action.MAIN" />
        <category android:name="android.intent.category.LAUNCHER" />
      </intent-filter>
    </activity>
  </application>
</manifest>
`
  )
  await write(
    path.join(out, 'settings.gradle'),
    `pluginManagement { repositories { google(); mavenCentral(); gradlePluginPortal() } }
dependencyResolutionManagement { repositories { google(); mavenCentral() } }
rootProject.name = 'app'
include ':app'
`
  )
  await write(
    path.join(out, 'build.gradle'),
    `plugins {
  id 'com.android.application' version '8.7.3' apply false
  id 'org.jetbrains.kotlin.android' version '2.1.0' apply false
}
`
  )
  await write(path.join(out, 'gradle.properties'), 'android.useAndroidX=true\n')
  const dependencies = unique(modules, (c) => c.android?.dependencies)
  const minSdk = Number.isInteger(config.android?.minSdk) ? config.android.minSdk : 33
  const compileSdk = Number.isInteger(config.android?.compileSdk) ? config.android.compileSdk : 35
  const targetSdk = Number.isInteger(config.android?.targetSdk) ? config.android.targetSdk : compileSdk
  const abis = Array.isArray(config.android?.abis) && config.android.abis.length
    ? config.android.abis
    : ['arm64-v8a', 'armeabi-v7a', 'x86_64']
  const abiList = abis.map((abi) => `'${groovyString(abi)}'`).join(', ')
  await write(
    path.join(out, 'app/build.gradle'),
    `plugins {
  id 'com.android.application'
${kotlin ? "  id 'org.jetbrains.kotlin.android'\n" : ''}}

android {
  namespace 'dev.rcx'
  compileSdk ${compileSdk}
  ndkVersion findProperty('ndkVersion') ?: '28.0.13004108'
  defaultConfig {
    applicationId '${groovyString(config.id)}'
    minSdk ${minSdk}
    targetSdk ${targetSdk}
    versionCode((System.getenv('RCX_VERSION_CODE') ?: '${Number(config.versionCode) || 1}').toInteger())
    versionName '${String(config.version ?? '1.0').replace(/[^\w.+-]/g, '')}'
    ndk { abiFilters ${abiList} }
    externalNativeBuild {
      cmake {
        arguments "-DANDROID_STL=c++_shared", "-DYOGA_DIR=\${findProperty('yogaDir')}", "-DHERMES_DIR=\${findProperty('hermesDir')}", "-DHERMES_LIBS=\${findProperty('hermesLibs')}"
      }
    }
  }
  signingConfigs {
    debug {
      def keystore = System.getenv('RCX_DEBUG_KEYSTORE')
      if (keystore) {
        storeFile file(keystore)
        storePassword System.getenv('RCX_DEBUG_KEYSTORE_PASSWORD') ?: System.getenv('RCX_KEYSTORE_PASSWORD')
        keyAlias System.getenv('RCX_DEBUG_KEY_ALIAS') ?: System.getenv('RCX_KEY_ALIAS')
        keyPassword System.getenv('RCX_DEBUG_KEY_PASSWORD') ?: System.getenv('RCX_DEBUG_KEYSTORE_PASSWORD') ?: System.getenv('RCX_KEYSTORE_PASSWORD')
      }
    }
    release {
      def keystore = System.getenv('RCX_KEYSTORE')
      if (keystore) {
        storeFile file(keystore)
        storePassword System.getenv('RCX_KEYSTORE_PASSWORD')
        keyAlias System.getenv('RCX_KEY_ALIAS')
        keyPassword System.getenv('RCX_KEY_PASSWORD') ?: System.getenv('RCX_KEYSTORE_PASSWORD')
      }
    }
  }
  buildTypes {
    release {
      if (System.getenv('RCX_KEYSTORE')) {
        signingConfig signingConfigs.release
      }
      minifyEnabled false
    }
  }
  externalNativeBuild { cmake { path 'src/main/cpp/CMakeLists.txt' } }
  sourceSets { main { jniLibs.srcDirs += findProperty('hermesLibs') } }
${kotlin ? "  compileOptions {\n    sourceCompatibility JavaVersion.VERSION_17\n    targetCompatibility JavaVersion.VERSION_17\n  }\n  kotlinOptions { jvmTarget = '17' }\n" : ''}}
${dependencies.length ? `\ndependencies {\n${dependencies.map((d) => `  implementation '${groovyString(d)}'`).join('\n')}\n}\n` : ''}`
  )
}

export async function iosProject({ framework, out, config, modules }) {
  await cp(path.join(framework, 'ios/Sources'), path.join(out, 'Sources'), { recursive: true })
  await cp(path.join(framework, 'core'), path.join(out, '../core'), { recursive: true })
  const headers = []
  for (const module of modules) {
    const files = await sources(module, 'ios', /\.(swift|h|m|mm)$/)
    const target = path.join(out, 'Modules', module.name)
    for (const file of files) await cp(file, path.join(target, path.basename(file)))
    const generated = path.join(out, 'Generated')
    if (files.some((f) => f.endsWith('.swift'))) {
      await write(path.join(generated, `${module.name}Spec.swift`), swiftSpec(module))
    } else {
      if (!files.some((f) => path.basename(f) === `${module.name}.h`)) throw new Error(`${module.name}: Objective-C modules need ios/${module.name}.h`)
      await write(path.join(generated, `${module.name}Spec.h`), objcHeader(module))
      await write(path.join(generated, `${module.name}Adapter.m`), objcSource(module))
      headers.push(`${module.name}Spec.h`)
    }
  }
  await write(path.join(out, 'Generated/Registry.swift'), swiftRegistry(modules))
  await write(
    path.join(out, 'Generated/Bridging.h'),
    ['RCXBridge.h', 'RCXModule.h', 'RCXSupport.h', ...headers].map((h) => `#import "${h}"\n`).join('')
  )
  await mkdir(path.join(out, 'Modules'), { recursive: true })

  const frameworks = unique(modules, (c) => c.ios?.frameworks)
  const usage = Object.assign({}, ...modules.map((m) => m.config.ios?.usage))
  const deploymentTarget = String(config.ios?.deploymentTarget ?? '16.0')
  const project = {
    name: 'App',
    options: { deploymentTarget: { iOS: deploymentTarget } },
    targets: {
      App: {
        type: 'application',
        platform: 'iOS',
        sources: [
          'Sources',
          'Generated',
          'Modules',
          '../core',
          { path: '${YOGA_DIR}/yoga', includes: ['**/*.cpp', '**/*.h'] },
          { path: 'Resources', buildPhase: 'resources' }
        ],
        dependencies: [{ framework: '${HERMES_FRAMEWORK}', embed: true }, ...frameworks.map((f) => ({ sdk: `${f}.framework` }))],
        info: { path: 'Info.plist', properties: { CFBundleDisplayName: config.name, UILaunchScreen: {}, ...usage } },
        settings: {
          base: {
            PRODUCT_BUNDLE_IDENTIFIER: config.id,
            SWIFT_OBJC_BRIDGING_HEADER: 'Generated/Bridging.h',
            CLANG_ENABLE_OBJC_ARC: true,
            CLANG_CXX_LANGUAGE_STANDARD: 'c++20',
            HEADER_SEARCH_PATHS: ['$(SRCROOT)/../core', '$(SRCROOT)/Sources', '$(SRCROOT)/Generated', '$(SRCROOT)/Modules/**', '${YOGA_DIR}', '${HERMES_DIR}/API', '${HERMES_DIR}/API/jsi', '${HERMES_DIR}/public']
          }
        }
      }
    }
  }
  await write(path.join(out, 'project.yml'), JSON.stringify(project, null, 2) + '\n')
}
