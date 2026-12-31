#include "rcx.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <hermes/hermes.h>

namespace jsi = facebook::jsi;

namespace rcx {

SharedBuffer::SharedBuffer(size_t size) : bytes_(size, 0) {}

size_t SharedBuffer::size() const {
  return bytes_.size();
}

uint8_t* SharedBuffer::data() {
  return bytes_.data();
}

void SharedBuffer::retain() {
  refs_.fetch_add(1, std::memory_order_relaxed);
}

int SharedBuffer::release() {
  return refs_.fetch_sub(1, std::memory_order_acq_rel) - 1;
}

static Value toRcxValue(jsi::Runtime& rt, const jsi::Value& value) {
  if (value.isUndefined() || value.isNull()) return Value::null();
  if (value.isBool()) return Value::fromBool(value.getBool());
  if (value.isNumber()) return Value::fromNumber(value.getNumber());
  if (value.isString()) return Value::fromString(value.getString(rt).utf8(rt));
  if (value.isObject()) {
    auto obj = value.getObject(rt);
    if (obj.isArray(rt)) {
      auto arr = obj.getArray(rt);
      std::vector<Value> items;
      size_t n = arr.size(rt);
      items.reserve(n);
      for (size_t i = 0; i < n; i++) items.push_back(toRcxValue(rt, arr.getValueAtIndex(rt, i)));
      return Value::fromArray(std::move(items));
    }
    if (obj.hasProperty(rt, "__rcxBufferId")) {
      auto id = obj.getProperty(rt, "__rcxBufferId");
      if (id.isNumber()) return Value::fromBuffer(static_cast<int>(id.getNumber()));
    }
    if (obj.hasProperty(rt, "__rcxRef")) {
      auto ref = obj.getProperty(rt, "__rcxRef");
      if (ref.isString()) return Value::fromString(ref.getString(rt).utf8(rt));
    }
    std::map<std::string, Value> map;
    auto names = obj.getPropertyNames(rt);
    size_t n = names.size(rt);
    for (size_t i = 0; i < n; i++) {
      auto key = names.getValueAtIndex(rt, i).getString(rt).utf8(rt);
      map.emplace(key, toRcxValue(rt, obj.getProperty(rt, key.c_str())));
    }
    return Value::fromObject(std::move(map));
  }
  return Value::null();
}

static jsi::Value fromRcxValue(jsi::Runtime& rt, const Value& value) {
  switch (value.kind) {
    case Value::Kind::Null:
      return jsi::Value::null();
    case Value::Kind::Bool:
      return jsi::Value(value.boolValue);
    case Value::Kind::Number:
      return jsi::Value(value.numberValue);
    case Value::Kind::String:
      return jsi::String::createFromUtf8(rt, value.stringValue);
    case Value::Kind::Array: {
      jsi::Array arr(rt, value.arrayValue.size());
      for (size_t i = 0; i < value.arrayValue.size(); i++) {
        arr.setValueAtIndex(rt, i, fromRcxValue(rt, value.arrayValue[i]));
      }
      return arr;
    }
    case Value::Kind::Object: {
      jsi::Object obj(rt);
      for (const auto& entry : value.objectValue) {
        obj.setProperty(rt, entry.first.c_str(), fromRcxValue(rt, entry.second));
      }
      return obj;
    }
    case Value::Kind::Buffer: {
      jsi::Object obj(rt);
      obj.setProperty(rt, "__rcxType", jsi::String::createFromUtf8(rt, "sharedBuffer"));
      obj.setProperty(rt, "id", jsi::Value(value.bufferId));
      return obj;
    }
  }
  return jsi::Value::null();
}

NativeObject::NativeObject(Platform& platform, bool background, std::string module, std::string id, std::vector<std::string> methods)
    : platform_(platform), background_(background), module_(std::move(module)), id_(std::move(id)), methods_(std::move(methods)) {}

NativeObject::~NativeObject() {
  release();
}

void NativeObject::release() {
  if (released_.exchange(true, std::memory_order_acq_rel)) return;
  platform_.releaseRef(background_, module_, id_);
}

jsi::Value NativeObject::get(jsi::Runtime& rt, const jsi::PropNameID& name) {
  std::string prop = name.utf8(rt);
  if (prop == "__rcxRef") {
    return jsi::String::createFromUtf8(rt, id_);
  }
  if (prop == "release") {
    return jsi::Function::createFromHostFunction(
        rt,
        name,
        0,
        [self = shared_from_this()](jsi::Runtime&, const jsi::Value&, const jsi::Value*, size_t) {
          self->release();
          return jsi::Value::undefined();
        });
  }
  return jsi::Function::createFromHostFunction(
      rt,
      name,
      0,
      [self = shared_from_this(), prop](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
        std::vector<Value> nativeArgs;
        nativeArgs.reserve(count);
        for (size_t i = 0; i < count; i++) {
          nativeArgs.push_back(toRcxValue(runtime, args[i]));
        }
        Value result = self->platform_.callRef(self->background_, self->module_, self->id_, prop, nativeArgs);
        return fromRcxValue(runtime, result);
      });
}

void NativeObject::set(jsi::Runtime&, const jsi::PropNameID&, const jsi::Value&) {}

std::vector<jsi::PropNameID> NativeObject::getPropertyNames(jsi::Runtime& rt) {
  std::vector<jsi::PropNameID> names;
  names.reserve(methods_.size() + 2);
  names.push_back(jsi::PropNameID::forAscii(rt, "__rcxRef"));
  names.push_back(jsi::PropNameID::forAscii(rt, "release"));
  for (const auto& method : methods_) {
    names.push_back(jsi::PropNameID::forUtf8(rt, method));
  }
  return names;
}

static YGSize measureNode(YGNodeConstRef yoga, float width, YGMeasureMode widthMode, float height, YGMeasureMode heightMode) {
  auto* node = static_cast<Node*>(YGNodeGetContext(yoga));
  float limit = widthMode == YGMeasureModeUndefined ? 100000 : width;
  Size size = node->platform->measure(node->id, limit);
  if (widthMode == YGMeasureModeExactly) size.width = width;
  if (widthMode == YGMeasureModeAtMost) size.width = std::min(size.width, width);
  if (heightMode == YGMeasureModeExactly) size.height = height;
  return {size.width, size.height};
}

static const css::ElementInfo* buildLineage(const Node& target, std::deque<css::ElementInfo>& arena) {
  std::vector<const Node*> lineage;
  for (const Node* cur = &target; cur != nullptr; cur = cur->parent) lineage.push_back(cur);

  auto makeInfo = [&arena](const Node* n, const css::ElementInfo* parent) -> css::ElementInfo& {
    css::ElementInfo info;
    info.tag = n->type;
    info.id = n->elementId;
    info.classes = n->classes;
    info.attributes = n->attributes;
    info.containerName = n->containerName;
    float cw = YGNodeLayoutGetWidth(n->yoga);
    float ch = YGNodeLayoutGetHeight(n->yoga);
    if (std::isfinite(cw) && cw >= 0) info.containerWidth = cw;
    if (std::isfinite(ch) && ch >= 0) info.containerHeight = ch;
    info.isEmpty = n->children.empty();
    info.state = n->state;
    info.parent = parent;
    arena.push_back(std::move(info));
    return arena.back();
  };

  const css::ElementInfo* parentInfo = nullptr;
  for (auto it = lineage.rbegin(); it != lineage.rend(); ++it) {
    const Node* nptr = *it;
    css::ElementInfo* levelInfo = nullptr;
    if (nptr->parent) {
      const auto& kids = nptr->parent->children;
      std::unordered_map<std::string, int> typeCounts;
      for (const Node* s : kids) ++typeCounts[css::toLower(s->type)];
      css::ElementInfo* prev = nullptr;
      int index = 0;
      for (const Node* s : kids) {
        ++index;
        css::ElementInfo& info = makeInfo(s, parentInfo);
        info.siblingIndex = index;
        info.siblingCount = static_cast<int>(kids.size());
        info.siblingsOfType = typeCounts[css::toLower(s->type)];
        info.prevSibling = prev;
        if (prev) prev->hasNextSibling = true;
        prev = &info;
        if (s == nptr) levelInfo = &info;
      }
    }
    if (!levelInfo) levelInfo = &makeInfo(nptr, parentInfo);
    parentInfo = levelInfo;
  }
  return parentInfo;
}

App::App(Platform& platform) : platform_(platform) {
  auto root = std::make_unique<Node>(Node{0, "root", "", &platform, YGNodeNew()});
  nodes_.emplace(0, std::move(root));
}

App::~App() {
  destroy(*nodes_.at(0));
}

int App::createBuffer(size_t size) {
  std::lock_guard<std::mutex> lock(bufferMutex_);
  int id = nextBuffer_++;
  buffers_.emplace(id, std::make_shared<SharedBuffer>(size));
  return id;
}

uint8_t* App::bufferData(int id) {
  std::lock_guard<std::mutex> lock(bufferMutex_);
  auto found = buffers_.find(id);
  return found == buffers_.end() ? nullptr : found->second->data();
}

size_t App::bufferSize(int id) {
  std::lock_guard<std::mutex> lock(bufferMutex_);
  auto found = buffers_.find(id);
  return found == buffers_.end() ? 0 : found->second->size();
}

void App::retainBuffer(int id) {
  std::lock_guard<std::mutex> lock(bufferMutex_);
  auto found = buffers_.find(id);
  if (found != buffers_.end()) found->second->retain();
}

void App::releaseBuffer(int id) {
  std::lock_guard<std::mutex> lock(bufferMutex_);
  auto found = buffers_.find(id);
  if (found != buffers_.end() && found->second->release() <= 0) buffers_.erase(found);
}

std::shared_ptr<SharedBuffer> App::getBuffer(int id) {
  std::lock_guard<std::mutex> lock(bufferMutex_);
  auto found = buffers_.find(id);
  return found == buffers_.end() ? nullptr : found->second;
}

DirectBinding::DirectBinding(App& app, Platform& platform, bool background)
    : app_(app), platform_(platform), background_(background) {}

jsi::Value DirectBinding::get(jsi::Runtime& rt, const jsi::PropNameID& name) {
  std::string prop = name.utf8(rt);
  if (prop == "hasDirectInvoke") {
    return jsi::Value(platform_.hasDirectInvoke());
  }
  if (prop == "invoke") {
    return jsi::Function::createFromHostFunction(
        rt, name, 4, [this](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
          if (count < 4) return jsi::Value::null();
          std::string module = args[0].asString(runtime).utf8(runtime);
          std::string method = args[1].asString(runtime).utf8(runtime);
          int callId = static_cast<int>(args[2].asNumber());
          std::vector<Value> nativeArgs;
          if (args[3].isObject() && args[3].getObject(runtime).isArray(runtime)) {
            auto arr = args[3].getObject(runtime).getArray(runtime);
            size_t n = arr.size(runtime);
            nativeArgs.reserve(n);
            for (size_t i = 0; i < n; i++) nativeArgs.push_back(toRcxValue(runtime, arr.getValueAtIndex(runtime, i)));
          }
          Value result = platform_.invokeDirect(background_, callId, module, method, nativeArgs);
          return fromRcxValue(runtime, result);
        });
  }
  if (prop == "releaseRef") {
    return jsi::Function::createFromHostFunction(
        rt, name, 2, [this](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
          if (count >= 2) {
            platform_.releaseRef(background_, args[0].asString(runtime).utf8(runtime), args[1].asString(runtime).utf8(runtime));
          }
          return jsi::Value::undefined();
        });
  }
  if (prop == "createBuffer") {
    return jsi::Function::createFromHostFunction(
        rt, name, 1, [this](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
          size_t length = count >= 1 ? static_cast<size_t>(std::max(0.0, args[0].asNumber())) : 0;
          int id = app_.createBuffer(length);
          auto buffer = app_.getBuffer(id);
          jsi::Object result(runtime);
          result.setProperty(runtime, "id", id);
          result.setProperty(runtime, "buffer", jsi::ArrayBuffer(runtime, buffer));
          return result;
        });
  }
  if (prop == "getBuffer") {
    return jsi::Function::createFromHostFunction(
        rt, name, 1, [this](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
          if (count < 1) return jsi::Value::null();
          auto buffer = app_.getBuffer(static_cast<int>(args[0].asNumber()));
          if (!buffer) return jsi::Value::null();
          return jsi::Value(jsi::ArrayBuffer(runtime, buffer));
        });
  }
  if (prop == "retainBuffer") {
    return jsi::Function::createFromHostFunction(
        rt, name, 1, [this](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
          if (count >= 1) app_.retainBuffer(static_cast<int>(args[0].asNumber()));
          return jsi::Value::undefined();
        });
  }
  if (prop == "releaseBuffer") {
    return jsi::Function::createFromHostFunction(
        rt, name, 1, [this](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
          if (count >= 1) app_.releaseBuffer(static_cast<int>(args[0].asNumber()));
          return jsi::Value::undefined();
        });
  }
  if (prop == "wrapObject") {
    return jsi::Function::createFromHostFunction(
        rt, name, 3, [this](jsi::Runtime& runtime, const jsi::Value&, const jsi::Value* args, size_t count) {
          if (count < 2) return jsi::Value::null();
          std::string module = args[0].asString(runtime).utf8(runtime);
          std::string id = args[1].asString(runtime).utf8(runtime);
          std::vector<std::string> methods;
          if (count >= 3 && args[2].isObject() && args[2].getObject(runtime).isArray(runtime)) {
            auto arr = args[2].getObject(runtime).getArray(runtime);
            size_t n = arr.size(runtime);
            methods.reserve(n);
            for (size_t i = 0; i < n; i++) methods.push_back(arr.getValueAtIndex(runtime, i).asString(runtime).utf8(runtime));
          }
          return jsi::Value(jsi::Object::createFromHostObject(
              runtime, std::make_shared<NativeObject>(platform_, background_, std::move(module), std::move(id), std::move(methods))));
        });
  }
  return jsi::Value::undefined();
}

std::vector<jsi::PropNameID> DirectBinding::getPropertyNames(jsi::Runtime& rt) {
  std::vector<jsi::PropNameID> names;
  for (const char* name : {
           "hasDirectInvoke",
           "invoke",
           "releaseRef",
           "createBuffer",
           "getBuffer",
           "retainBuffer",
           "releaseBuffer",
           "wrapObject",
       }) {
    names.push_back(jsi::PropNameID::forAscii(rt, name));
  }
  return names;
}

static std::unique_ptr<jsi::Runtime> makeRuntime() {
  auto config = ::hermes::vm::RuntimeConfig::Builder().withMicrotaskQueue(true).build();
  return facebook::hermes::makeHermesRuntime(config);
}

void App::install(jsi::Runtime& runtime, bool background) {
  auto define = [&](const char* name, unsigned count, jsi::HostFunctionType fn) {
    auto id = jsi::PropNameID::forAscii(runtime, name);
    runtime.global().setProperty(runtime, name, jsi::Function::createFromHostFunction(runtime, id, count, std::move(fn)));
  };
  runtime.global().setProperty(
      runtime, "__rcxDirect", jsi::Object::createFromHostObject(runtime, std::make_shared<DirectBinding>(*this, platform_, background)));
  define("__rcxCommit", 1, [this, background](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t) {
    std::string json = args[0].asString(rt).utf8(rt);
    if (background) {
      platform_.postMain([this, json] { apply(json, true); });
    } else {
      apply(json, false);
    }
    return jsi::Value::undefined();
  });
  define("__rcxTimer", 2, [this, background](jsi::Runtime&, const jsi::Value&, const jsi::Value* args, size_t) {
    platform_.delay(background, static_cast<int>(args[0].asNumber()), args[1].asNumber());
    return jsi::Value::undefined();
  });
  define("__rcxInvoke", 4, [this, background](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t) {
    auto module = args[0].asString(rt).utf8(rt);
    auto method = args[1].asString(rt).utf8(rt);
    auto call = static_cast<int>(args[2].asNumber());
    auto result = platform_.invoke(background, call, module, method, args[3].asString(rt).utf8(rt));
    return jsi::Value(rt, jsi::String::createFromUtf8(rt, result));
  });
  define("__rcxLog", 1, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t) {
    platform_.log(args[0].toString(rt).utf8(rt));
    return jsi::Value::undefined();
  });
  define("__rcxOpenUrl", 1, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t) {
    platform_.invoke(false, 0, "$system", "openUrl", args[0].toString(rt).utf8(rt));
    return jsi::Value::undefined();
  });
  define("__rcxLoadStylesheet", 1, [this, background](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t) {
    std::string css = args[0].toString(rt).utf8(rt);
    if (background) {
      platform_.postMain([this, css] { loadStylesheet(css); });
    } else {
      loadStylesheet(css);
    }
    return jsi::Value::undefined();
  });
  define("__rcxSetDarkMode", 1, [this, background](jsi::Runtime&, const jsi::Value&, const jsi::Value* args, size_t count) {
    bool dark = count > 0 && args[0].isBool() && args[0].getBool();
    if (background) {
      platform_.postMain([this, dark] { setDarkMode(dark); });
    } else {
      setDarkMode(dark);
    }
    return jsi::Value::undefined();
  });
  define("__rcxSetNodeState", 2, [this, background](jsi::Runtime&, const jsi::Value&, const jsi::Value* args, size_t count) {
    if (count >= 2 && args[0].isNumber() && args[1].isNumber()) {
      int id = static_cast<int>(args[0].getNumber());
      uint8_t state = static_cast<uint8_t>(args[1].getNumber());
      if (background) {
        platform_.postMain([this, id, state] { setNodeState(id, state); });
      } else {
        setNodeState(id, state);
      }
    }
    return jsi::Value::undefined();
  });
  define("__rcxResolveStyle", 3, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t count) {
    std::string className = (count > 0 && args[0].isString()) ? args[0].asString(rt).utf8(rt) : "";
    std::string tag = (count > 1 && args[1].isString()) ? args[1].asString(rt).utf8(rt) : "";
    int nodeId = (count > 2 && args[2].isNumber()) ? static_cast<int>(args[2].getNumber()) : -1;
    css::Viewport vp{width_, height_, darkMode_};
    std::unordered_map<std::string, css::CssValue> resolved;
    auto nodeIt = (nodeId >= 0) ? nodes_.find(nodeId) : nodes_.end();
    if (nodeIt != nodes_.end()) {
      std::deque<css::ElementInfo> arena;
      const css::ElementInfo* targetInfo = buildLineage(*nodeIt->second, arena);
      if (targetInfo) resolved = css::resolve(stylesheet_, *targetInfo, vp);
    } else {
      css::ElementInfo el;
      el.tag = tag;
      el.classes = css::splitClassNames(className);
      resolved = css::resolve(stylesheet_, el, vp);
    }
    jsi::Object out(rt);
    for (const auto& [k, v] : resolved) {
      if (v.isNumber()) out.setProperty(rt, k.c_str(), v.number);
      else if (v.isString()) out.setProperty(rt, k.c_str(), jsi::String::createFromUtf8(rt, v.raw));
    }
    return out;
  });
  define("__rcxResolvePseudoStyle", 2, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t count) {
    jsi::Object out(rt);
    if (count < 2 || !args[0].isNumber() || !args[1].isString()) return out;
    int nodeId = static_cast<int>(args[0].getNumber());
    std::string which = css::toLower(args[1].asString(rt).utf8(rt));
    while (!which.empty() && which.front() == ':') which.erase(which.begin());
    css::PseudoElement pe = (which == "before") ? css::PseudoElement::Before
                          : (which == "after") ? css::PseudoElement::After
                          : (!which.empty() ? css::PseudoElement::Other : css::PseudoElement::None);
    if (pe == css::PseudoElement::None) return out;
    auto nodeIt = nodes_.find(nodeId);
    if (nodeIt == nodes_.end()) return out;
    std::deque<css::ElementInfo> arena;
    const css::ElementInfo* targetInfo = buildLineage(*nodeIt->second, arena);
    if (targetInfo) {
      css::Viewport vp{width_, height_, darkMode_};
      auto resolved = css::resolvePseudo(stylesheet_, *targetInfo, pe, vp, pe == css::PseudoElement::Other ? which : std::string());
      for (const auto& [k, v] : resolved) {
        if (v.isNumber()) out.setProperty(rt, k.c_str(), v.number);
        else if (v.isString()) out.setProperty(rt, k.c_str(), jsi::String::createFromUtf8(rt, v.raw));
      }
    }
    return out;
  });
  define("__rcxSampleKeyframe", 3, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t count) {
    jsi::Object out(rt);
    if (count < 2 || !args[0].isString() || !args[1].isNumber()) return out;
    std::string name = args[0].asString(rt).utf8(rt);
    float progress = static_cast<float>(args[1].getNumber());
    std::string easing = (count >= 3 && args[2].isString()) ? args[2].asString(rt).utf8(rt) : "linear";
    css::Viewport vp{width_, height_, darkMode_};
    auto sampled = css::sampleKeyframes(stylesheet_, name, progress, stylesheet_.rootFontSize, vp, easing);
    for (const auto& [k, v] : sampled) {
      if (v.isNumber()) out.setProperty(rt, k.c_str(), v.number);
      else if (v.isString()) out.setProperty(rt, k.c_str(), jsi::String::createFromUtf8(rt, v.raw));
    }
    return out;
  });
  define("__rcxGetFontFaces", 0, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value*, size_t) {
    jsi::Array arr(rt, stylesheet_.fontFaces.size());
    for (size_t i = 0; i < stylesheet_.fontFaces.size(); ++i) {
      const auto& ff = stylesheet_.fontFaces[i];
      jsi::Object obj(rt);
      obj.setProperty(rt, "fontFamily", jsi::String::createFromUtf8(rt, ff.fontFamily));
      obj.setProperty(rt, "src", jsi::String::createFromUtf8(rt, ff.src));
      obj.setProperty(rt, "fontWeight", jsi::String::createFromUtf8(rt, ff.fontWeight));
      obj.setProperty(rt, "fontStyle", jsi::String::createFromUtf8(rt, ff.fontStyle));
      arr.setValueAtIndex(rt, i, obj);
    }
    return arr;
  });
  define("__rcxCreateBuffer", 1, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t) {
    size_t length = static_cast<size_t>(std::max(0.0, args[0].asNumber()));
    int id = createBuffer(length);
    std::shared_ptr<SharedBuffer> buffer;
    {
      std::lock_guard<std::mutex> lock(bufferMutex_);
      buffer = buffers_.at(id);
    }
    jsi::Object result(rt);
    result.setProperty(rt, "id", id);
    result.setProperty(rt, "buffer", jsi::ArrayBuffer(rt, buffer));
    return result;
  });
  define("__rcxGetBuffer", 1, [this](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t) {
    int id = static_cast<int>(args[0].asNumber());
    std::shared_ptr<SharedBuffer> buffer;
    {
      std::lock_guard<std::mutex> lock(bufferMutex_);
      auto found = buffers_.find(id);
      if (found == buffers_.end()) return jsi::Value::null();
      buffer = found->second;
    }
    return jsi::Value(jsi::ArrayBuffer(rt, buffer));
  });
  define("__rcxRetainBuffer", 1, [this](jsi::Runtime&, const jsi::Value&, const jsi::Value* args, size_t) {
    retainBuffer(static_cast<int>(args[0].asNumber()));
    return jsi::Value::undefined();
  });
  define("__rcxReleaseBuffer", 1, [this](jsi::Runtime&, const jsi::Value&, const jsi::Value* args, size_t) {
    releaseBuffer(static_cast<int>(args[0].asNumber()));
    return jsi::Value::undefined();
  });
  define("__rcxWrapObject", 3, [this, background](jsi::Runtime& rt, const jsi::Value&, const jsi::Value* args, size_t count) {
    std::string module = args[0].asString(rt).utf8(rt);
    std::string id = args[1].asString(rt).utf8(rt);
    std::vector<std::string> methods;
    if (count > 2 && args[2].isObject()) {
      auto arr = args[2].asObject(rt).asArray(rt);
      for (size_t i = 0; i < arr.size(rt); i++) {
        methods.push_back(arr.getValueAtIndex(rt, i).asString(rt).utf8(rt));
      }
    }
    return jsi::Object::createFromHostObject(rt, std::make_shared<NativeObject>(platform_, background, std::move(module), std::move(id), std::move(methods)));
  });
}

