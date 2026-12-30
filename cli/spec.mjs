import { parse } from '@babel/parser'
import { existsSync } from 'node:fs'
import { readFile, readdir } from 'node:fs/promises'
import path from 'node:path'

const reserved = new Set(
  `abstract activity as assert associatedtype boolean break byte case catch char class const continue copy
  dealloc default defer deinit delete description do double else emitter enum equals extends extension false
  final finally finalize float for fun func getClass goto guard hash hashCode id if implements import in init
  inout instanceof int interface internal invoke is let long module native new nil notify notifyAll null object
  open operator package private promise protected protocol public repeat requestPermissions return self Self
  short static strictfp struct subscript super switch synchronized this throw throws toJson fromJson transient
  true try typealias typeof val var void volatile wait when where while yield alloc autorelease release retain`.split(/\s+/)
)

const builtins = new Set(
  `Boolean Character Class Double Float Integer Long Number Object String System Thread Runnable Function List
  Map Error Exception Promise Emitter Reply NativeModule Modules Registry Json JSONObject JSONArray Activity
  Array Bool Int Data Date URL Any Void Type Protocol NSObject NSString NSNumber NSArray RCXModule`.split(/\s+/)
)

export async function findModules(project) {
  const root = path.join(project, 'modules')
  if (!existsSync(root)) return []
  const found = []
  for (const entry of (await readdir(root, { withFileTypes: true })).sort((a, b) => a.name.localeCompare(b.name))) {
    if (!entry.isDirectory()) continue
    const dir = path.join(root, entry.name)
    const file = ['index.ts', 'index.tsx'].map((name) => path.join(dir, name)).find(existsSync)
    if (!file) throw new Error(`${dir}: missing index.ts`)
    const spec = parseSpec(await readFile(file, 'utf8'), file)
    const config = path.join(dir, 'module.json')
    found.push({ ...spec, dir, file, config: existsSync(config) ? JSON.parse(await readFile(config, 'utf8')) : {} })
  }
  const names = new Set()
  for (const module of found) {
    for (const name of [module.name, `${module.name}Spec`, `${module.name}Adapter`, ...module.structs.map((s) => s.name)]) {
      if (names.has(name)) throw new Error(`"${name}" is declared twice across modules`)
      names.add(name)
    }
  }
  return found
}

function walk(node, visit) {
  if (!node || typeof node.type !== 'string') return
  visit(node)
  for (const value of Object.values(node)) {
    if (Array.isArray(value)) value.forEach((child) => walk(child, visit))
    else if (value && typeof value === 'object') walk(value, visit)
  }
}

