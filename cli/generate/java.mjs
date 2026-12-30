const header = 'package dev.rcx.modules;\n\n'

const boxed = (type) => {
  if (type.kind === 'number') return 'Double'
  if (type.kind === 'boolean') return 'Boolean'
  if (type.kind === 'string') return 'String'
  if (type.kind === 'void') return 'Void'
  if (type.kind === 'struct') return type.name
  if (type.kind === 'array') return `java.util.List<${boxed(type.of)}>`
  return boxed(type.of)
}

const plain = (type) => (type.kind === 'number' ? 'double' : type.kind === 'boolean' ? 'boolean' : type.kind === 'void' ? 'void' : boxed(type))

function decode(type, value, depth = 0) {
  const item = `v${depth}`
  if (type.kind === 'number') return `Json.number(${value})`
  if (type.kind === 'boolean') return `((Boolean) ${value})`
  if (type.kind === 'string') return `((String) ${value})`
  if (type.kind === 'struct') return `${type.name}.fromJson((org.json.JSONObject) ${value})`
  if (type.kind === 'array') return `Json.list((org.json.JSONArray) ${value}, ${item} -> ${decode(type.of, item, depth + 1)})`
  return `Json.optional(${value}, ${item} -> ${decode(type.of, item, depth + 1)})`
}

function encode(type, value, depth = 0) {
  const item = `e${depth}`
  if (type.kind === 'struct') return `${value}.toJson()`
  if (type.kind === 'array') return `Json.array(${value}, ${item} -> ${encode(type.of, item, depth + 1)})`
  if (type.kind === 'optional') return `Json.nullable(${value}, ${item} -> ${encode(type.of, item, depth + 1)})`
  return value
}

function struct({ name, fields }) {
  const declared = fields.map((f) => `  public ${plain(f.type)} ${f.name};`).join('\n')
  const full = fields.length
    ? `\n  public ${name}(${fields.map((f) => `${plain(f.type)} ${f.name}`).join(', ')}) {\n${fields.map((f) => `    this.${f.name} = ${f.name};`).join('\n')}\n  }\n`
    : ''
  return `${header}public final class ${name} {
${declared}

  public ${name}() {}
${full}
  static ${name} fromJson(org.json.JSONObject json) throws org.json.JSONException {
    ${name} out = new ${name}();
${fields.map((f) => `    out.${f.name} = ${decode(f.type, `json.opt("${f.name}")`)};`).join('\n')}
    return out;
  }

  org.json.JSONObject toJson() {
    org.json.JSONObject json = new org.json.JSONObject();
${fields.map((f) => `    Json.put(json, "${f.name}", ${encode(f.type, `this.${f.name}`)});`).join('\n')}
    return json;
  }
}
`
}

function signature(method) {
  const params = method.params.map((p) => `${plain(p.type)} ${p.name}`)
  if (method.mode === 'async') params.push(`Promise<${boxed(method.returns)}> promise`)
  if (method.mode === 'event') params.push(`Emitter<${boxed(method.returns)}> emitter`)
  const returns = method.mode === 'sync' ? plain(method.returns) : method.mode === 'async' ? 'void' : 'Runnable'
  return `  public abstract ${returns} ${method.name}(${params.join(', ')}) throws Exception;`
}

function dispatch(method) {
  const args = method.params.map((p, i) => decode(p.type, `args.opt(${i})`))
  const encoder = method.returns.kind === 'void' ? 'v -> null' : `v -> ${encode(method.returns, 'v')}`
  if (method.mode === 'async') args.push(`new Promise<>(reply, ${encoder})`)
  if (method.mode === 'event') args.push(`new Emitter<>(reply, ${encoder})`)
  const call = `${method.name}(${args.join(', ')})`
  let body
  if (method.mode === 'event') body = `        return ${call};`
  else if (method.mode === 'async') body = `        ${call};\n        return null;`
  else if (method.returns.kind === 'void') body = `        ${call};\n        reply.send(0, null);\n        return null;`
  else body = `        ${plain(method.returns)} result = ${call};\n        reply.send(0, ${encode(method.returns, 'result')});\n        return null;`
  return `      case "${method.name}": {\n${body}\n      }`
}

export function java(modules) {
  const files = {}
  for (const module of modules) {
    for (const item of module.structs) files[`${item.name}.java`] = struct(item)
    files[`${module.name}Spec.java`] = `${header}public abstract class ${module.name}Spec extends NativeModule {
${module.methods.map(signature).join('\n\n')}

  @Override
  final Runnable invoke(String method, org.json.JSONArray args, Reply reply) throws Exception {
    switch (method) {
${module.methods.map(dispatch).join('\n')}
      default:
        throw new IllegalArgumentException("Unknown method ${module.name}." + method);
    }
  }
}
`
  }
  files['Registry.java'] = `${header}final class Registry {
  static NativeModule create(String name) {
    switch (name) {
${modules.map((m) => `      case "${m.name}":\n        return new ${m.name}();`).join('\n')}
      default:
        throw new IllegalArgumentException("Unknown module " + name);
    }
  }
}
`
  return files
}