void App::evaluate(jsi::Runtime& runtime, const std::string& code, const char* name) {
  try {
    runtime.evaluateJavaScript(std::make_shared<jsi::StringBuffer>(code), name);
    runtime.drainMicrotasks();
  } catch (const jsi::JSIException& error) {
    platform_.log(error.what());
    throw;
  }
}

void App::start(std::string mainCode, std::string backgroundCode, float width, float height) {
  width_ = width;
  height_ = height;
  main_ = makeRuntime();
  install(*main_, false);
  evaluate(*main_, mainCode, "main.js");
  platform_.postBackground([this, code = std::move(backgroundCode)] {
    background_ = makeRuntime();
    install(*background_, true);
    evaluate(*background_, code, "background.js");
  });
}

void App::resize(float width, float height) {
  width_ = width;
  height_ = height;
  restyleAll();
  layout();
}

void App::call(bool background, const char* name, const std::function<void(jsi::Runtime&, jsi::Function&)>& invoke) {
  jsi::Runtime* runtime = background ? background_.get() : main_.get();
  if (!runtime) return;
  try {
    auto fn = runtime->global().getPropertyAsFunction(*runtime, name);
    invoke(*runtime, fn);
    runtime->drainMicrotasks();
  } catch (const std::exception& error) {
    platform_.log(error.what());
  }
}

