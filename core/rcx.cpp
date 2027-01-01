#include "rcx.h"
#include "svg_path.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <sstream>
#include <unordered_set>
#include <hermes/hermes.h>

namespace jsi = facebook::jsi;

namespace rcx {

static void dressText(jsi::Runtime& rt, jsi::Object& props, std::unordered_set<std::string>& used);
static void applyFilter(jsi::Runtime& rt, jsi::Object& props, const std::string& filter);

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

struct RcxHostSSI : ssi::StyleSheetInterface {
  std::unordered_map<std::string, ssi::CssValue> values;
  std::vector<std::string> order;
  std::string cacheKey() const override { return "rcx-host-codegen-v1"; }
  void setProperty(const std::string& camelProp, const ssi::CssValue& value) override {
    if (values.find(camelProp) == values.end()) order.push_back(camelProp);
    values[camelProp] = value;
  }
  void commit() override {}
};

static ssi::ElementInfo* buildSubtree(
    const Node* n,
    const ssi::ElementInfo* parent,
    std::deque<ssi::ElementInfo>& arena,
    int depth) {
  ssi::ElementInfo info;
  info.tag = n->type;
  info.id = n->elementId;
  info.classes = n->classes;
  info.attributes = n->attributes;
  info.containerName = n->containerName;
  float cw = YGNodeLayoutGetWidth(n->yoga);
  float ch = YGNodeLayoutGetHeight(n->yoga);
  if (std::isfinite(cw) && cw >= 0) info.containerWidth = cw;
  if (std::isfinite(ch) && ch >= 0) info.containerHeight = ch;
  info.isEmpty = std::all_of(n->children.begin(), n->children.end(), [](const Node* c) { return c->pseudo != ssi::PseudoElement::None; });
  info.state = n->state;
  info.parent = parent;
  arena.push_back(std::move(info));
  ssi::ElementInfo* self = &arena.back();

  if (depth < 64 && !n->children.empty()) {
    std::unordered_map<std::string, int> typeCounts;
    int count = 0;
    for (const Node* c : n->children) {
      if (c->pseudo != ssi::PseudoElement::None) continue;
      ++typeCounts[ssi::toLower(c->type)];
      ++count;
    }
    ssi::ElementInfo* prev = nullptr;
    int idx = 0;
    for (const Node* c : n->children) {
      if (c->pseudo != ssi::PseudoElement::None) continue;
      ++idx;
      ssi::ElementInfo* childInfo = buildSubtree(c, self, arena, depth + 1);
      childInfo->siblingIndex = idx;
      childInfo->siblingCount = count;
      childInfo->siblingsOfType = typeCounts[ssi::toLower(c->type)];
      childInfo->prevSibling = prev;
      if (prev) prev->hasNextSibling = true;
      prev = childInfo;
      self->children.push_back(childInfo);
    }
  }
  return self;
}

static const ssi::ElementInfo* buildLineage(const Node& target, std::deque<ssi::ElementInfo>& arena, bool includeDescendants = false) {
  std::vector<const Node*> lineage;
  for (const Node* cur = &target; cur != nullptr; cur = cur->parent) lineage.push_back(cur);

  auto makeInfo = [&arena](const Node* n, const ssi::ElementInfo* parent) -> ssi::ElementInfo& {
    ssi::ElementInfo info;
    info.tag = n->type;
    info.id = n->elementId;
    info.classes = n->classes;
    info.attributes = n->attributes;
    info.containerName = n->containerName;
    float cw = YGNodeLayoutGetWidth(n->yoga);
    float ch = YGNodeLayoutGetHeight(n->yoga);
    if (std::isfinite(cw) && cw >= 0) info.containerWidth = cw;
    if (std::isfinite(ch) && ch >= 0) info.containerHeight = ch;
    info.isEmpty = std::all_of(n->children.begin(), n->children.end(), [](const Node* c) { return c->pseudo != ssi::PseudoElement::None; });
    info.state = n->state;
    info.parent = parent;
    arena.push_back(std::move(info));
    return arena.back();
  };

  const ssi::ElementInfo* parentInfo = nullptr;
  for (auto it = lineage.rbegin(); it != lineage.rend(); ++it) {
    const Node* nptr = *it;
    ssi::ElementInfo* levelInfo = nullptr;
    if (nptr->parent) {
      const auto& kids = nptr->parent->children;
      std::unordered_map<std::string, int> typeCounts;
      int count = 0;
      for (const Node* s : kids) {
        if (s->pseudo != ssi::PseudoElement::None) continue;
        ++typeCounts[ssi::toLower(s->type)];
        ++count;
      }
      ssi::ElementInfo* prev = nullptr;
      int index = 0;
      for (const Node* s : kids) {
        if (s->pseudo != ssi::PseudoElement::None) continue;
        ++index;
        ssi::ElementInfo& info = makeInfo(s, parentInfo);
        info.siblingIndex = index;
        info.siblingCount = count;
        info.siblingsOfType = typeCounts[ssi::toLower(s->type)];
        info.prevSibling = prev;
        if (prev) prev->hasNextSibling = true;
        prev = &info;
        if (parentInfo) const_cast<ssi::ElementInfo*>(parentInfo)->children.push_back(&info);
        if (s == nptr) levelInfo = &info;
      }
    }
    if (!levelInfo) levelInfo = &makeInfo(nptr, parentInfo);
    parentInfo = levelInfo;
  }

  if (includeDescendants && parentInfo && !target.children.empty()) {
    ssi::ElementInfo* tgt = const_cast<ssi::ElementInfo*>(parentInfo);
    std::unordered_map<std::string, int> typeCounts;
    int count = 0;
    for (const Node* c : target.children) {
      if (c->pseudo != ssi::PseudoElement::None) continue;
      ++typeCounts[ssi::toLower(c->type)];
      ++count;
    }
    ssi::ElementInfo* prev = nullptr;
    int idx = 0;
    for (const Node* c : target.children) {
      if (c->pseudo != ssi::PseudoElement::None) continue;
      ++idx;
      ssi::ElementInfo* childInfo = buildSubtree(c, tgt, arena, 1);
      childInfo->siblingIndex = idx;
      childInfo->siblingCount = count;
      childInfo->siblingsOfType = typeCounts[ssi::toLower(c->type)];
      childInfo->prevSibling = prev;
      if (prev) prev->hasNextSibling = true;
      prev = childInfo;
      tgt->children.push_back(childInfo);
    }
  }
  return parentInfo;
}

static std::unique_ptr<Node> makeNode(int id, const std::string& type, Platform* platform) {
  auto node = std::make_unique<Node>();
  node->id = id;
  node->type = type;
  node->platform = platform;
  node->yoga = YGNodeNew();
  return node;
}

ssi::Viewport App::currentViewport() const {
  return ssi::Viewport{width_, height_, darkMode_, prefersReducedMotion_, canHover_, finePointer_};
}

App::App(Platform& platform) : platform_(platform) {
  RcxHostSSI hostSsi;
  stylesheet_ = ssi::parseStylesheet("", true, fontScale_, &hostSsi);
  nodes_.emplace(0, makeNode(0, "root", &platform));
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
        rt, name, 1, [this](jsi::Runtime&, const jsi::Value&, const jsi::Value* args, size_t count) {
          if (count >= 1) app_.retainBuffer(static_cast<int>(args[0].asNumber()));
          return jsi::Value::undefined();
        });
  }
  if (prop == "releaseBuffer") {
    return jsi::Function::createFromHostFunction(
        rt, name, 1, [this](jsi::Runtime&, const jsi::Value&, const jsi::Value* args, size_t count) {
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
    std::string url = args[0].toString(rt).utf8(rt);
    std::string lower = ssi::toLower(ssi::trim(url));
    if (lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0 ||
        lower.rfind("mailto:", 0) == 0 || lower.rfind("tel:", 0) == 0 || lower.rfind("sms:", 0) == 0) {
      platform_.invoke(false, 0, "$system", "openUrl", url);
    } else {
      platform_.log("blocked unsupported URL scheme: " + url);
    }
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
    ssi::Viewport vp = currentViewport();
    std::unordered_map<std::string, ssi::CssValue> resolved;
    auto nodeIt = (nodeId >= 0) ? nodes_.find(nodeId) : nodes_.end();
    RcxHostSSI hostSsi;
    if (nodeIt != nodes_.end()) {
      std::deque<ssi::ElementInfo> arena;
      const ssi::ElementInfo* targetInfo = buildLineage(*nodeIt->second, arena, stylesheet_.hasRelationalSelectors);
      if (targetInfo) {
        ssi::resolve(stylesheet_, *targetInfo, hostSsi, vp);
        resolved = std::move(hostSsi.values);
      }
    } else {
      ssi::ElementInfo el;
      el.tag = tag;
      el.classes = ssi::splitClassNames(className);
      ssi::resolve(stylesheet_, el, hostSsi, vp);
      resolved = std::move(hostSsi.values);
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
    std::string which = ssi::toLower(args[1].asString(rt).utf8(rt));
    while (!which.empty() && which.front() == ':') which.erase(which.begin());
    ssi::PseudoElement pe = (which == "before") ? ssi::PseudoElement::Before
                          : (which == "after") ? ssi::PseudoElement::After
                          : (!which.empty() ? ssi::PseudoElement::Other : ssi::PseudoElement::None);
    if (pe == ssi::PseudoElement::None) return out;
    auto nodeIt = nodes_.find(nodeId);
    if (nodeIt == nodes_.end()) return out;
    std::deque<ssi::ElementInfo> arena;
    const ssi::ElementInfo* targetInfo = buildLineage(*nodeIt->second, arena, stylesheet_.hasRelationalSelectors);
    if (targetInfo) {
      ssi::Viewport vp = currentViewport();
      RcxHostSSI hostSsi;
      ssi::resolve(stylesheet_, *targetInfo, hostSsi, vp, pe, pe == ssi::PseudoElement::Other ? which : std::string());
      auto& resolved = hostSsi.values;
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
    ssi::Viewport vp = currentViewport();
    RcxHostSSI hostSsi;
    auto sampled = ssi::sampleKeyframes(stylesheet_, name, progress, stylesheet_.rootFontSize, vp, easing, &hostSsi);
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
  if (!background && timer < 0) return tick();
  call(background, "__rcxFire", [&](jsi::Runtime& rt, jsi::Function& fn) { fn.call(rt, timer); });
}

void App::reply(bool background, int call, const std::string& replies) {
  this->call(background, "__rcxNative", [&](jsi::Runtime& rt, jsi::Function& fn) {
    fn.call(rt, call, jsi::String::createFromUtf8(rt, replies));
  });
}

void App::create(int id, const std::string& type) {
  auto node = makeNode(id, type, &platform_);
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
  if (!background && handedOver_) return;
  auto& rt = *main_;
  try {
    auto jsonObj = rt.global().getPropertyAsObject(rt, "JSON");
    auto parse = jsonObj.getPropertyAsFunction(rt, "parse");
    auto stringify = jsonObj.getPropertyAsFunction(rt, "stringify");
    auto ops = parse.call(rt, jsi::String::createFromUtf8(rt, json)).asObject(rt).asArray(rt);
    bool handover = background && !handedOver_;
    std::set<int> dirty;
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
        std::string source = stringify.call(rt, object).asString(rt).utf8(rt);
        if (source == node.props) continue;
        auto classes = node.classes;
        auto attributes = node.attributes;
        style(node, rt, object);
        node.props = source;
        if (classes != node.classes || attributes != node.attributes) dirty.insert(node.parent ? node.parent->id : id);
        std::string resolvedJson = stringify.call(rt, object).asString(rt).utf8(rt);
        platform_.update(id, resolvedJson);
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
        if (position == owner.children.end() && !owner.children.empty() && owner.children.back()->pseudo == ssi::PseudoElement::After) --position;
        int index = static_cast<int>(position - owner.children.begin());
        owner.children.insert(position, &node);
        node.parent = &owner;
        YGNodeInsertChild(owner.yoga, node.yoga, index);
        platform_.insert(owner.id, node.id, index);
        dirty.insert(owner.id);
      }
    }
    if (handover) {
      std::vector<int> stale;
      for (auto& entry : nodes_) {
        if (entry.first > 0 && !seen_.count(entry.first)) stale.push_back(entry.first);
      }
      for (int id : stale) {
        if (nodes_.count(id)) destroy(*nodes_.at(id));
      }
      seen_.clear();
      handedOver_ = true;
    }
    for (int id : dirty) {
      auto found = nodes_.find(id);
      if (found == nodes_.end()) continue;
      Node* above = found->second->parent;
      while (above && !dirty.count(above->id)) above = above->parent;
      if (!above) restyleSubtree(*found->second);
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

  if (key == "aspectRatio") {
    if (word == "auto") return true;
    float ratio = number;
    if (!isNumber) {
      char* end = nullptr;
      ratio = std::strtof(word.c_str(), &end);
      if (end == word.c_str()) return false;
      while (*end == ' ') end++;
      if (*end == '/') {
        float below = std::strtof(end + 1, &end);
        if (below <= 0) return false;
        ratio /= below;
      }
      if (*end != '\0') return false;
    }
    if (ratio <= 0) return false;
    YGNodeStyleSetAspectRatio(n, ratio);
    return true;
  }
  if (key == "order") {
    if (!isNumber) return false;
    node.order = static_cast<int>(number);
    return false;
  }
  if (key == "direction") {
    if (word == "rtl") YGNodeStyleSetDirection(n, YGDirectionRTL);
    else if (word == "ltr") YGNodeStyleSetDirection(n, YGDirectionLTR);
    return false;
  }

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
    if (key == "gap" || key == "columnGap") node.gap = number;
    if (key == "flexGrow") node.grow = number;
    else if (key == "flexShrink") node.shrink = number;
    else if (key == "flex") { node.grow = number; node.shrink = 1; node.basis = 0; node.percentBasis = true; }
    else if (key == "borderWidth") YGNodeStyleSetBorder(n, YGEdgeAll, number);
    else if (key == "borderTopWidth") YGNodeStyleSetBorder(n, YGEdgeTop, number);
    else if (key == "borderRightWidth") YGNodeStyleSetBorder(n, YGEdgeRight, number);
    else if (key == "borderBottomWidth") YGNodeStyleSetBorder(n, YGEdgeBottom, number);
    else if (key == "borderLeftWidth") YGNodeStyleSetBorder(n, YGEdgeLeft, number);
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
  if (key == "horizontal") {
    node.horizontal = (word == "true");
    return false;
  }
  if (key == "overflow") {
    if (word == "hidden") YGNodeStyleSetOverflow(n, YGOverflowHidden);
    else if (word == "scroll") YGNodeStyleSetOverflow(n, YGOverflowScroll);
    else if (word == "visible") YGNodeStyleSetOverflow(n, YGOverflowVisible);
    return false;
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

static bool usesState(const ssi::SelectorPart& part, uint8_t state) {
  if (part.requiredState & state) return true;
  for (const auto& functional : part.functionals) {
    for (const auto& branch : functional.branches) {
      for (const auto& nested : branch) {
        if (usesState(nested, state)) return true;
      }
    }
  }
  return false;
}

void App::loadStylesheet(const std::string& css) {
  RcxHostSSI hostSsi;
  size_t prevFonts = stylesheet_.fontFaces.size();
  ssi::appendStylesheet(stylesheet_, css, &hostSsi);
  if (!stylesheet_.imports.empty()) {
    ssi::resolveImports(
        stylesheet_,
        [this](const std::string& url, std::string& outCss) {
          return platform_.fetchStylesheet(url, outCss);
        },
        &hostSsi);
  }
  activeSelectors_.clear();
  hasPseudoRules_ = false;
  for (size_t rule = 0; rule < stylesheet_.rules.size(); ++rule) {
    if (stylesheet_.rules[rule].pseudo == ssi::PseudoElement::Before ||
        stylesheet_.rules[rule].pseudo == ssi::PseudoElement::After) {
      hasPseudoRules_ = true;
    }
    const auto& chain = stylesheet_.rules[rule].chain;
    for (size_t part = 0; part < chain.size(); ++part) {
      if (usesState(chain[part], ssi::StateActive)) activeSelectors_.emplace_back(rule, part);
    }
  }
  for (size_t i = prevFonts; i < stylesheet_.fontFaces.size(); ++i) {
    const auto& ff = stylesheet_.fontFaces[i];
    platform_.registerFont(ff.fontFamily, ff.src, ff.fontWeight, ff.fontStyle);
  }
  if (!nodes_.empty()) {
    restyleAll();
    layout();
  }
}

void App::setDarkMode(bool dark) {
  if (darkMode_ == dark) return;
  darkMode_ = dark;
  restyleAll();
  layout();
}

void App::setViewportPrefs(bool prefersReducedMotion, bool canHover, bool finePointer, float fontScale) {
  float clampedScale = fontScale > 0.0f ? fontScale : 1.0f;
  if (prefersReducedMotion_ == prefersReducedMotion && canHover_ == canHover &&
      finePointer_ == finePointer && std::fabs(fontScale_ - clampedScale) < 1e-4f) {
    return;
  }
  prefersReducedMotion_ = prefersReducedMotion;
  canHover_ = canHover;
  finePointer_ = finePointer;
  fontScale_ = clampedScale;
  stylesheet_.fontScale = clampedScale;
  stylesheet_.invalidateCache();
  restyleAll();
  layout();
}

void App::setNodeState(int id, uint8_t state) {
  auto it = nodes_.find(id);
  if (it == nodes_.end()) return;
  if (it->second->state == state) return;
  Node& target = *it->second;
  uint8_t changed = target.state ^ state;
  if (changed == ssi::StateActive) {
    bool couldMatchActiveSelector = false;
    for (const auto& [ruleIndex, partIndex] : activeSelectors_) {
      const auto& part = stylesheet_.rules[ruleIndex].chain[partIndex];
      if (!part.tag.empty() && ssi::toLower(target.type) != part.tag) continue;
      if (!part.id.empty() && target.elementId != part.id) continue;
      bool classesMatch = std::all_of(part.classes.begin(), part.classes.end(), [&](const std::string& name) {
        return std::find(target.classes.begin(), target.classes.end(), name) != target.classes.end();
      });
      if (classesMatch) {
        couldMatchActiveSelector = true;
        break;
      }
    }
    if (!couldMatchActiveSelector) {
      target.state = state;
      return;
    }
  }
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

static std::vector<std::string> splitOutside(const std::string& text, char separator) {
  std::vector<std::string> out;
  std::string part;
  int depth = 0;
  for (char c : text) {
    if (c == '(') depth++;
    if (c == ')') depth--;
    if (depth == 0 && c == separator) {
      if (!part.empty()) out.push_back(part);
      part.clear();
    } else {
      part.push_back(c);
    }
  }
  if (!part.empty()) out.push_back(part);
  return out;
}

struct Timing {
  std::string name;
  std::string easing = "ease";
  std::string direction = "normal";
  std::string fill = "none";
  double duration = 0;
  double delay = 0;
  double count = 1;
};

static Timing parseTiming(const std::string& text) {
  Timing out;
  bool timed = false;
  for (const auto& word : splitOutside(text, ' ')) {
    char* end = nullptr;
    double number = std::strtod(word.c_str(), &end);
    std::string unit = end;
    if (end != word.c_str() && (unit == "s" || unit == "ms")) {
      if (unit == "ms") number /= 1000;
      (timed ? out.delay : out.duration) = number;
      timed = true;
    } else if (end != word.c_str() && unit.empty()) {
      out.count = number;
    } else if (word == "infinite") {
      out.count = -1;
    } else if (word == "linear" || word.rfind("ease", 0) == 0 || word.rfind("step", 0) == 0 || word.rfind("cubic-bezier", 0) == 0) {
      out.easing = word;
    } else if (word == "reverse" || word == "alternate" || word == "alternate-reverse") {
      out.direction = word;
    } else if (word == "forwards" || word == "backwards" || word == "both") {
      out.fill = word;
    } else if (word != "normal" && word != "none" && word != "running") {
      out.name = word;
    }
  }
  return out;
}

static double seconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void App::animate(Node& node, std::unordered_map<std::string, ssi::CssValue>& resolved, const ssi::Viewport& vp, std::unordered_set<std::string>& used) {
  node.moving = false;
  if (vp.prefersReducedMotion) {
    node.tweens.clear();
    node.goals.clear();
    node.shown.clear();
    return;
  }
  double now = seconds();
  auto read = [&](const char* key) {
    auto it = resolved.find(key);
    if (it == resolved.end()) return std::string();
    used.insert(key);
    return it->second.raw;
  };
  std::string animation = read("animation");
  if (animation != node.animation) {
    node.animation = animation;
    node.animationStart = now;
  }
  for (const auto& item : splitOutside(animation, ',')) {
    Timing timing = parseTiming(item);
    if (timing.name.empty() || timing.duration <= 0) continue;
    double cycles = (now - node.animationStart - timing.delay) / timing.duration;
    bool done = timing.count >= 0 && cycles >= timing.count;
    if (!done) node.moving = true;
    if (cycles < 0 && timing.fill != "backwards" && timing.fill != "both") continue;
    if (done && timing.fill != "forwards" && timing.fill != "both") continue;
    cycles = std::max(0.0, done ? timing.count : cycles);
    double index = std::floor(cycles);
    double progress = cycles - index;
    if (done && progress == 0 && index > 0) {
      progress = 1;
      index -= 1;
    }
    bool odd = std::fmod(index, 2.0) == 1.0;
    if (timing.direction == "reverse" || (timing.direction == "alternate" && odd) || (timing.direction == "alternate-reverse" && !odd)) progress = 1 - progress;
    RcxHostSSI animSsi;
    for (auto& [key, value] : ssi::sampleKeyframes(stylesheet_, timing.name, static_cast<float>(progress), stylesheet_.rootFontSize, vp, timing.easing, &animSsi)) {
      resolved[key] = value;
    }
  }
  std::string transition = read("transition");
  if (!node.parent) return;
  std::vector<Timing> transitions;
  for (const auto& item : splitOutside(transition, ',')) transitions.push_back(parseTiming(item));
  for (auto& [key, value] : resolved) {
    const Timing* timing = nullptr;
    for (const auto& candidate : transitions) {
      if (candidate.name == "all" || ssi::toCamelCase(candidate.name) == key) timing = &candidate;
    }
    if (!timing || timing->duration <= 0) {
      node.goals.erase(key);
      node.tweens.erase(key);
      continue;
    }
    auto goal = node.goals.find(key);
    if (goal != node.goals.end() && (goal->second.raw != value.raw || goal->second.number != value.number)) {
      auto running = node.tweens.find(key);
      ssi::CssValue from = running != node.tweens.end() ? node.shown[key] : goal->second;
      node.tweens[key] = {from, now};
    }
    node.goals[key] = value;
    auto tween = node.tweens.find(key);
    if (tween == node.tweens.end()) continue;
    double t = std::max(0.0, std::min(1.0, (now - tween->second.start - timing->delay) / timing->duration));
    float eased = ssi::evalEasing(static_cast<float>(t), timing->easing);
    const ssi::CssValue from = tween->second.from;
    if (t >= 1) {
      node.tweens.erase(tween);
      continue;
    }
    node.moving = true;
    if (from.isNumber() && value.isNumber()) {
      value.number = from.number + (value.number - from.number) * eased;
    } else if (from.kind == ssi::CssValue::Kind::Color && value.kind == ssi::CssValue::Kind::Color) {
      value.raw = ssi::interpolateHexColor(from.raw, value.raw, eased);
    } else if (key == "transform") {
      value.raw = ssi::interpolateNumbers(from.raw, value.raw, eased);
    }
    node.shown[key] = value;
  }
}

void App::tick() {
  ticking_ = false;
  std::vector<int> moving;
  for (const auto& entry : nodes_) {
    if (entry.second->moving) moving.push_back(entry.first);
  }
  for (int id : moving) {
    auto found = nodes_.find(id);
    if (found != nodes_.end()) restyle(*found->second);
  }
  if (!moving.empty()) layout();
}

static void dressText(jsi::Runtime& rt, jsi::Object& props, std::unordered_set<std::string>& used) {
  auto read = [&](jsi::Object& object, const char* key) {
    auto value = object.getProperty(rt, key);
    return value.isString() ? value.asString(rt).utf8(rt) : std::string();
  };
  std::string transform = read(props, "textTransform");
  auto cased = [&](std::string text) {
    bool start = true;
    for (char& c : text) {
      unsigned char u = static_cast<unsigned char>(c);
      if (transform == "uppercase" || (transform == "capitalize" && start)) c = static_cast<char>(std::toupper(u));
      else if (transform == "lowercase") c = static_cast<char>(std::tolower(u));
      start = std::isspace(u) != 0;
    }
    return text;
  };
  auto rewrite = [&](jsi::Object& object) {
    auto text = object.getProperty(rt, "text");
    if (text.isString() && !transform.empty()) {
      object.setProperty(rt, "text", jsi::String::createFromUtf8(rt, cased(text.asString(rt).utf8(rt))));
    }
  };
  rewrite(props);
  used.insert("textTransform");
  auto runs = props.getProperty(rt, "runs");
  if (runs.isObject()) {
    auto list = runs.asObject(rt).asArray(rt);
    for (size_t i = 0; i < list.size(rt); i++) {
      auto run = list.getValueAtIndex(rt, i).asObject(rt);
      rewrite(run);
    }
    return;
  }
  std::string decoration = read(props, "textDecoration");
  if (decoration.empty()) decoration = read(props, "textDecorationLine");
  bool spaced = !props.getProperty(rt, "letterSpacing").isUndefined();
  if (decoration.empty() && read(props, "fontStyle").empty() && !spaced) return;
  jsi::Object run(rt);
  for (const char* key : {"text", "color", "fontSize", "fontWeight", "fontStyle", "letterSpacing"}) {
    auto value = props.getProperty(rt, key);
    if (!value.isUndefined()) run.setProperty(rt, key, value);
  }
  if (!decoration.empty()) run.setProperty(rt, "textDecorationLine", jsi::String::createFromUtf8(rt, decoration));
  used.insert({"textDecoration", "textDecorationLine", "letterSpacing", "fontStyle"});
  jsi::Array list(rt, 1);
  list.setValueAtIndex(rt, 0, run);
  props.setProperty(rt, "runs", list);
}

static void applyFilter(jsi::Runtime& rt, jsi::Object& props, const std::string& filter, std::vector<std::string>& invalid) {
  if (filter.empty() || filter == "none") return;
  auto names = props.getPropertyNames(rt);
  for (size_t i = 0; i < names.size(rt); i++) {
    std::string key = names.getValueAtIndex(rt, i).asString(rt).utf8(rt);
    if (key != "color" && (key.size() < 5 || key.compare(key.size() - 5, 5, "Color") != 0)) continue;
    auto value = props.getProperty(rt, key.c_str());
    if (!value.isString()) continue;
    std::string hex = value.asString(rt).utf8(rt);
    if (hex.size() != 9 || hex[0] != '#') continue;
    double channel[4];
    for (int k = 0; k < 4; k++) channel[k] = std::strtol(hex.substr(1 + k * 2, 2).c_str(), nullptr, 16) / 255.0;
    for (const auto& step : splitOutside(filter, ')')) {
      size_t open = step.find('(');
      if (open == std::string::npos) continue;
      std::string name = step.substr(0, open);
      name.erase(std::remove(name.begin(), name.end(), ' '), name.end());
      char* end = nullptr;
      double amount = std::strtod(step.c_str() + open + 1, &end);
      if (end == step.c_str() + open + 1) amount = 1;
      if (*end == '%') amount /= 100;
      if (name != "opacity" && name != "brightness" && name != "contrast" && name != "saturate" && name != "sepia" && name != "grayscale" && name != "invert" && name != "blur") invalid.push_back("filter " + name);
      if (name == "opacity") channel[3] *= amount;
      double grey = 0.2126 * channel[0] + 0.7152 * channel[1] + 0.0722 * channel[2];
      double r = channel[0], g = channel[1], b = channel[2];
      for (int k = 0; k < 3; k++) {
        if (name == "brightness") channel[k] *= amount;
        if (name == "contrast") channel[k] = (channel[k] - 0.5) * amount + 0.5;
        if (name == "saturate") channel[k] = grey + (channel[k] - grey) * amount;
        if (name == "grayscale") channel[k] += (grey - channel[k]) * amount;
        if (name == "invert") channel[k] += (1 - 2 * channel[k]) * amount;
      }
      if (name == "sepia") {
        double t = std::max(0.0, std::min(1.0, amount));
        double sr = std::min(1.0, 0.393 * r + 0.769 * g + 0.189 * b);
        double sg = std::min(1.0, 0.349 * r + 0.686 * g + 0.168 * b);
        double sb = std::min(1.0, 0.272 * r + 0.534 * g + 0.131 * b);
        channel[0] = r + (sr - r) * t;
        channel[1] = g + (sg - g) * t;
        channel[2] = b + (sb - b) * t;
      }
    }
    std::string out = "#";
    for (double part : channel) out += ssi::toHexByte(static_cast<int>(std::lround(std::max(0.0, std::min(1.0, part)) * 255)));
    props.setProperty(rt, key.c_str(), jsi::String::createFromUtf8(rt, out));
  }
}

void App::dressPseudo(Node& node, jsi::Runtime& rt, jsi::Object& props) {
  std::deque<ssi::ElementInfo> arena;
  const ssi::ElementInfo* info = buildLineage(node, arena);
  auto text = props.getProperty(rt, "text");
  if (!info || !text.isString()) return;
  ssi::Viewport vp = currentViewport();
  auto content = [&](ssi::PseudoElement which) {
    RcxHostSSI pseudoSsi;
    ssi::resolve(stylesheet_, *info, pseudoSsi, vp, which);
    auto& resolved = pseudoSsi.values;
    auto it = resolved.find("content");
    if (it == resolved.end()) return std::string();
    const std::string& raw = it->second.raw;
    if (raw.size() < 2 || (raw.front() != '"' && raw.front() != '\'')) return std::string();
    return raw.substr(1, raw.size() - 2);
  };
  std::string before = content(ssi::PseudoElement::Before);
  std::string after = content(ssi::PseudoElement::After);
  if (before.empty() && after.empty()) return;
  props.setProperty(rt, "text", jsi::String::createFromUtf8(rt, before + text.asString(rt).utf8(rt) + after));
  auto runs = props.getProperty(rt, "runs");
  if (!runs.isObject()) return;
  auto list = runs.asObject(rt).asArray(rt);
  if (!list.size(rt)) return;
  auto edge = [&](size_t index, const std::string& head, const std::string& tail) {
    auto run = list.getValueAtIndex(rt, index).asObject(rt);
    std::string value = run.getProperty(rt, "text").asString(rt).utf8(rt);
    run.setProperty(rt, "text", jsi::String::createFromUtf8(rt, head + value + tail));
  };
  edge(0, before, "");
  edge(list.size(rt) - 1, "", after);
}

static float evaluateLength(const std::string& raw, float base, float width, float height, float rootFontSize = 16.0f);

struct CalcParser {
  const std::string& expr;
  size_t pos = 0;
  float base;
  float width;
  float height;
  float rootFontSize;

  void skipSpaces() {
    while (pos < expr.size() && std::isspace(static_cast<unsigned char>(expr[pos]))) pos++;
  }

  float parseExpression() {
    float left = parseTerm();
    while (true) {
      skipSpaces();
      if (pos >= expr.size()) break;
      char op = expr[pos];
      if (op != '+' && op != '-') break;
      pos++;
      float right = parseTerm();
      left = op == '+' ? (left + right) : (left - right);
    }
    return left;
  }

  float parseTerm() {
    float left = parseFactor();
    while (true) {
      skipSpaces();
      if (pos >= expr.size()) break;
      char op = expr[pos];
      if (op != '*' && op != '/') break;
      pos++;
      float right = parseFactor();
      left = op == '*' ? (left * right) : (right != 0.0f ? left / right : 0.0f);
    }
    return left;
  }

  float parseFactor() {
    skipSpaces();
    if (pos >= expr.size()) return 0.0f;
    if (expr[pos] == '(') {
      pos++;
      float val = parseExpression();
      skipSpaces();
      if (pos < expr.size() && expr[pos] == ')') pos++;
      return val;
    }
    if (expr[pos] == '-' || expr[pos] == '+') {
      char sign = expr[pos++];
      float val = parseFactor();
      return sign == '-' ? -val : val;
    }
    size_t start = pos;
    while (pos < expr.size() && (std::isdigit(static_cast<unsigned char>(expr[pos])) || expr[pos] == '.')) pos++;
    if (pos == start) return 0.0f;
    float number = std::strtof(expr.substr(start, pos - start).c_str(), nullptr);
    size_t unitStart = pos;
    while (pos < expr.size() && (std::isalpha(static_cast<unsigned char>(expr[pos])) || expr[pos] == '%')) pos++;
    std::string unit = ssi::toLower(expr.substr(unitStart, pos - unitStart));
    if (unit == "%") return base * number / 100.0f;
    if (unit == "vw") return width * number / 100.0f;
    if (unit == "vh") return height * number / 100.0f;
    if (unit == "rem" || unit == "em") return number * rootFontSize;
    return number;
  }
};

static float evaluateLength(const std::string& raw, float base, float width, float height, float rootFontSize) {
  std::string value = ssi::trim(raw);
  size_t open = value.find('(');
  if (open != std::string::npos && value.back() == ')') {
    std::string name = ssi::toLower(ssi::trim(value.substr(0, open)));
    std::string inner = value.substr(open + 1, value.size() - open - 2);
    if (name == "calc") {
      CalcParser parser{inner, 0, base, width, height, rootFontSize};
      return parser.parseExpression();
    }
    std::vector<float> args;
    for (const auto& part : splitOutside(inner, ',')) args.push_back(evaluateLength(part, base, width, height, rootFontSize));
    if (args.empty()) return 0;
    if (name == "clamp" && args.size() == 3) return std::max(args[0], std::min(args[1], args[2]));
    if (name == "max") return *std::max_element(args.begin(), args.end());
    return *std::min_element(args.begin(), args.end());
  }
  char* end = nullptr;
  float number = std::strtof(value.c_str(), &end);
  std::string unit = ssi::toLower(end ? end : "");
  if (unit == "%") return base * number / 100.0f;
  if (unit == "vw") return width * number / 100.0f;
  if (unit == "vh") return height * number / 100.0f;
  if (unit == "rem" || unit == "em") return number * rootFontSize;
  return number;
}

bool App::adjust(Node& node) {
  bool changed = false;
  YGNodeRef n = node.yoga;
  float inner = YGNodeLayoutGetWidth(n) - YGNodeLayoutGetPadding(n, YGEdgeLeft) - YGNodeLayoutGetPadding(n, YGEdgeRight) - YGNodeLayoutGetBorder(n, YGEdgeLeft) - YGNodeLayoutGetBorder(n, YGEdgeRight);
  std::vector<float> widths;
  std::vector<float> shares;
  float rootPx = stylesheet_.rootFontSize > 0.0f ? stylesheet_.rootFontSize : 16.0f;
  for (const auto& track : splitOutside(node.columns, ' ')) {
    int repeat = 1;
    std::string body = track;
    if (track.rfind("repeat(", 0) == 0 && track.back() == ')') {
      size_t comma = track.find(',');
      if (comma == std::string::npos) continue;
      std::string countToken = ssi::toLower(ssi::trim(track.substr(7, comma - 7)));
      body = ssi::trim(track.substr(comma + 1, track.size() - comma - 2));
      if (countToken == "auto-fill" || countToken == "auto-fit") {
        std::string sample = body;
        if (sample.rfind("minmax(", 0) == 0 && sample.back() == ')') {
          auto mm = splitOutside(sample.substr(7, sample.size() - 8), ',');
          if (!mm.empty()) sample = ssi::trim(mm[0]);
        }
        float minCol = std::max(1.0f, evaluateLength(sample, inner, width_, height_, rootPx));
        repeat = std::max(1, static_cast<int>(std::floor((inner + node.gap) / (minCol + node.gap))));
      } else {
        repeat = std::max(1, std::atoi(countToken.c_str()));
      }
    }
    for (int i = 0; i < repeat; i++) {
      for (const auto& word : splitOutside(body, ' ')) {
        if (word.rfind("minmax(", 0) == 0 && word.back() == ')') {
          auto mm = splitOutside(word.substr(7, word.size() - 8), ',');
          if (mm.size() == 2) {
            std::string lo = ssi::trim(mm[0]);
            std::string hi = ssi::trim(mm[1]);
            char* end = nullptr;
            float hiNum = std::strtof(hi.c_str(), &end);
            bool hiShare = end && std::string(end) == "fr";
            if (hiShare) {
              shares.push_back(hiNum);
              widths.push_back(0);
            } else {
              shares.push_back(0);
              widths.push_back(std::max(evaluateLength(lo, inner, width_, height_, rootPx), evaluateLength(hi, inner, width_, height_, rootPx)));
            }
            continue;
          }
        }
        char* end = nullptr;
        float number = std::strtof(word.c_str(), &end);
        bool share = (end && std::string(end) == "fr") || word == "auto";
        shares.push_back(share ? (word == "auto" ? 1 : number) : 0);
        widths.push_back(share ? 0 : evaluateLength(word, inner, width_, height_, rootPx));
      }
    }
  }
  if (!widths.empty()) {
    float free = inner - node.gap * (widths.size() - 1);
    float total = 0;
    for (size_t i = 0; i < widths.size(); i++) {
      free -= widths[i];
      total += shares[i];
    }
    for (size_t i = 0; i < widths.size(); i++) {
      if (shares[i] > 0) widths[i] = std::max(0.0f, free * shares[i] / total - 0.01f);
    }
    for (size_t i = 0; i < node.children.size(); i++) {
      YGNodeStyleSetWidth(node.children[i]->yoga, widths[i % widths.size()]);
      changed = true;
    }
  }
  for (Node* child : node.children) {
    for (const auto& [key, raw] : child->sizes) {
      bool horizontal = key.find("idth") != std::string::npos;
      float base = horizontal ? inner : YGNodeLayoutGetHeight(n);
      float value = evaluateLength(raw, base, width_, height_, rootPx);
      if (key == "width") YGNodeStyleSetWidth(child->yoga, value);
      else if (key == "height") YGNodeStyleSetHeight(child->yoga, value);
      else if (key == "minWidth") YGNodeStyleSetMinWidth(child->yoga, value);
      else if (key == "minHeight") YGNodeStyleSetMinHeight(child->yoga, value);
      else if (key == "maxWidth") YGNodeStyleSetMaxWidth(child->yoga, value);
      else YGNodeStyleSetMaxHeight(child->yoga, value);
      changed = true;
    }
    changed = adjust(*child) || changed;
  }
  return changed;
}

void App::style(Node& node, jsi::Runtime& rt, jsi::Object& props) {
  YGNodeRef n = node.yoga;
  YGNodeRef blank = YGNodeNew();
  YGNodeCopyStyle(n, blank);
  YGNodeFree(blank);
  if (node.type == "scroll") YGNodeStyleSetOverflow(n, YGOverflowScroll);
  YGNodeStyleSetFlexDirection(n, YGFlexDirectionRow);
  node.flex = false;
  node.horizontal = false;
  node.grow = 0;
  node.shrink = 1;
  node.basis = -1;
  node.percentBasis = false;
  node.columns.clear();
  node.sizes.clear();
  node.gap = 0;
  node.order = 0;

  std::unordered_set<std::string> inlineKeys;
  auto names = props.getPropertyNames(rt);
  for (size_t i = 0; i < names.size(rt); i++) {
    inlineKeys.insert(names.getValueAtIndex(rt, i).asString(rt).utf8(rt));
  }

  node.classes.clear();
  if (inlineKeys.count("className")) {
    auto cn = props.getProperty(rt, "className");
    if (cn.isString()) node.classes = ssi::splitClassNames(cn.asString(rt).utf8(rt));
  }
  node.elementId.clear();
  if (inlineKeys.count("id")) {
    auto idVal = props.getProperty(rt, "id");
    if (idVal.isString()) node.elementId = idVal.asString(rt).utf8(rt);
  }
  std::unordered_set<std::string> styled;
  auto inlined = props.getProperty(rt, "styled");
  if (inlined.isObject()) {
    auto list = inlined.asObject(rt).asArray(rt);
    for (size_t i = 0; i < list.size(rt); i++) styled.insert(list.getValueAtIndex(rt, i).asString(rt).utf8(rt));
  }
  node.attributes.clear();
  node.containerName.clear();
  for (const auto& k : inlineKeys) {
    if (k == "className" || k == "style" || k == "styled" || k == "children" || k == "unhandled" ||
        k == "scrollEventStep" || k == "text" || k == "runs" || k == "html" || styled.count(k)) {
      continue;
    }
    auto val = props.getProperty(rt, k.c_str());
    if (k == "containerName" || k == "container-name") {
      if (val.isString()) node.containerName = val.asString(rt).utf8(rt);
      continue;
    }
    if (val.isString()) node.attributes[ssi::toLower(k)] = val.asString(rt).utf8(rt);
    else if (val.isBool()) node.attributes[ssi::toLower(k)] = val.getBool() ? "true" : "false";
    else if (val.isNumber()) node.attributes[ssi::toLower(k)] = std::to_string(val.asNumber());
  }
  if (inlineKeys.count("disabled")) {
    auto disVal = props.getProperty(rt, "disabled");
    if (disVal.isBool()) {
      if (disVal.getBool()) node.state |= ssi::StateDisabled;
      else node.state &= static_cast<uint8_t>(~ssi::StateDisabled);
    }
  }
  if (inlineKeys.count("checked")) {
    auto chkVal = props.getProperty(rt, "checked");
    if (chkVal.isBool()) {
      if (chkVal.getBool()) node.state |= ssi::StateChecked;
      else node.state &= static_cast<uint8_t>(~ssi::StateChecked);
    }
  }
  if (inlineKeys.count("horizontal")) {
    auto hVal = props.getProperty(rt, "horizontal");
    if (hVal.isBool()) node.horizontal = hVal.getBool();
  }

  std::vector<std::string> rest;
  std::unordered_set<std::string> used{"containerName", "containerType"};
  if (node.pseudo != ssi::PseudoElement::None) used.insert("content");
  std::deque<ssi::ElementInfo> lineageArena;
  const ssi::ElementInfo* reusableTargetInfo = nullptr;
  if (!stylesheet_.rules.empty()) {
    const ssi::ElementInfo* targetInfo = buildLineage(node.pseudo == ssi::PseudoElement::None || !node.parent ? node : *node.parent, lineageArena, stylesheet_.hasRelationalSelectors);
    if (node.pseudo == ssi::PseudoElement::None) reusableTargetInfo = targetInfo;

    ssi::Viewport vp = currentViewport();
    RcxHostSSI hostSsi;
    if (targetInfo) ssi::resolve(stylesheet_, *targetInfo, hostSsi, vp, node.pseudo);
    auto resolved = std::move(hostSsi.values);
    if (targetInfo) animate(node, resolved, vp, used);
    for (const auto& entry : resolved) styled.insert(entry.first);
    std::vector<std::string> applyOrder;
    std::unordered_set<std::string> seenKeys;
    applyOrder.reserve(resolved.size());
    for (const auto& k : hostSsi.order) {
      if (resolved.count(k) && seenKeys.insert(k).second) applyOrder.push_back(k);
    }
    for (const auto& [k, _] : resolved) {
      if (seenKeys.insert(k).second) applyOrder.push_back(k);
    }
    std::unordered_set<std::string> importantKeys;
    for (const auto& key : applyOrder) {
      const auto& val = resolved.at(key);
      if (inlineKeys.count(key) && !val.important) continue;
      if (val.important) importantKeys.insert(key);
      std::string word = val.isString() ? val.raw : "";
      float number = val.isNumber() ? val.number : 0;
      if (!declare(node, key, word, val.isNumber(), number) || key.rfind("border", 0) == 0) {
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
  auto text = [&](const char* key) {
    auto value = props.getProperty(rt, key);
    return value.isString() ? value.asString(rt).utf8(rt) : std::string();
  };
  if (text("display") == "grid") {
    used.insert({"display", "gridTemplateColumns"});
    node.flex = true;
    YGNodeStyleSetFlexWrap(n, YGWrapWrap);
    node.columns = text("gridTemplateColumns");
  }
  for (const char* key : {"width", "height", "minWidth", "minHeight", "maxWidth", "maxHeight"}) {
    std::string raw = text(key);
    if (raw.rfind("min(", 0) == 0 || raw.rfind("max(", 0) == 0 || raw.rfind("clamp(", 0) == 0 || raw.rfind("calc(", 0) == 0) {
      node.sizes[key] = raw;
      used.insert(key);
    }
  }
  auto individual = [&](const char* key) {
    auto value = props.getProperty(rt, key);
    std::string raw;
    if (value.isString()) raw = value.asString(rt).utf8(rt);
    else if (value.isNumber()) {
      std::ostringstream out;
      out << value.asNumber();
      raw = out.str();
    }
    if (raw.empty() || raw == "none") {
      used.insert(key);
      return std::string();
    }
    used.insert(key);
    std::string joined;
    std::istringstream words(raw);
    for (std::string word; words >> word;) joined += (joined.empty() ? "" : ", ") + word;
    return std::string(key) + "(" + joined + ") ";
  };
  std::string moves = individual("translate");
  moves += individual("rotate");
  moves += individual("scale");
  if (!moves.empty()) {
    std::string base = text("transform");
    if (base != "none") moves += base;
    props.setProperty(rt, "transform", jsi::String::createFromUtf8(rt, moves));
  }
  if (!text("WebkitBackdropFilter").empty() || !text("webkitBackdropFilter").empty()) {
    const char* prefixed = text("WebkitBackdropFilter").empty() ? "webkitBackdropFilter" : "WebkitBackdropFilter";
    if (text("backdropFilter").empty()) props.setProperty(rt, "backdropFilter", jsi::String::createFromUtf8(rt, text(prefixed)));
    used.insert(prefixed);
  }
  std::vector<std::string> invalid;
  applyFilter(rt, props, text("filter"), invalid);
  std::string clip = text("clipPath");
  if (clip.rfind("path(", 0) == 0) props.setProperty(rt, "clipPath", jsi::String::createFromUtf8(rt, normalizePathClip(clip)));
  if (!node.flex) {
    YGNodeStyleSetFlexDirection(n, node.type == "scroll" && node.horizontal ? YGFlexDirectionRow : YGFlexDirectionColumn);
    YGNodeStyleSetJustifyContent(n, YGJustifyFlexStart);
    YGNodeStyleSetAlignItems(n, YGAlignStretch);
    YGNodeStyleSetGap(n, YGGutterAll, 0);
    YGNodeStyleSetGap(n, YGGutterRow, 0);
    YGNodeStyleSetGap(n, YGGutterColumn, 0);
  }
  if (node.moving && !ticking_) {
    ticking_ = true;
    platform_.delay(false, -1, 16);
  }
  if (node.type == "text") {
    if (node.pseudo == ssi::PseudoElement::None) dressPseudo(node, rt, props);
    dressText(rt, props, used);
  }
  bool holdsText = node.type == "text" || node.type == "textbox";
  rest.erase(std::remove_if(rest.begin(), rest.end(), [&](const std::string& key) {
    if (!styled.count(key) || used.count(key) || key.rfind("--", 0) == 0) return true;
    std::string kebab;
    for (char c : key) {
      if (std::isupper(static_cast<unsigned char>(c))) kebab += '-';
      kebab += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return !holdsText && ssi::isInheritableProperty(kebab);
  }), rest.end());
  rest.insert(rest.end(), invalid.begin(), invalid.end());
  jsi::Array unhandled(rt, rest.size());
  for (size_t i = 0; i < rest.size(); i++) unhandled.setValueAtIndex(rt, i, jsi::String::createFromUtf8(rt, rest[i]));
  props.setProperty(rt, "unhandled", unhandled);
  if (node.type == "view" && node.id > 0 && hasPseudoRules_) dressBoxes(node, rt, reusableTargetInfo);
}

void App::dressBoxes(Node& host, jsi::Runtime& rt, const ssi::ElementInfo* existingInfo) {
  if (!hasPseudoRules_) return;
  std::deque<ssi::ElementInfo> arena;
  const ssi::ElementInfo* info = existingInfo ? existingInfo : buildLineage(host, arena);
  ssi::Viewport vp = currentViewport();
  for (auto which : {ssi::PseudoElement::Before, ssi::PseudoElement::After}) {
    bool first = which == ssi::PseudoElement::Before;
    int id = -2 * host.id - (first ? 0 : 1);
    std::string content;
    if (info) {
      RcxHostSSI pseudoSsi;
    ssi::resolve(stylesheet_, *info, pseudoSsi, vp, which);
    auto& resolved = pseudoSsi.values;
      auto it = resolved.find("content");
      if (it != resolved.end()) content = it->second.raw;
    }
    bool shown = content.size() >= 2 && (content.front() == '"' || content.front() == '\'');
    std::string value = shown ? content.substr(1, content.size() - 2) : std::string();
    std::string type = value.empty() ? "view" : "text";
    auto found = nodes_.find(id);
    if (found != nodes_.end() && (!shown || found->second->type != type)) destroy(*found->second);
    if (!shown) continue;
    if (!nodes_.count(id)) {
      create(id, type);
      Node& made = *nodes_.at(id);
      made.pseudo = which;
      made.parent = &host;
      int index = first ? 0 : static_cast<int>(host.children.size());
      host.children.insert(host.children.begin() + index, &made);
      YGNodeInsertChild(host.yoga, made.yoga, index);
      platform_.insert(host.id, id, index);
    }
    Node& box = *nodes_.at(id);
    auto json = rt.global().getPropertyAsObject(rt, "JSON");
    auto stringify = json.getPropertyAsFunction(rt, "stringify");
    jsi::Object props(rt);
    if (!value.empty()) props.setProperty(rt, "text", jsi::String::createFromUtf8(rt, value));
    box.props = stringify.call(rt, props).asString(rt).utf8(rt);
    style(box, rt, props);
    platform_.update(id, stringify.call(rt, props).asString(rt).utf8(rt));
    if (YGNodeHasMeasureFunc(box.yoga)) YGNodeMarkDirty(box.yoga);
  }
}

void App::settle(Node& node) {
  bool isScroll = (node.type == "scroll");
  std::vector<Node*> ordered = node.children;
  std::stable_sort(ordered.begin(), ordered.end(), [](const Node* a, const Node* b) { return a->order < b->order; });
  bool moved = false;
  for (size_t i = 0; i < ordered.size(); i++) {
    if (YGNodeGetChild(node.yoga, i) != ordered[i]->yoga) moved = true;
  }
  if (moved) {
    YGNodeRemoveAllChildren(node.yoga);
    for (size_t i = 0; i < ordered.size(); i++) YGNodeInsertChild(node.yoga, ordered[i]->yoga, i);
  }
  for (Node* child : node.children) {
    YGNodeRef n = child->yoga;
    YGNodeStyleSetFlexGrow(n, !isScroll && node.flex ? child->grow : 0);
    YGNodeStyleSetFlexShrink(n, !isScroll && node.flex ? child->shrink : 0);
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
  if (adjust(*nodes_.at(0))) YGNodeCalculateLayout(root, width_, height_, YGDirectionLTR);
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
    float fx = YGNodeLayoutGetLeft(node.yoga);
    float fy = YGNodeLayoutGetTop(node.yoga);
    float fw = YGNodeLayoutGetWidth(node.yoga);
    float fh = YGNodeLayoutGetHeight(node.yoga);
    if (!node.hasFrame || node.lastX != fx || node.lastY != fy || node.lastW != fw || node.lastH != fh ||
        node.lastContentW != contentWidth || node.lastContentH != contentHeight) {
      node.hasFrame = true;
      node.lastX = fx;
      node.lastY = fy;
      node.lastW = fw;
      node.lastH = fh;
      node.lastContentW = contentWidth;
      node.lastContentH = contentHeight;
      platform_.frame(node.id, fx, fy, fw, fh, contentWidth, contentHeight);
    }
  }
  for (Node* child : node.children) place(*child);
}

}
