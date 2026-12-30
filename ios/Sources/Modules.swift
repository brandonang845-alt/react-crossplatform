import Foundation

struct ModuleError: Error, CustomStringConvertible {
  let description: String
  init(_ description: String) { self.description = description }
}

enum Json {
  static func at(_ args: [Any], _ index: Int) -> Any? { index < args.count ? args[index] : nil }

  static func cast<T>(_ value: Any?, _ type: T.Type) throws -> T {
    guard let result = value as? T else { throw ModuleError("Expected \(T.self)") }
    return result
  }

  static func optional<T>(_ value: Any?, _ decode: (Any) throws -> T) throws -> T? {
    guard let value, !(value is NSNull) else { return nil }
    return try decode(value)
  }

  static func nullable<T>(_ value: T?, _ encode: (T) -> Any) -> Any {
    value.map(encode) ?? NSNull()
  }

  static func string(_ value: [Any]) -> String {
    guard JSONSerialization.isValidJSONObject(value), let data = try? JSONSerialization.data(withJSONObject: value) else {
      return "[[1,\"The result cannot be encoded as JSON\"]]"
    }
    return String(decoding: data, as: UTF8.self)
  }
}

final class Promise<T> {
  private let reply: (Int32, Any?) -> Void
  private let encode: (T) -> Any

  init(_ reply: @escaping (Int32, Any?) -> Void, _ encode: @escaping (T) -> Any) {
    self.reply = reply
    self.encode = encode
  }

  func resolve(_ value: T) { reply(0, encode(value)) }
  func reject(_ message: String) { reply(1, message) }
}

final class Emitter<T> {
  private let reply: (Int32, Any?) -> Void
  private let encode: (T) -> Any

  init(_ reply: @escaping (Int32, Any?) -> Void, _ encode: @escaping (T) -> Any) {
    self.reply = reply
    self.encode = encode
  }

  func emit(_ value: T) { reply(2, encode(value)) }
}

protocol RCXRefTarget: AnyObject {
  func invokeRef(_ method: String, args: [Any]) throws -> Any?
}

final class Modules {
  private let lock = NSRecursiveLock()
  private var modules: [String: RCXModule] = [:]
  private var refs: [String: AnyObject] = [:]
  private var nextRef = 1
  private var cancellers: [String: () -> Void] = [:]
  var later: (Bool, Int32, String) -> Void = { _, _, _ in }

  func registerRef(_ object: AnyObject) -> String {
    lock.lock()
    defer { lock.unlock() }
    let id = "ref_\(nextRef)"
    nextRef += 1
    refs[id] = object
    return id
  }

  func getRef(_ id: String) -> AnyObject? {
    lock.lock()
    defer { lock.unlock() }
    return refs[id]
  }

  func callRefDirect(_ id: String, method: String, args: [Any]) throws -> Any? {
    guard let target = getRef(id) as? RCXRefTarget else {
      throw ModuleError("Released or unknown native reference: \(id)")
    }
    return try target.invokeRef(method, args: args)
  }

  func releaseRef(_ id: String) {
    lock.lock()
    defer { lock.unlock() }
    refs.removeValue(forKey: id)
  }

  private func module(_ name: String) -> RCXModule? {
    lock.lock()
    defer { lock.unlock() }
    if modules[name] == nil { modules[name] = Registry.create(name) }
    return modules[name]
  }

  private func swap(_ key: String, _ value: (() -> Void)?) -> (() -> Void)? {
    lock.lock()
    defer { lock.unlock() }
    let previous = cancellers[key]
    cancellers[key] = value
    return previous
  }

  func invoke(background: Bool, call: Int32, name: String, method: String, args: String) -> String {
    var immediate: [Any] = []
    var open = true
    let caller = Thread.current
    let reply: (Int32, Any?) -> Void = { [weak self] status, value in
      let entry: [Any] = [status, value ?? NSNull()]
      if Thread.current === caller && open {
        immediate.append(entry)
      } else {
        self?.later(background, call, Json.string([entry]))
      }
    }
    let key = "\(background):\(call)"
    if method == "$cancel" {
      swap(key, nil)?()
    } else if method == "$release" {
      let list = (try? JSONSerialization.jsonObject(with: Data(args.utf8))) as? [Any] ?? []
      if let id = list.first as? String { releaseRef(id) }
      reply(0, nil)
    } else if method == "$refCall" {
      let list = (try? JSONSerialization.jsonObject(with: Data(args.utf8))) as? [Any] ?? []
      if list.count >= 2, let id = list[0] as? String, let fn = list[1] as? String, let target = getRef(id) as? RCXRefTarget {
        do {
          let result = try target.invokeRef(fn, args: Array(list.dropFirst(2)))
          reply(0, result)
        } catch {
          reply(1, "\(error)")
        }
      } else {
        reply(1, "Released or unknown native reference")
      }
    } else if let target = module(name) {
      let list = (try? JSONSerialization.jsonObject(with: Data(args.utf8))) as? [Any] ?? []
      if let cancel = target.invoke(method, args: list, reply: reply) { _ = swap(key, cancel) }
    } else {
      reply(1, "Unknown module \(name)")
    }
    open = false
    return Json.string(immediate)
  }
}