void App::event(int id, std::string name, std::string json) {
  platform_.postBackground([this, id, name = std::move(name), json = std::move(json)] {
    call(true, "__rcxEvent", [&](jsi::Runtime& rt, jsi::Function& fn) {
      fn.call(rt, id, jsi::String::createFromUtf8(rt, name), jsi::String::createFromUtf8(rt, json));
    });
  });
}

void App::fire(bool background, int timer) {
  call(background, "__rcxFire", [&](jsi::Runtime& rt, jsi::Function& fn) { fn.call(rt, timer); });
}

void App::reply(bool background, int call, const std::string& replies) {
  this->call(background, "__rcxNative", [&](jsi::Runtime& rt, jsi::Function& fn) {
    fn.call(rt, call, jsi::String::createFromUtf8(rt, replies));
  });
}

void App::create(int id, const std::string& type) {
  auto node = std::make_unique<Node>(Node{id, type, "", &platform_, YGNodeNew()});
  YGNodeSetContext(node->yoga, node.get());
  if (type != "view" && type != "scroll" && type != "image" && type != "webview") YGNodeSetMeasureFunc(node->yoga, measureNode);
  platform_.create(id, type);
  nodes_[id] = std::move(node);
}

void App::detach(Node& child) {
  if (!child.parent) return;
  auto& siblings = child.parent->children;
  siblings.erase(std::remove(siblings.begin(), siblings.end(), &child), siblings.end());
  YGNodeRemoveChild(child.parent->yoga, child.yoga);
  child.parent = nullptr;
}