export function parseSpec(code, file) {
  const ast = parse(code, { sourceType: 'module', plugins: ['typescript', 'jsx'] })
  const fail = (node, message) => {
    throw new Error(`${file}:${node.loc.start.line} ${message}`)
  }
  const declarations = new Map()
  const calls = []
  walk(ast.program, (node) => {
    if (node.type === 'TSInterfaceDeclaration') declarations.set(node.id.name, { node, members: node.body.body, heritage: node.extends })
    if (node.type === 'TSTypeAliasDeclaration') declarations.set(node.id.name, { node, alias: node.typeAnnotation })
    if (node.type === 'CallExpression' && node.callee.name === 'native') calls.push(node)
  })
  if (calls.length !== 1) throw new Error(`${file}: expected exactly one native<Spec>('Name') call`)
  const [call] = calls
  const name = call.arguments[0]?.value
  const specName = (call.typeParameters ?? call.typeArguments)?.params[0]?.typeName?.name
  if (!/^[A-Z][A-Za-z0-9]*$/.test(name ?? '') || builtins.has(name)) fail(call, 'the module name must be a PascalCase string that is not a built-in type')
  const spec = declarations.get(specName)
  if (!spec?.members && spec?.alias?.type !== 'TSTypeLiteral') fail(call, 'declare the spec interface in this file and pass it as native<Spec>')

  const structs = new Map()

  const identifier = (node, value) => {
    if (!/^[A-Za-z_]\w*$/.test(value ?? '') || reserved.has(value)) fail(node, `"${value}" cannot be used as a name in native code`)
    return value
  }

  const nullish = (node) => node.type === 'TSNullKeyword' || node.type === 'TSUndefinedKeyword'

  function type(node) {
    if (node.type === 'TSNumberKeyword') return { kind: 'number' }
    if (node.type === 'TSStringKeyword') return { kind: 'string' }
    if (node.type === 'TSBooleanKeyword') return { kind: 'boolean' }
    if (node.type === 'TSArrayType') return array(node.elementType)
    if (node.type === 'TSUnionType') {
      const rest = node.types.filter((t) => !nullish(t))
      const strings = rest.length && rest.every((t) => t.type === 'TSLiteralType' && t.literal.type === 'StringLiteral')
      const inner = strings ? { kind: 'string' } : rest.length === 1 ? type(rest[0]) : fail(node, 'unions must be "T | null" or string literals')
      return rest.length === node.types.length ? inner : optional(inner)
    }
    if (node.type === 'TSTypeReference') {
      const ref = node.typeName.name
      if (ref === 'Array') return array((node.typeParameters ?? node.typeArguments).params[0])
      return struct(node, ref)
    }
    fail(node, 'unsupported type (use number, string, boolean, arrays, interfaces or "T | null")')
  }

  const array = (element) => {
    const of = type(element)
    if (of.kind === 'optional') fail(element, 'array elements cannot be null')
    return { kind: 'array', of }
  }

  const optional = (of) => (of.kind === 'optional' ? of : { kind: 'optional', of })

  function struct(node, ref) {
    const known = structs.get(ref)
    if (known) return { kind: 'struct', name: ref }
    const found = declarations.get(ref)
    const members = found?.members ?? (found?.alias?.type === 'TSTypeLiteral' ? found.alias.members : null)
    if (!members) {
      if (found?.alias) return type(found.alias)
      fail(node, `"${ref}" must be declared in this file`)
    }
    if (found.heritage?.length) fail(node, `"${ref}" cannot extend another interface`)
    identifier(node, ref)
    if (builtins.has(ref) || ref === specName) fail(node, `"${ref}" clashes with a built-in or spec name`)
    const entry = { name: ref, fields: [] }
    structs.set(ref, entry)
    for (const member of members) {
      if (member.type !== 'TSPropertySignature' || !member.typeAnnotation) fail(member, 'interfaces used as data may only have typed properties')
      const value = type(member.typeAnnotation.typeAnnotation)
      entry.fields.push({ name: identifier(member, member.key.name), type: member.optional ? optional(value) : value })
    }
    return { kind: 'struct', name: ref }
  }

  const result = (node) => (node.type === 'TSVoidKeyword' ? { kind: 'void' } : type(node))

  const param = (node) => {
    if (node.type !== 'Identifier' || !node.typeAnnotation) fail(node, 'parameters need a name and a type')
    const value = type(node.typeAnnotation.typeAnnotation)
    return { name: identifier(node, node.name), type: node.optional ? optional(value) : value }
  }

  const methods = (spec.members ?? spec.alias.members).map((member) => {
    if (member.type !== 'TSMethodSignature' || !(member.returnType ?? member.typeAnnotation)) fail(member, 'the spec may only contain methods with return types')
    const method = identifier(member, member.key.name)
    const params = member.parameters ?? member.params
    const returns = (member.returnType ?? member.typeAnnotation).typeAnnotation
    const last = params.at(-1)?.typeAnnotation?.typeAnnotation
    if (last?.type === 'TSFunctionType') {
      const values = last.parameters ?? last.params
      if (returns.type !== 'TSFunctionType' || values.length !== 1) fail(member, 'events look like name(listener: (value: T) => void): () => void')
      return { name: method, mode: 'event', params: params.slice(0, -1).map(param), returns: type(values[0].typeAnnotation.typeAnnotation) }
    }
    if (returns.type === 'TSTypeReference' && returns.typeName.name === 'Promise') {
      return { name: method, mode: 'async', params: params.map(param), returns: result((returns.typeParameters ?? returns.typeArguments).params[0]) }
    }
    return { name: method, mode: 'sync', params: params.map(param), returns: result(returns) }
  })
  if (new Set(methods.map((m) => m.name)).size !== methods.length) fail(call, 'method overloads are not supported')

  return { name, methods, structs: [...structs.values()], call: { start: call.start, end: call.end } }
}

export function injectKinds(code, file) {
  const { name, methods, call } = parseSpec(code, file)
  const kinds = Object.fromEntries(methods.map((m) => [m.name, m.mode]))
  return code.slice(0, call.start) + `native(${JSON.stringify(name)}, ${JSON.stringify(kinds)})` + code.slice(call.end)
}
