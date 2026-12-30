const objcType = (type) => {
  if (type.kind === 'number') return 'double'
  if (type.kind === 'boolean') return 'BOOL'
  if (type.kind === 'string') return 'NSString *'
  if (type.kind === 'void') return 'void'
  if (type.kind === 'struct') return `${type.name} *`
  if (type.kind === 'array') return `NSArray<${objectType(type.of)}> *`
  return `${objectType(type.of).replace(/ \*$/, '')} * _Nullable`
}

const objectType = (type) => {
  if (type.kind === 'number' || type.kind === 'boolean') return 'NSNumber *'
  if (type.kind === 'void') return 'NSNull *'
  if (type.kind === 'optional') return objectType(type.of)
  return objcType(type)
}

function decode(type, value, depth = 0) {
  const item = `v${depth}`
  if (type.kind === 'number') return `RCXNumber(${value})`
  if (type.kind === 'boolean') return `RCXBool(${value})`
  if (type.kind === 'string') return `RCXString(${value})`
  if (type.kind === 'struct') return `[${type.name} fromJson:RCXDictionary(${value})]`
  if (type.kind === 'array') return `RCXMap(RCXArray(${value}), ^id(id ${item}) { return ${object(type.of, decode(type.of, item, depth + 1))}; })`
  return `(RCXIsNull(${value}) ? nil : ${object(type.of, decode(type.of, value, depth + 1))})`
}

const object = (type, expression) => (type.kind === 'number' || type.kind === 'boolean' ? `@(${expression})` : expression)

function encode(type, value, depth = 0) {
  const item = `e${depth}`
  if (type.kind === 'number' || type.kind === 'boolean') return `@(${value})`
  if (type.kind === 'struct') return `[${value} toJson]`
  if (type.kind === 'string') return value
  if (type.kind === 'array') return `RCXMap(${value}, ^id(id ${item}) { return ${unbox(type.of, item, depth + 1)}; })`
  return `(${value} == nil ? (id)[NSNull null] : ${unbox(type.of, value, depth + 1)})`
}

const unbox = (type, value, depth) => {
  if (type.kind === 'number' || type.kind === 'boolean' || type.kind === 'string') return value
  if (type.kind === 'struct') return `[(${type.name} *)${value} toJson]`
  return encode(type, value, depth)
}

const property = (field) => {
  const type = objcType(field.type)
  const nullable = field.type.kind === 'optional'
  const scalar = field.type.kind === 'number' || field.type.kind === 'boolean'
  const storage = scalar ? 'assign' : field.type.kind === 'string' ? 'copy' : 'strong'
  return `@property (nonatomic, ${storage}${nullable ? ', nullable' : ''}) ${type.replace(' _Nullable', '')}${type.endsWith('*') || type.endsWith('_Nullable') ? '' : ' '}${field.name};`
}

function selector(method) {
  const params = method.params.map((p) => ({ label: p.name, type: objcType(p.type), name: p.name }))
  if (method.mode === 'async') params.push({ label: 'promise', type: `RCXPromise<${objectType(method.returns)}> *`, name: 'promise' })
  if (method.mode === 'event') params.push({ label: 'emitter', type: `RCXEmitter<${objectType(method.returns)}> *`, name: 'emitter' })
  let returns = 'void'
  if (method.mode === 'event') returns = 'dispatch_block_t'
  if (method.mode === 'sync') returns = objcType(method.returns)
  const parts = params.map((p, i) => `${i ? p.label : method.name}:(${p.type})${p.name}`)
  return `- (${returns})${parts.join(' ') || method.name};`
}

function dispatch(module, method) {
  const args = method.params.map((p, i) => ({ label: p.name, value: decode(p.type, `RCXAt(args, ${i})`) }))
  const encoder = method.returns.kind === 'void' ? '^id(id value) { return [NSNull null]; }' : `^id(id value) { return ${unbox(method.returns, 'value', 0)}; }`
  if (method.mode === 'async') args.push({ label: 'promise', value: `[[RCXPromise alloc] initWithReply:reply encode:${encoder}]` })
  if (method.mode === 'event') args.push({ label: 'emitter', value: `[[RCXEmitter alloc] initWithReply:reply encode:${encoder}]` })
  const parts = args.map((a, i) => `${i ? a.label : method.name}:${a.value}`)
  const call = `[_module ${parts.join(' ') || method.name}]`
  let body
  if (method.mode === 'event') body = `      return ${call};`
  else if (method.mode === 'async') body = `      ${call};`
  else if (method.returns.kind === 'void') body = `      ${call};\n      reply(0, [NSNull null]);`
  else body = `      ${objcType(method.returns)} value = ${call};\n      reply(0, ${encode(method.returns, 'value')});`
  return `    if ([method isEqualToString:@"${method.name}"]) {\n${body}\n      return nil;\n    }`.replace(/(return \[_module.*;)\n      return nil;/, '$1')
}

export function objcHeader(module) {
  const structs = module.structs
    .map(
      (s) => `@interface ${s.name} : NSObject
${s.fields.map(property).join('\n')}
+ (instancetype)fromJson:(NSDictionary *)json;
- (NSDictionary *)toJson;
@end
`
    )
    .join('\n')
  return `#import "RCXSupport.h"

NS_ASSUME_NONNULL_BEGIN

${module.structs.map((s) => `@class ${s.name};`).join('\n')}

${structs}
@protocol ${module.name}Spec <NSObject>
${module.methods.map(selector).join('\n')}
@end

@interface ${module.name}Adapter : NSObject <RCXModule>
@end

NS_ASSUME_NONNULL_END
`
}

export function objcSource(module) {
  const structs = module.structs
    .map(
      (s) => `@implementation ${s.name}
+ (instancetype)fromJson:(NSDictionary *)json {
  ${s.name} *out = [[${s.name} alloc] init];
${s.fields.map((f) => `  out.${f.name} = ${decode(f.type, `json[@"${f.name}"]`)};`).join('\n')}
  return out;
}

- (NSDictionary *)toJson {
  return @{${s.fields.map((f) => `@"${f.name}": ${encode(f.type, `self.${f.name}`)}`).join(', ')}};
}
@end
`
    )
    .join('\n')
  return `#import "${module.name}Spec.h"
#import "${module.name}.h"

${structs}
@implementation ${module.name}Adapter {
  ${module.name} *_module;
}

- (instancetype)init {
  if ((self = [super init])) _module = [[${module.name} alloc] init];
  return self;
}

- (nullable dispatch_block_t)invoke:(NSString *)method args:(NSArray *)args reply:(RCXReply)reply {
  @try {
${module.methods.map((m) => dispatch(module, m)).join('\n')}
    reply(1, [@"Unknown method ${module.name}." stringByAppendingString:method]);
  } @catch (NSException *error) {
    reply(1, error.reason ?: error.name);
  }
  return nil;
}
@end
`
}