void App::destroy(Node& node) {
  while (!node.children.empty()) destroy(*node.children.back());
  detach(node);
  int id = node.id;
  if (id) platform_.remove(id);
  YGNodeFree(node.yoga);
  nodes_.erase(id);
}

void App::apply(const std::string& json, bool background) {
  auto& rt = *main_;
  try {
    auto parse = rt.global().getPropertyAsObject(rt, "JSON").getPropertyAsFunction(rt, "parse");
    auto ops = parse.call(rt, jsi::String::createFromUtf8(rt, json)).asObject(rt).asArray(rt);
    bool handover = background && !handedOver_;
    for (size_t i = 0; i < ops.size(rt); i++) {
      auto op = ops.getValueAtIndex(rt, i).asObject(rt).asArray(rt);
      auto number = [&](size_t at) { return static_cast<int>(op.getValueAtIndex(rt, at).asNumber()); };
      auto text = [&](size_t at) { return op.getValueAtIndex(rt, at).asString(rt).utf8(rt); };
      int kind = number(0);
      if (kind == 0 || kind == 1) {
        int id = number(1);
        size_t at = 2;
        if (kind == 0) {
          std::string type = text(at++);
          if (handover) seen_.insert(id);
          auto found = nodes_.find(id);
          if (found != nodes_.end() && found->second->type != type) destroy(*found->second);
          if (!nodes_.count(id)) create(id, type);
        }
        auto found = nodes_.find(id);
        if (found == nodes_.end()) continue;
        Node& node = *found->second;
        auto object = op.getValueAtIndex(rt, at).asObject(rt);
        auto stringify = rt.global().getPropertyAsObject(rt, "JSON").getPropertyAsFunction(rt, "stringify");
        std::string source = stringify.call(rt, object).asString(rt).utf8(rt);
        if (source == node.props) continue;
        style(node, rt, object);
        node.props = source;
        platform_.update(id, stringify.call(rt, object).asString(rt).utf8(rt));
        if (YGNodeHasMeasureFunc(node.yoga)) YGNodeMarkDirty(node.yoga);
      } else {
        auto parent = nodes_.find(number(1));
        auto child = nodes_.find(number(2));
        if (parent == nodes_.end() || child == nodes_.end()) continue;
        if (kind == 3) {
          destroy(*child->second);
          continue;
        }
        Node& owner = *parent->second;
        Node& node = *child->second;
        detach(node);
        int before = number(3);
        auto position = std::find_if(owner.children.begin(), owner.children.end(), [before](Node* n) { return n->id == before; });
        int index = static_cast<int>(position - owner.children.begin());
        owner.children.insert(position, &node);
        node.parent = &owner;
        YGNodeInsertChild(owner.yoga, node.yoga, index);
        platform_.insert(owner.id, node.id, index);
      }
    }
    if (handover) {
      std::vector<int> stale;
      for (auto& entry : nodes_) {
        if (entry.first && !seen_.count(entry.first)) stale.push_back(entry.first);
      }
      for (int id : stale) {
        if (nodes_.count(id)) destroy(*nodes_.at(id));
      }
      seen_.clear();
      handedOver_ = true;
    }
    layout();
  } catch (const std::exception& error) {
    platform_.log(error.what());
  }
}

