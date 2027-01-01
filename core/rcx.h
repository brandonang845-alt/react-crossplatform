#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include <jsi/jsi.h>
#include <yoga/Yoga.h>
#include "ssi.hpp"
#include <unordered_set>

namespace rcx {

struct Value {
  enum class Kind { Null, Bool, Number, String, Array, Object, Buffer };
  Kind kind = Kind::Null;
  bool boolValue = false;
  double numberValue = 0;
  int bufferId = 0;
  std::string stringValue;
  std::vector<Value> arrayValue;
  std::map<std::string, Value> objectValue;

  static Value null() { return Value{}; }
  static Value fromBool(bool v) { Value out; out.kind = Kind::Bool; out.boolValue = v; return out; }
  static Value fromNumber(double v) { Value out; out.kind = Kind::Number; out.numberValue = v; return out; }
  static Value fromString(std::string v) { Value out; out.kind = Kind::String; out.stringValue = std::move(v); return out; }
  static Value fromArray(std::vector<Value> v) { Value out; out.kind = Kind::Array; out.arrayValue = std::move(v); return out; }
  static Value fromObject(std::map<std::string, Value> v) { Value out; out.kind = Kind::Object; out.objectValue = std::move(v); return out; }
  static Value fromBuffer(int id) { Value out; out.kind = Kind::Buffer; out.bufferId = id; return out; }
};

struct Size {
  float width;
  float height;
};

struct Platform {
  virtual ~Platform() = default;
  virtual void postMain(std::function<void()> task) = 0;
  virtual void postBackground(std::function<void()> task) = 0;
  virtual void delay(bool background, int timer, double ms) = 0;
  virtual void create(int id, const std::string& type) = 0;
  virtual void update(int id, const std::string& props) = 0;
  virtual void insert(int parent, int child, int index) = 0;
  virtual void remove(int id) = 0;
  virtual void frame(int id, float x, float y, float width, float height, float contentWidth, float contentHeight) = 0;
  virtual Size measure(int id, float maxWidth) = 0;
  virtual void log(const std::string& message) = 0;
  virtual std::string invoke(bool background, int call, const std::string& module, const std::string& method, const std::string& args) = 0;
  virtual bool hasDirectInvoke() const { return false; }
  virtual Value invokeDirect(bool , int , const std::string& , const std::string& , const std::vector<Value>& ) { return Value::null(); }
  virtual void releaseRef(bool background, const std::string& module, const std::string& id) {
    invoke(background, 0, module, "$release", "[\"" + id + "\"]");
  }
  virtual Value callRef(bool , const std::string& , const std::string& , const std::string& , const std::vector<Value>& ) { return Value::null(); }
  virtual bool fetchStylesheet(const std::string& , std::string& ) { return false; }
  virtual void registerFont(const std::string& , const std::string& , const std::string& , const std::string& ) {}
};

class SharedBuffer : public facebook::jsi::MutableBuffer {
 public:
  explicit SharedBuffer(size_t size);
  size_t size() const override;
  uint8_t* data() override;
  void retain();
  int release();

 private:
  std::vector<uint8_t> bytes_;
  std::atomic<int> refs_{1};
};

class App;

class DirectBinding : public facebook::jsi::HostObject {
 public:
  DirectBinding(App& app, Platform& platform, bool background);
  facebook::jsi::Value get(facebook::jsi::Runtime& rt, const facebook::jsi::PropNameID& name) override;
  std::vector<facebook::jsi::PropNameID> getPropertyNames(facebook::jsi::Runtime& rt) override;

 private:
  App& app_;
  Platform& platform_;
  bool background_;
};

class NativeObject : public facebook::jsi::HostObject, public std::enable_shared_from_this<NativeObject> {
 public:
  NativeObject(Platform& platform, bool background, std::string module, std::string id, std::vector<std::string> methods);
  ~NativeObject() override;
  void release();
  facebook::jsi::Value get(facebook::jsi::Runtime& rt, const facebook::jsi::PropNameID& name) override;
  void set(facebook::jsi::Runtime& rt, const facebook::jsi::PropNameID& name, const facebook::jsi::Value& value) override;
  std::vector<facebook::jsi::PropNameID> getPropertyNames(facebook::jsi::Runtime& rt) override;

