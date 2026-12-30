export const swiftType = (type) => {
  if (type.kind === 'number') return 'Double'
  if (type.kind === 'boolean') return 'Bool'
  if (type.kind === 'string') return 'String'
  if (type.kind === 'void') return 'Void'
  if (type.kind === 'struct') return type.name
  if (type.kind === 'array') return `[${swiftType(type.of)}]`
  return `${swiftType(type.of)}?`
}

function decode(type, value, depth = 0) {
  const item = `v${depth}`
  if (type.kind === 'struct') return `try ${type.name}(json: try Json.cast(${value}, [String: Any].self))`
  if (type.kind === 'array') return `try Json.cast(${value}, [Any].self).map { ${item} in ${decode(type.of, item, depth + 1)} }`
  if (type.kind === 'optional') return `try Json.optional(${value}) { ${item} in ${decode(type.of, item, depth + 1)} }`
  return `try Json.cast(${value}, ${swiftType(type)}.self)`
}

function encode(type, value, depth = 0) {
  const item = `e${depth}`
  if (type.kind === 'struct') return `${value}.json`
  if (type.kind === 'array') return `${value}.map { ${item} in ${encode(type.of, item, depth + 1)} as Any }`
  if (type.kind === 'optional') return `Json.nullable(${value}) { ${item} in ${encode(type.of, item, depth + 1)} }`
  return value
}

function struct({ name, fields }) {
  return `struct ${name} {
${fields.map((f) => `  var ${f.name}: ${swiftType(f.type)}`).join('\n')}
}

extension ${name} {
  init(json: [String: Any]) throws {
${fields.map((f) => `    self.${f.name} = ${decode(f.type, `json["${f.name}"]`)}`).join('\n')}
  }

  var json: [String: Any] {
    [${fields.map((f) => `"${f.name}": ${encode(f.type, `self.${f.name}`)}`).join(', ') || ':'}]
  }
}
`
}

function requirement(method) {
  const params = method.params.map((p) => `${p.name}: ${swiftType(p.type)}`)
  if (method.mode === 'async') params.push(`promise: Promise<${swiftType(method.returns)}>`)
  if (method.mode === 'event') params.push(`emitter: Emitter<${swiftType(method.returns)}>`)
  let returns = ''
  if (method.mode === 'event') returns = ' -> () -> Void'
  if (method.mode === 'sync' && method.returns.kind !== 'void') returns = ` -> ${swiftType(method.returns)}`
  return `  func ${method.name}(${params.join(', ')}) throws${returns}`
}

function dispatch(method) {
  const args = method.params.map((p, i) => `${p.name}: ${decode(p.type, `Json.at(args, ${i})`)}`)
  const encoder = method.returns.kind === 'void' ? '{ _ in NSNull() }' : `{ value in ${encode(method.returns, 'value')} }`
  if (method.mode === 'async') args.push(`promise: Promise(reply, ${encoder})`)
  if (method.mode === 'event') args.push(`emitter: Emitter(reply, ${encoder})`)
  const call = `try module.${method.name}(${args.join(', ')})`
  let body
  if (method.mode === 'event') body = `        return ${call}`
  else if (method.mode === 'async') body = `        ${call}`
  else if (method.returns.kind === 'void') body = `        ${call}\n        reply(0, NSNull())`
  else body = `        let value = ${call}\n        reply(0, ${encode(method.returns, 'value')})`
  return `      case "${method.name}":\n${body}`
}

export function swiftSpec(module) {
  return `import Foundation

${module.structs.map(struct).join('\n')}
protocol ${module.name}Spec: AnyObject {
${module.methods.map(requirement).join('\n')}
}

final class ${module.name}Adapter: NSObject, RCXModule {
  private let module: ${module.name}Spec = ${module.name}()

  func invoke(_ method: String, args: [Any], reply: @escaping (Int32, Any?) -> Void) -> (() -> Void)? {
    do {
      switch method {
${module.methods.map(dispatch).join('\n')}
      default:
        reply(1, "Unknown method ${module.name}.\\(method)")
      }
    } catch {
      reply(1, String(describing: error))
    }
    return nil
  }
}
`
}

export function swiftRegistry(modules) {
  return `enum Registry {
  static func create(_ name: String) -> RCXModule? {
    switch name {
${modules.map((m) => `    case "${m.name}": return ${m.name}Adapter()`).join('\n')}
    default: return nil
    }
  }
}
`
}