template <typename E>
static bool named(const std::string& value, const char* (*name)(E), E& out) {
  for (int i = 0;; i++) {
    std::string current = name(static_cast<E>(i));
    if (current == "unknown") return false;
    if (current == value) {
      out = static_cast<E>(i);
      return true;
    }
  }
}

static bool parsePercent(const std::string& word, float& out) {
  if (word.size() < 2 || word.back() != '%') return false;
  const char* begin = word.c_str();
  char* end = nullptr;
  float parsed = std::strtof(begin, &end);
  if (end != begin + word.size() - 1 || !std::isfinite(parsed)) return false;
  out = parsed;
  return true;
}

static bool declare(Node& node, const std::string& key, const std::string& word, bool isNumber, float number) {
  YGNodeRef n = node.yoga;
  bool percent = parsePercent(word, number);
  bool length = isNumber || percent;

  auto size = [&](const char* name, auto points, auto relative) {
    if (key != name || !(length || word == "auto")) return false;
    if (isNumber) points(n, number);
    if (percent) relative(n, number);
    return true;
  };
  if (size("width", YGNodeStyleSetWidth, YGNodeStyleSetWidthPercent)) return true;
  if (size("height", YGNodeStyleSetHeight, YGNodeStyleSetHeightPercent)) return true;
  if (size("minWidth", YGNodeStyleSetMinWidth, YGNodeStyleSetMinWidthPercent)) return true;
  if (size("minHeight", YGNodeStyleSetMinHeight, YGNodeStyleSetMinHeightPercent)) return true;
  if (size("maxWidth", YGNodeStyleSetMaxWidth, YGNodeStyleSetMaxWidthPercent)) return true;
  if (size("maxHeight", YGNodeStyleSetMaxHeight, YGNodeStyleSetMaxHeightPercent)) return true;

  auto box = [&](const std::string& prefix, auto points, auto relative) {
    if (key.rfind(prefix, 0) != 0 || !length) return false;
    std::string side = key.substr(prefix.size());
    if (side.empty()) side = "all";
    side[0] = static_cast<char>(std::tolower(side[0]));
    YGEdge edge;
    if (!named(side, YGEdgeToString, edge)) return false;
    if (isNumber) points(n, edge, number);
    if (percent) relative(n, edge, number);
    return true;
  };
  if (box("margin", YGNodeStyleSetMargin, YGNodeStyleSetMarginPercent)) return true;
  if (box("padding", YGNodeStyleSetPadding, YGNodeStyleSetPaddingPercent)) return true;
  YGEdge side;
  if (length && named(key, YGEdgeToString, side)) {
    if (isNumber) YGNodeStyleSetPosition(n, side, number);
    else YGNodeStyleSetPositionPercent(n, side, number);
    return true;
  }

  if (isNumber) {
    if (key == "flexGrow") node.grow = number;
    else if (key == "flexShrink") node.shrink = number;
    else if (key == "flex") { node.grow = number; node.shrink = 1; node.basis = 0; node.percentBasis = true; }
    else if (key == "borderWidth") YGNodeStyleSetBorder(n, YGEdgeAll, number);
    else if (key == "gap") YGNodeStyleSetGap(n, YGGutterAll, number);
    else if (key == "rowGap") YGNodeStyleSetGap(n, YGGutterRow, number);
    else if (key == "columnGap") YGNodeStyleSetGap(n, YGGutterColumn, number);
    else if (key != "flexBasis") return false;
    if (key == "flexBasis") node.basis = number;
    return true;
  }
  if (key == "flexBasis") {
    if (percent) { node.basis = number; node.percentBasis = true; }
    return percent || word == "auto";
  }

  YGFlexDirection direction;
  YGJustify justify;
  YGAlign align;
  YGWrap wrap;
  YGPositionType position;
  if (key == "display") {
    if (word == "flex") node.flex = true;
    else if (word == "none") YGNodeStyleSetDisplay(n, YGDisplayNone);
    else if (word != "block") return false;
    return true;
  }
  if (key == "flexDirection" && named(word, YGFlexDirectionToString, direction)) YGNodeStyleSetFlexDirection(n, direction);
  else if (key == "justifyContent" && named(word, YGJustifyToString, justify)) YGNodeStyleSetJustifyContent(n, justify);
  else if (key == "alignItems" && named(word, YGAlignToString, align)) YGNodeStyleSetAlignItems(n, align);
  else if (key == "alignSelf" && named(word, YGAlignToString, align)) YGNodeStyleSetAlignSelf(n, align);
  else if (key == "flexWrap" && named(word == "nowrap" ? "no-wrap" : word, YGWrapToString, wrap)) YGNodeStyleSetFlexWrap(n, wrap);
  else if (key == "position" && named(word, YGPositionTypeToString, position)) YGNodeStyleSetPositionType(n, position);
  else return false;
  return true;
}

