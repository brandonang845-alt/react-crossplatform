#import "RCXBridge.h"
#include "rcx.h"

namespace {

static id toObjC(const rcx::Value& value) {
  switch (value.kind) {
    case rcx::Value::Kind::Null:
      return [NSNull null];
    case rcx::Value::Kind::Bool:
      return @(value.boolValue);
    case rcx::Value::Kind::Number:
      return @(value.numberValue);
    case rcx::Value::Kind::String:
      return [NSString stringWithUTF8String:value.stringValue.c_str()];
    case rcx::Value::Kind::Array: {
      NSMutableArray* arr = [NSMutableArray arrayWithCapacity:value.arrayValue.size()];
      for (const auto& item : value.arrayValue) [arr addObject:toObjC(item)];
      return arr;
    }
    case rcx::Value::Kind::Object: {
      NSMutableDictionary* dict = [NSMutableDictionary dictionaryWithCapacity:value.objectValue.size()];
      for (const auto& entry : value.objectValue) {
        dict[[NSString stringWithUTF8String:entry.first.c_str()]] = toObjC(entry.second);
      }
      return dict;
    }
    case rcx::Value::Kind::Buffer:
      return @{@"__rcxType": @"sharedBuffer", @"id": @(value.bufferId)};
  }
  return [NSNull null];
}

static rcx::Value fromObjC(id value) {
  if (!value || value == [NSNull null]) return rcx::Value::null();
  if ([value isKindOfClass:[NSNumber class]]) {
    NSNumber* num = (NSNumber*)value;
    if (CFGetTypeID((__bridge CFTypeRef)num) == CFBooleanGetTypeID()) {
      return rcx::Value::fromBool(num.boolValue);
    }
    return rcx::Value::fromNumber(num.doubleValue);
  }
  if ([value isKindOfClass:[NSString class]]) {
    return rcx::Value::fromString(((NSString*)value).UTF8String);
  }
  if ([value isKindOfClass:[NSArray class]]) {
    NSArray* arr = (NSArray*)value;
    std::vector<rcx::Value> items;
    items.reserve(arr.count);
    for (id item in arr) items.push_back(fromObjC(item));
    return rcx::Value::fromArray(std::move(items));
  }
  if ([value isKindOfClass:[NSDictionary class]]) {
    NSDictionary* dict = (NSDictionary*)value;
    std::map<std::string, rcx::Value> map;
    for (id key in dict) {
      if (![key isKindOfClass:[NSString class]]) continue;
      map.emplace(((NSString*)key).UTF8String, fromObjC(dict[key]));
    }
    return rcx::Value::fromObject(std::move(map));
  }
  return rcx::Value::null();
}

struct IOS : rcx::Platform {
  __weak id<RCXViews> views;
  rcx::App* app = nullptr;
  dispatch_queue_t background = dispatch_queue_create("rcx.background", DISPATCH_QUEUE_SERIAL);

