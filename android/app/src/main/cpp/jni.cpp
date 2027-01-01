#include <jni.h>
#include <android/log.h>
#include "rcx.h"

static JavaVM* vm;

static JNIEnv* env() {
  JNIEnv* e = nullptr;
  vm->GetEnv(reinterpret_cast<void**>(&e), JNI_VERSION_1_6);
  return e;
}

static std::string utf8(JNIEnv* e, jbyteArray bytes) {
  std::string out(e->GetArrayLength(bytes), 0);
  e->GetByteArrayRegion(bytes, 0, out.size(), reinterpret_cast<jbyte*>(out.data()));
  return out;
}

static jobject toJava(JNIEnv* e, const rcx::Value& value) {
  switch (value.kind) {
    case rcx::Value::Kind::Null:
      return nullptr;
    case rcx::Value::Kind::Bool: {
      jclass cls = e->FindClass("java/lang/Boolean");
      jmethodID ctor = e->GetStaticMethodID(cls, "valueOf", "(Z)Ljava/lang/Boolean;");
      jobject out = e->CallStaticObjectMethod(cls, ctor, static_cast<jboolean>(value.boolValue));
      e->DeleteLocalRef(cls);
      return out;
    }
    case rcx::Value::Kind::Number: {
      jclass cls = e->FindClass("java/lang/Double");
      jmethodID ctor = e->GetStaticMethodID(cls, "valueOf", "(D)Ljava/lang/Double;");
      jobject out = e->CallStaticObjectMethod(cls, ctor, static_cast<jdouble>(value.numberValue));
      e->DeleteLocalRef(cls);
      return out;
    }
    case rcx::Value::Kind::String:
      return e->NewStringUTF(value.stringValue.c_str());
    case rcx::Value::Kind::Array: {
      jclass objClass = e->FindClass("java/lang/Object");
      jobjectArray arr = e->NewObjectArray(static_cast<jsize>(value.arrayValue.size()), objClass, nullptr);
      for (size_t i = 0; i < value.arrayValue.size(); i++) {
        jobject elem = toJava(e, value.arrayValue[i]);
        e->SetObjectArrayElement(arr, static_cast<jsize>(i), elem);
        if (elem) e->DeleteLocalRef(elem);
      }
      e->DeleteLocalRef(objClass);
      return arr;
    }
    case rcx::Value::Kind::Object: {
      jclass mapClass = e->FindClass("java/util/HashMap");
      jmethodID ctor = e->GetMethodID(mapClass, "<init>", "()V");
      jmethodID put = e->GetMethodID(mapClass, "put", "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
      jobject map = e->NewObject(mapClass, ctor);
      for (const auto& entry : value.objectValue) {
        jstring k = e->NewStringUTF(entry.first.c_str());
        jobject v = toJava(e, entry.second);
        jobject prev = e->CallObjectMethod(map, put, k, v);
        if (prev) e->DeleteLocalRef(prev);
        if (v) e->DeleteLocalRef(v);
        e->DeleteLocalRef(k);
      }
      e->DeleteLocalRef(mapClass);
      return map;
    }
    case rcx::Value::Kind::Buffer: {
      jclass mapClass = e->FindClass("java/util/HashMap");
      jmethodID ctor = e->GetMethodID(mapClass, "<init>", "()V");
      jmethodID put = e->GetMethodID(mapClass, "put", "(Ljava/lang/Object;Ljava/lang/Object;)Ljava/lang/Object;");
      jclass intClass = e->FindClass("java/lang/Integer");
      jmethodID intValueOf = e->GetStaticMethodID(intClass, "valueOf", "(I)Ljava/lang/Integer;");
      jobject map = e->NewObject(mapClass, ctor);
      jstring typeKey = e->NewStringUTF("__rcxType");
      jstring typeVal = e->NewStringUTF("sharedBuffer");
      jstring idKey = e->NewStringUTF("id");
      jobject idVal = e->CallStaticObjectMethod(intClass, intValueOf, static_cast<jint>(value.bufferId));
      jobject prev1 = e->CallObjectMethod(map, put, typeKey, typeVal);
      jobject prev2 = e->CallObjectMethod(map, put, idKey, idVal);
      if (prev1) e->DeleteLocalRef(prev1);
      if (prev2) e->DeleteLocalRef(prev2);
      e->DeleteLocalRef(idVal);
      e->DeleteLocalRef(idKey);
      e->DeleteLocalRef(typeVal);
      e->DeleteLocalRef(typeKey);
      e->DeleteLocalRef(intClass);
      e->DeleteLocalRef(mapClass);
      return map;
    }
  }
  return nullptr;
}

static rcx::Value fromJava(JNIEnv* e, jobject value) {
  if (!value) return rcx::Value::null();
  jclass boolClass = e->FindClass("java/lang/Boolean");
  if (e->IsInstanceOf(value, boolClass)) {
    jmethodID fn = e->GetMethodID(boolClass, "booleanValue", "()Z");
    bool out = e->CallBooleanMethod(value, fn);
    e->DeleteLocalRef(boolClass);
    return rcx::Value::fromBool(out);
  }
  e->DeleteLocalRef(boolClass);

  jclass numClass = e->FindClass("java/lang/Number");
  if (e->IsInstanceOf(value, numClass)) {
    jmethodID fn = e->GetMethodID(numClass, "doubleValue", "()D");
    double out = e->CallDoubleMethod(value, fn);
    e->DeleteLocalRef(numClass);
    return rcx::Value::fromNumber(out);
  }
  e->DeleteLocalRef(numClass);

  jclass strClass = e->FindClass("java/lang/String");
  if (e->IsInstanceOf(value, strClass)) {
    const char* chars = e->GetStringUTFChars(static_cast<jstring>(value), nullptr);
    std::string out(chars ? chars : "");
    if (chars) e->ReleaseStringUTFChars(static_cast<jstring>(value), chars);
    e->DeleteLocalRef(strClass);
    return rcx::Value::fromString(std::move(out));
  }
  e->DeleteLocalRef(strClass);

  jclass arrClass = e->FindClass("[Ljava/lang/Object;");
  if (e->IsInstanceOf(value, arrClass)) {
    auto arr = static_cast<jobjectArray>(value);
    jsize len = e->GetArrayLength(arr);
    std::vector<rcx::Value> items;
    items.reserve(len);
    for (jsize i = 0; i < len; i++) {
      jobject elem = e->GetObjectArrayElement(arr, i);
      items.push_back(fromJava(e, elem));
      if (elem) e->DeleteLocalRef(elem);
    }
    e->DeleteLocalRef(arrClass);
    return rcx::Value::fromArray(std::move(items));
  }
  e->DeleteLocalRef(arrClass);

  jclass mapClass = e->FindClass("java/util/Map");
  if (e->IsInstanceOf(value, mapClass)) {
    jmethodID entrySetFn = e->GetMethodID(mapClass, "entrySet", "()Ljava/util/Set;");
    jobject entrySet = e->CallObjectMethod(value, entrySetFn);
    jclass setClass = e->FindClass("java/util/Set");
    jmethodID iterFn = e->GetMethodID(setClass, "iterator", "()Ljava/util/Iterator;");
    jobject iter = e->CallObjectMethod(entrySet, iterFn);
    jclass iterClass = e->FindClass("java/util/Iterator");
    jmethodID hasNextFn = e->GetMethodID(iterClass, "hasNext", "()Z");
    jmethodID nextFn = e->GetMethodID(iterClass, "next", "()Ljava/lang/Object;");
    jclass entryClass = e->FindClass("java/util/Map$Entry");
    jmethodID getKeyFn = e->GetMethodID(entryClass, "getKey", "()Ljava/lang/Object;");
    jmethodID getValFn = e->GetMethodID(entryClass, "getValue", "()Ljava/lang/Object;");
    std::map<std::string, rcx::Value> out;
    while (e->CallBooleanMethod(iter, hasNextFn)) {
      jobject entry = e->CallObjectMethod(iter, nextFn);
      jobject keyObj = e->CallObjectMethod(entry, getKeyFn);
      jobject valObj = e->CallObjectMethod(entry, getValFn);
      if (keyObj) {
        const char* chars = e->GetStringUTFChars(static_cast<jstring>(keyObj), nullptr);
        std::string key(chars ? chars : "");
        if (chars) e->ReleaseStringUTFChars(static_cast<jstring>(keyObj), chars);
        out.emplace(std::move(key), fromJava(e, valObj));
        e->DeleteLocalRef(keyObj);
      }
      if (valObj) e->DeleteLocalRef(valObj);
      e->DeleteLocalRef(entry);
    }
    e->DeleteLocalRef(entryClass);
    e->DeleteLocalRef(iterClass);
    e->DeleteLocalRef(iter);
    e->DeleteLocalRef(setClass);
    e->DeleteLocalRef(entrySet);
    e->DeleteLocalRef(mapClass);
    return rcx::Value::fromObject(std::move(out));
  }
  e->DeleteLocalRef(mapClass);

  return rcx::Value::null();
}

struct Android : rcx::Platform {
  jobject host = nullptr;
  jmethodID midPost = nullptr;
  jmethodID midDelay = nullptr;
  jmethodID midCreate = nullptr;
  jmethodID midUpdate = nullptr;
  jmethodID midInsert = nullptr;
  jmethodID midRemove = nullptr;
  jmethodID midFrame = nullptr;
  jmethodID midMeasure = nullptr;
  std::unique_ptr<rcx::App> app;

  void initMethods(JNIEnv* e) {
    jclass type = e->GetObjectClass(host);
    midPost = e->GetMethodID(type, "post", "(ZJ)V");
    midDelay = e->GetMethodID(type, "delay", "(ZID)V");
    midCreate = e->GetMethodID(type, "create", "(I[B)V");
    midUpdate = e->GetMethodID(type, "update", "(I[B)V");
    midInsert = e->GetMethodID(type, "insert", "(III)V");
    midRemove = e->GetMethodID(type, "remove", "(I)V");
    midFrame = e->GetMethodID(type, "frame", "(IFFFFFF)V");
    midMeasure = e->GetMethodID(type, "measure", "(IF)[F");
    e->DeleteLocalRef(type);
  }
  jmethodID method(const char* name, const char* signature) {
    JNIEnv* e = env();
    jclass type = e->GetObjectClass(host);
    jmethodID id = e->GetMethodID(type, name, signature);
    e->DeleteLocalRef(type);
    return id;
  }
  jbyteArray bytes(const std::string& s) {
    jbyteArray out = env()->NewByteArray(s.size());
    env()->SetByteArrayRegion(out, 0, s.size(), reinterpret_cast<const jbyte*>(s.data()));
    return out;
  }
  void post(bool background, std::function<void()> task) {
    auto* boxed = new std::function<void()>(std::move(task));
    env()->CallVoidMethod(host, midPost, background, reinterpret_cast<jlong>(boxed));
  }
  void text(jmethodID mid, int id, const std::string& value) {
    jbyteArray data = bytes(value);
    env()->CallVoidMethod(host, mid, id, data);
    env()->DeleteLocalRef(data);
  }

  void postMain(std::function<void()> task) override { post(false, std::move(task)); }
  void postBackground(std::function<void()> task) override { post(true, std::move(task)); }
  void delay(bool background, int timer, double ms) override { env()->CallVoidMethod(host, midDelay, background, timer, ms); }
  void create(int id, const std::string& type) override { text(midCreate, id, type); }
  void update(int id, const std::string& props) override { text(midUpdate, id, props); }
  void insert(int parent, int child, int index) override { env()->CallVoidMethod(host, midInsert, parent, child, index); }
  void remove(int id) override { env()->CallVoidMethod(host, midRemove, id); }
  void frame(int id, float x, float y, float w, float h, float contentWidth, float contentHeight) override {
    env()->CallVoidMethod(host, midFrame, id, x, y, w, h, contentWidth, contentHeight);
  }
  rcx::Size measure(int id, float maxWidth) override {
    auto result = static_cast<jfloatArray>(env()->CallObjectMethod(host, midMeasure, id, maxWidth));
    float size[2];
    env()->GetFloatArrayRegion(result, 0, 2, size);
    env()->DeleteLocalRef(result);
    return {size[0], size[1]};
  }
  std::string invoke(bool background, int call, const std::string& module, const std::string& name, const std::string& args) override {
    JNIEnv* e = env();
    jbyteArray moduleBytes = bytes(module);
    jbyteArray nameBytes = bytes(name);
    jbyteArray argsBytes = bytes(args);
    auto result = static_cast<jbyteArray>(e->CallObjectMethod(host, method("invoke", "(ZI[B[B[B)[B"), static_cast<jboolean>(background), call, moduleBytes, nameBytes, argsBytes));
    std::string out = utf8(e, result);
    e->DeleteLocalRef(moduleBytes);
    e->DeleteLocalRef(nameBytes);
    e->DeleteLocalRef(argsBytes);
    e->DeleteLocalRef(result);
    return out;
  }
  void releaseRef(bool, const std::string& module, const std::string& id) override {
    JNIEnv* e = env();
    jstring modStr = e->NewStringUTF(module.c_str());
    jstring idStr = e->NewStringUTF(id.c_str());
    e->CallVoidMethod(host, method("releaseRef", "(Ljava/lang/String;Ljava/lang/String;)V"), modStr, idStr);
    e->DeleteLocalRef(idStr);
    e->DeleteLocalRef(modStr);
  }
  rcx::Value callRef(bool, const std::string& module, const std::string& id, const std::string& name, const std::vector<rcx::Value>& args) override {
    JNIEnv* e = env();
    jstring modStr = e->NewStringUTF(module.c_str());
    jstring idStr = e->NewStringUTF(id.c_str());
    jstring nameStr = e->NewStringUTF(name.c_str());
    jclass objClass = e->FindClass("java/lang/Object");
    jobjectArray arr = e->NewObjectArray(static_cast<jsize>(args.size()), objClass, nullptr);
    for (size_t i = 0; i < args.size(); i++) {
      jobject elem = toJava(e, args[i]);
      e->SetObjectArrayElement(arr, static_cast<jsize>(i), elem);
      if (elem) e->DeleteLocalRef(elem);
    }
    jobject result = e->CallObjectMethod(host, method("callRef", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[Ljava/lang/Object;)Ljava/lang/Object;"), modStr, idStr, nameStr, arr);
    rcx::Value out = fromJava(e, result);
    if (result) e->DeleteLocalRef(result);
    e->DeleteLocalRef(arr);
    e->DeleteLocalRef(objClass);
    e->DeleteLocalRef(nameStr);
    e->DeleteLocalRef(idStr);
    e->DeleteLocalRef(modStr);
    return out;
  }
  bool fetchStylesheet(const std::string& url, std::string& outCss) override {
    JNIEnv* e = env();
    jstring urlStr = e->NewStringUTF(url.c_str());
    auto result = static_cast<jbyteArray>(e->CallObjectMethod(host, method("fetchStylesheet", "(Ljava/lang/String;)[B"), urlStr));
    e->DeleteLocalRef(urlStr);
    if (!result) return false;
    outCss = utf8(e, result);
    e->DeleteLocalRef(result);
    return true;
  }
  void registerFont(const std::string& family, const std::string& src, const std::string& weight, const std::string& style) override {
    JNIEnv* e = env();
    jstring famStr = e->NewStringUTF(family.c_str());
    jstring srcStr = e->NewStringUTF(src.c_str());
    jstring wStr = e->NewStringUTF(weight.c_str());
    jstring sStr = e->NewStringUTF(style.c_str());
    e->CallVoidMethod(
        host,
        method("registerFont", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V"),
        famStr, srcStr, wStr, sStr);
    e->DeleteLocalRef(sStr);
    e->DeleteLocalRef(wStr);
    e->DeleteLocalRef(srcStr);
    e->DeleteLocalRef(famStr);
  }
  void log(const std::string& message) override { __android_log_print(ANDROID_LOG_INFO, "rcx", "%s", message.c_str()); }
};

extern "C" {

JNIEXPORT jint JNI_OnLoad(JavaVM* machine, void*) {
  vm = machine;
  return JNI_VERSION_1_6;
}

JNIEXPORT jlong JNICALL Java_dev_rcx_Host_nativeStart(JNIEnv* e, jobject self, jbyteArray main, jbyteArray background, jfloat w, jfloat h) {
  auto* android = new Android();
  android->host = e->NewGlobalRef(self);
  android->initMethods(e);
  android->app = std::make_unique<rcx::App>(*android);
  android->app->start(utf8(e, main), utf8(e, background), w, h);
  return reinterpret_cast<jlong>(android);
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeLoadStyles(JNIEnv* e, jobject, jlong handle, jbyteArray css) {
  reinterpret_cast<Android*>(handle)->app->loadStylesheet(utf8(e, css));
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeSetDarkMode(JNIEnv*, jobject, jlong handle, jboolean dark) {
  reinterpret_cast<Android*>(handle)->app->setDarkMode(dark == JNI_TRUE);
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeSetViewportPrefs(
    JNIEnv*, jobject, jlong handle, jboolean reducedMotion, jboolean canHover, jboolean finePointer, jfloat fontScale) {
  reinterpret_cast<Android*>(handle)->app->setViewportPrefs(
      reducedMotion == JNI_TRUE, canHover == JNI_TRUE, finePointer == JNI_TRUE, static_cast<float>(fontScale));
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeSetNodeState(JNIEnv*, jobject, jlong handle, jint id, jint state) {
  reinterpret_cast<Android*>(handle)->app->setNodeState(static_cast<int>(id), static_cast<uint8_t>(state));
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeRun(JNIEnv*, jobject, jlong task) {
  auto* boxed = reinterpret_cast<std::function<void()>*>(task);
  (*boxed)();
  delete boxed;
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeFire(JNIEnv*, jobject, jlong handle, jboolean background, jint timer) {
  reinterpret_cast<Android*>(handle)->app->fire(background, timer);
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeReply(JNIEnv* e, jobject, jlong handle, jboolean background, jint call, jbyteArray replies) {
  reinterpret_cast<Android*>(handle)->app->reply(background, call, utf8(e, replies));
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeEvent(JNIEnv* e, jobject, jlong handle, jint id, jbyteArray name, jbyteArray json) {
  reinterpret_cast<Android*>(handle)->app->event(id, utf8(e, name), utf8(e, json));
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeResize(JNIEnv*, jobject, jlong handle, jfloat w, jfloat h) {
  reinterpret_cast<Android*>(handle)->app->resize(w, h);
}

JNIEXPORT jint JNICALL Java_dev_rcx_Host_nativeCreateBuffer(JNIEnv*, jobject, jlong handle, jint size) {
  return reinterpret_cast<Android*>(handle)->app->createBuffer(static_cast<size_t>(size > 0 ? size : 0));
}

JNIEXPORT jobject JNICALL Java_dev_rcx_Host_nativeBuffer(JNIEnv* e, jobject, jlong handle, jint id) {
  auto* app = reinterpret_cast<Android*>(handle)->app.get();
  uint8_t* data = app->bufferData(id);
  size_t size = app->bufferSize(id);
  if (!data) return nullptr;
  return e->NewDirectByteBuffer(data, static_cast<jlong>(size));
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeRetainBuffer(JNIEnv*, jobject, jlong handle, jint id) {
  reinterpret_cast<Android*>(handle)->app->retainBuffer(id);
}

JNIEXPORT void JNICALL Java_dev_rcx_Host_nativeReleaseBuffer(JNIEnv*, jobject, jlong handle, jint id) {
  reinterpret_cast<Android*>(handle)->app->releaseBuffer(id);
}

}