void App::restyle(Node& node) {
  if (!main_ || node.props.empty()) return;
  jsi::Runtime& rt = *main_;
  try {
    auto json = rt.global().getPropertyAsObject(rt, "JSON");
    auto parse = json.getPropertyAsFunction(rt, "parse");
    auto stringify = json.getPropertyAsFunction(rt, "stringify");
    auto object = parse.call(rt, jsi::String::createFromUtf8(rt, node.props)).asObject(rt);
    style(node, rt, object);
    platform_.update(node.id, stringify.call(rt, object).asString(rt).utf8(rt));
    if (YGNodeHasMeasureFunc(node.yoga)) YGNodeMarkDirty(node.yoga);
  } catch (const std::exception& error) {
    platform_.log(std::string("restyle failed: ") + error.what());
  }
}

void App::restyleSubtree(Node& node) {
  restyle(node);
  for (Node* child : node.children) restyleSubtree(*child);
}

void App::restyleAll() {
  auto root = nodes_.find(0);
  if (root != nodes_.end()) restyleSubtree(*root->second);
}

void App::loadStylesheet(const std::string& css) {
  css::appendStylesheet(stylesheet_, css);
  if (!nodes_.empty()) {
    restyleAll();
    layout();
  }
}

void App::setDarkMode(bool dark) {
  darkMode_ = dark;
  restyleAll();
  layout();
}