  static NSString* ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()]; }
  void run(dispatch_queue_t queue, std::function<void()> task) {
    dispatch_async(queue, ^{ task(); });
  }
  void postMain(std::function<void()> task) override { run(dispatch_get_main_queue(), std::move(task)); }
  void postBackground(std::function<void()> task) override { run(background, std::move(task)); }
  void delay(bool onBackground, int timer, double ms) override {
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(ms * NSEC_PER_MSEC)), onBackground ? background : dispatch_get_main_queue(), ^{
      app->fire(onBackground, timer);
    });
  }
  void create(int ident, const std::string& type) override { [views create:ident type:ns(type)]; }
  void update(int ident, const std::string& props) override { [views update:ident props:ns(props)]; }
  void insert(int parent, int child, int index) override { [views insert:parent child:child index:index]; }
  void remove(int ident) override { [views remove:ident]; }
  void frame(int ident, float x, float y, float w, float h, float contentWidth, float contentHeight) override {
    [views frame:ident rect:CGRectMake(x, y, w, h) contentSize:CGSizeMake(contentWidth, contentHeight)];
  }
  rcx::Size measure(int ident, float maxWidth) override {
    CGSize size = [views measure:ident maxWidth:maxWidth];
    return {static_cast<float>(size.width), static_cast<float>(size.height)};
  }
  std::string invoke(bool onBackground, int call, const std::string& module, const std::string& method, const std::string& args) override {
    NSString* result = [views invoke:onBackground call:call module:ns(module) method:ns(method) args:ns(args)];
    return result ? result.UTF8String : "[]";
  }
  void releaseRef(bool onBackground, const std::string& module, const std::string& ident) override {
    [views releaseRef:onBackground module:ns(module) refId:ns(ident)];
  }
  rcx::Value callRef(bool onBackground, const std::string& module, const std::string& ident, const std::string& method, const std::vector<rcx::Value>& args) override {
    NSMutableArray* list = [NSMutableArray arrayWithCapacity:args.size()];
    for (const auto& arg : args) [list addObject:toObjC(arg)];
    id result = [views callRef:onBackground module:ns(module) refId:ns(ident) method:ns(method) args:list];
    return fromObjC(result);
  }
  bool fetchStylesheet(const std::string& url, std::string& outCss) override {
    NSString* result = [views fetchStylesheet:ns(url)];
    if (!result) return false;
    outCss = result.UTF8String;
    return true;
  }
  void registerFont(const std::string& family, const std::string& src, const std::string& weight, const std::string& style) override {
    [views registerFont:ns(family) src:ns(src) weight:ns(weight) style:ns(style)];
  }
  void log(const std::string& message) override { NSLog(@"rcx: %@", ns(message)); }
};

}

@implementation RCXBridge {
  IOS* _platform;
}

- (instancetype)initWithViews:(id<RCXViews>)views {
  if ((self = [super init])) {
    _platform = new IOS();
    _platform->views = views;
    _platform->app = new rcx::App(*_platform);
  }
  return self;
}

- (void)start:(NSString *)main background:(NSString *)background size:(CGSize)size {
  _platform->app->start(main.UTF8String, background.UTF8String, size.width, size.height);
}

- (void)loadStylesheet:(NSString *)css {
  _platform->app->loadStylesheet(css.UTF8String);
}

- (void)setDarkMode:(BOOL)dark {
  _platform->app->setDarkMode(dark);
}

- (void)setViewportPrefs:(BOOL)reducedMotion canHover:(BOOL)canHover finePointer:(BOOL)finePointer fontScale:(float)fontScale {
  _platform->app->setViewportPrefs(reducedMotion, canHover, finePointer, fontScale);
}

- (void)setNodeState:(int)ident state:(uint8_t)state {
  _platform->app->setNodeState(ident, state);
}

- (void)resize:(CGSize)size {
  _platform->app->resize(size.width, size.height);
}

- (void)reply:(BOOL)background call:(int)call replies:(NSString *)replies {
  IOS* platform = _platform;
  std::string payload = replies.UTF8String;
  auto task = [platform, background, call, payload] { platform->app->reply(background, call, payload); };
  if (background) platform->postBackground(task);
  else platform->postMain(task);
}

- (void)event:(int)ident name:(NSString *)name json:(NSString *)json {
  _platform->app->event(ident, name.UTF8String, json.UTF8String);
}

- (int)createBuffer:(NSUInteger)size {
  return _platform->app->createBuffer(static_cast<size_t>(size));
}

- (nullable NSData *)bufferData:(int)ident {
  uint8_t* data = _platform->app->bufferData(ident);
  size_t size = _platform->app->bufferSize(ident);
  if (!data) return nil;
  return [NSData dataWithBytesNoCopy:data length:size freeWhenDone:NO];
}

- (nullable NSMutableData *)mutableBufferData:(int)ident {
  uint8_t* data = _platform->app->bufferData(ident);
  size_t size = _platform->app->bufferSize(ident);
  if (!data) return nil;
  return [NSMutableData dataWithBytesNoCopy:data length:size freeWhenDone:NO];
}

- (void)retainBuffer:(int)ident {
  _platform->app->retainBuffer(ident);
}

- (void)releaseBuffer:(int)ident {
  _platform->app->releaseBuffer(ident);
}

@end