 private:
  Platform& platform_;
  bool background_;
  std::string module_;
  std::string id_;
  std::vector<std::string> methods_;
  std::atomic<bool> released_{false};
};

struct Node {
  int id;
  std::string type;
  std::string props;
  Platform* platform;
  YGNodeRef yoga;
  Node* parent = nullptr;
  std::vector<Node*> children;
  std::string elementId;
  std::vector<std::string> classes;
  std::unordered_map<std::string, std::string> attributes;
  std::string containerName;
  uint8_t state = ssi::StateNone;
  ssi::PseudoElement pseudo = ssi::PseudoElement::None;
  bool flex = false;
  bool horizontal = false;
  bool hasFrame = false;
  float lastX = 0;
  float lastY = 0;
  float lastW = 0;
  float lastH = 0;
  float lastContentW = 0;
  float lastContentH = 0;
  float grow = 0;
  float shrink = 1;
  float basis = -1;
  bool percentBasis = false;
  int order = 0;
  std::string animation;
  double animationStart = 0;
  bool moving = false;
  std::string columns;
  float gap = 0;
  std::unordered_map<std::string, std::string> sizes;
  std::unordered_map<std::string, ssi::CssValue> goals;
  std::unordered_map<std::string, ssi::CssValue> shown;
  struct Tween {
    ssi::CssValue from;
    double start;
  };
  std::unordered_map<std::string, Tween> tweens;
};

class App {
 public:
  explicit App(Platform& platform);
  ~App();
  void start(std::string mainCode, std::string backgroundCode, float width, float height);
  void resize(float width, float height);
  void loadStylesheet(const std::string& css);
  void setDarkMode(bool dark);
  void setViewportPrefs(bool prefersReducedMotion, bool canHover, bool finePointer, float fontScale);
  void setNodeState(int id, uint8_t state);
  void event(int id, std::string name, std::string json);
  void fire(bool background, int timer);
  void reply(bool background, int call, const std::string& replies);
  int createBuffer(size_t size);
  uint8_t* bufferData(int id);
  size_t bufferSize(int id);
  void retainBuffer(int id);
  void releaseBuffer(int id);
  std::shared_ptr<SharedBuffer> getBuffer(int id);

 private:
  void install(facebook::jsi::Runtime& runtime, bool background);
  void evaluate(facebook::jsi::Runtime& runtime, const std::string& code, const char* name);
  void call(bool background, const char* name, const std::function<void(facebook::jsi::Runtime&, facebook::jsi::Function&)>& invoke);
  void apply(const std::string& json, bool background);
  void create(int id, const std::string& type);
  void style(Node& node, facebook::jsi::Runtime& runtime, facebook::jsi::Object& props);
  void restyle(Node& node);
  void animate(Node& node, std::unordered_map<std::string, ssi::CssValue>& resolved, const ssi::Viewport& vp, std::unordered_set<std::string>& used);
  void tick();
  bool adjust(Node& node);
  void dressBoxes(Node& host, facebook::jsi::Runtime& runtime, const ssi::ElementInfo* info = nullptr);
  void dressPseudo(Node& node, facebook::jsi::Runtime& runtime, facebook::jsi::Object& props);
  bool ticking_ = false;
  void restyleSubtree(Node& node);
  void restyleAll();
  void detach(Node& child);
  void destroy(Node& node);
  void layout();
  void settle(Node& node);
  void place(Node& node);

  Platform& platform_;
  std::unique_ptr<facebook::jsi::Runtime> main_;
  std::unique_ptr<facebook::jsi::Runtime> background_;
  std::map<int, std::unique_ptr<Node>> nodes_;
  std::set<int> seen_;
  std::mutex bufferMutex_;
  std::map<int, std::shared_ptr<SharedBuffer>> buffers_;
  int nextBuffer_ = 1;
  bool handedOver_ = false;
  float width_ = 0;
  float height_ = 0;
  bool darkMode_ = false;
  bool prefersReducedMotion_ = false;
  bool canHover_ = false;
  bool finePointer_ = false;
  float fontScale_ = 1.0f;
  ssi::Viewport currentViewport() const;
  ssi::Stylesheet stylesheet_;
  std::vector<std::pair<size_t, size_t>> activeSelectors_;
  bool hasPseudoRules_ = false;
};

}