void App::setNodeState(int id, uint8_t state) {
  auto it = nodes_.find(id);
  if (it == nodes_.end()) return;
  if (it->second->state == state) return;
  Node& target = *it->second;
  target.state = state;
  restyleSubtree(target);
  if (target.parent) {
    const auto& kids = target.parent->children;
    auto pos = std::find(kids.begin(), kids.end(), &target);
    if (pos != kids.end()) {
      for (auto sib = pos + 1; sib != kids.end(); ++sib) {
        restyleSubtree(**sib);
      }
    }
  }
  layout();
}

void App::style(Node& node, jsi::Runtime& rt, jsi::Object& props) {
  YGNodeRef n = node.yoga;
  YGNodeRef blank = YGNodeNew();
  YGNodeCopyStyle(n, blank);
  YGNodeFree(blank);
  if (node.type == "scroll") YGNodeStyleSetOverflow(n, YGOverflowScroll);
  YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
  node.flex = false;
  node.grow = 0;
  node.shrink = 1;
  node.basis = -1;
  node.percentBasis = false;

  std::unordered_set<std::string> inlineKeys;
  auto names = props.getPropertyNames(rt);
  for (size_t i = 0; i < names.size(rt); i++) {
    inlineKeys.insert(names.getValueAtIndex(rt, i).asString(rt).utf8(rt));
  }

  node.classes.clear();
  if (inlineKeys.count("className")) {
    auto cn = props.getProperty(rt, "className");
    if (cn.isString()) node.classes = css::splitClassNames(cn.asString(rt).utf8(rt));
  }
  node.elementId.clear();
  if (inlineKeys.count("id")) {
    auto idVal = props.getProperty(rt, "id");
    if (idVal.isString()) node.elementId = idVal.asString(rt).utf8(rt);
  }
  node.attributes.clear();
  node.containerName.clear();
  for (const auto& k : inlineKeys) {
    auto val = props.getProperty(rt, k.c_str());
    if (k == "containerName" || k == "container-name") {
      if (val.isString()) node.containerName = val.asString(rt).utf8(rt);
      continue;
    }
    if (k == "className" || k == "style" || k == "children" || k == "unhandled" ||
        k == "text" || k == "runs" || k == "html") {
      continue;
    }
    if (val.isString()) node.attributes[css::toLower(k)] = val.asString(rt).utf8(rt);
    else if (val.isBool()) node.attributes[css::toLower(k)] = val.getBool() ? "true" : "false";
    else if (val.isNumber()) node.attributes[css::toLower(k)] = std::to_string(val.asNumber());
  }

  std::vector<std::string> rest;
  if (!stylesheet_.rules.empty()) {
    std::deque<css::ElementInfo> arena;
    const css::ElementInfo* targetInfo = buildLineage(node, arena);

    css::Viewport vp{width_, height_, darkMode_};
    auto resolved = targetInfo ? css::resolve(stylesheet_, *targetInfo, vp)
                               : std::unordered_map<std::string, css::CssValue>();
    std::unordered_set<std::string> importantKeys;
    for (const auto& [key, val] : resolved) {
      if (inlineKeys.count(key) && !val.important) continue;
      if (val.important) importantKeys.insert(key);
      std::string word = val.isString() ? val.raw : "";
      float number = val.isNumber() ? val.number : 0;
      if (!declare(node, key, word, val.isNumber(), number)) {
        if (val.isNumber()) props.setProperty(rt, key.c_str(), val.number);
        else if (val.isString()) props.setProperty(rt, key.c_str(), jsi::String::createFromUtf8(rt, val.raw));
        rest.push_back(key);
      }
    }

    for (size_t i = 0; i < names.size(rt); i++) {
      std::string key = names.getValueAtIndex(rt, i).asString(rt).utf8(rt);
      if (importantKeys.count(key)) continue;
      auto value = props.getProperty(rt, key.c_str());
      std::string word = value.isString() ? value.asString(rt).utf8(rt) : "";
      float number = value.isNumber() ? static_cast<float>(value.asNumber()) : 0;
      if (!declare(node, key, word, value.isNumber(), number)) rest.push_back(key);
    }
  } else {
    for (size_t i = 0; i < names.size(rt); i++) {
      std::string key = names.getValueAtIndex(rt, i).asString(rt).utf8(rt);
      auto value = props.getProperty(rt, key.c_str());
      std::string word = value.isString() ? value.asString(rt).utf8(rt) : "";
      float number = value.isNumber() ? static_cast<float>(value.asNumber()) : 0;
      if (!declare(node, key, word, value.isNumber(), number)) rest.push_back(key);
    }
  }
  if (!node.flex) {
    YGNodeStyleSetFlexDirection(n, YGFlexDirectionColumn);
    YGNodeStyleSetJustifyContent(n, YGJustifyFlexStart);
    YGNodeStyleSetAlignItems(n, YGAlignStretch);
    YGNodeStyleSetGap(n, YGGutterAll, 0);
    YGNodeStyleSetGap(n, YGGutterRow, 0);
    YGNodeStyleSetGap(n, YGGutterColumn, 0);
  }
  jsi::Array unhandled(rt, rest.size());
  for (size_t i = 0; i < rest.size(); i++) unhandled.setValueAtIndex(rt, i, jsi::String::createFromUtf8(rt, rest[i]));
  props.setProperty(rt, "unhandled", unhandled);
}

void App::settle(Node& node) {
  for (Node* child : node.children) {
    YGNodeRef n = child->yoga;
    YGNodeStyleSetFlexGrow(n, node.flex ? child->grow : 0);
    YGNodeStyleSetFlexShrink(n, node.flex ? child->shrink : 0);
    if (!node.flex || child->basis < 0) {
      YGNodeStyleSetFlexBasisAuto(n);
    } else if (child->percentBasis) {
      YGNodeStyleSetFlexBasisPercent(n, child->basis);
    } else {
      YGNodeStyleSetFlexBasis(n, child->basis);
    }
    settle(*child);
  }
}

void App::layout() {
  YGNodeRef root = nodes_.at(0)->yoga;
  YGNodeStyleSetWidth(root, width_);
  YGNodeStyleSetHeight(root, height_);
  settle(*nodes_.at(0));
  YGNodeCalculateLayout(root, width_, height_, YGDirectionLTR);
  place(*nodes_.at(0));
}

void App::place(Node& node) {
  if (node.id) {
    float contentWidth = 0;
    float contentHeight = 0;
    for (Node* child : node.children) {
      contentWidth = std::max(contentWidth, YGNodeLayoutGetLeft(child->yoga) + YGNodeLayoutGetWidth(child->yoga) + YGNodeLayoutGetMargin(child->yoga, YGEdgeRight));
      contentHeight = std::max(contentHeight, YGNodeLayoutGetTop(child->yoga) + YGNodeLayoutGetHeight(child->yoga) + YGNodeLayoutGetMargin(child->yoga, YGEdgeBottom));
    }
    contentWidth += YGNodeLayoutGetPadding(node.yoga, YGEdgeRight);
    contentHeight += YGNodeLayoutGetPadding(node.yoga, YGEdgeBottom);
    platform_.frame(node.id, YGNodeLayoutGetLeft(node.yoga), YGNodeLayoutGetTop(node.yoga), YGNodeLayoutGetWidth(node.yoga), YGNodeLayoutGetHeight(node.yoga), contentWidth, contentHeight);
  }
  for (Node* child : node.children) place(*child);
}

}
