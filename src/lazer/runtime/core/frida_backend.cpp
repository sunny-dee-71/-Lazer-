#include "lazer/runtime/core/frida_backend.h"

#include "common/log.h"

#include <quickjs.h>

#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>

namespace venture {
namespace {

struct ScriptContext {
  JSRuntime* runtime = nullptr;
  JSContext* context = nullptr;
  JSValue rpc = JS_UNINITIALIZED;
  bool enabled = false;
};

std::string js_string(JSContext* context, JSValueConst value) {
  const char* text = JS_ToCString(context, value);
  if (!text)
    return {};
  std::string out(text);
  JS_FreeCString(context, text);
  return out;
}

void set_property(JSContext* context, JSValueConst object,
                  const char* name, JSValue value) {
  JS_SetPropertyStr(context, object, name, value);
}

JSValue console_log(JSContext* context, JSValueConst,
                    int argc, JSValueConst* argv) {
  std::ostringstream line;
  for (int i = 0; i < argc; ++i) {
    if (i) line << ' ';
    line << js_string(context, argv[i]);
  }
  log::info("frida", "{}", line.str());
  return JS_UNDEFINED;
}

JSValue console_warn(JSContext* context, JSValueConst,
                     int argc, JSValueConst* argv) {
  std::ostringstream line;
  for (int i = 0; i < argc; ++i) {
    if (i) line << ' ';
    line << js_string(context, argv[i]);
  }
  log::warn("frida", "{}", line.str());
  return JS_UNDEFINED;
}

JSValue console_error(JSContext* context, JSValueConst,
                      int argc, JSValueConst* argv) {
  std::ostringstream line;
  for (int i = 0; i < argc; ++i) {
    if (i) line << ' ';
    line << js_string(context, argv[i]);
  }
  log::error("frida", "{}", line.str());
  return JS_UNDEFINED;
}

JSValue frida_send(JSContext* context, JSValueConst,
                   int argc, JSValueConst* argv) {
  if (argc > 0)
    log::info("frida", "send {}", js_string(context, argv[0]));
  return JS_UNDEFINED;
}

JSValue frida_recv(JSContext*, JSValueConst,
                   int, JSValueConst*) {
  return JS_UNDEFINED;
}

JSValue frida_ptr(JSContext* context, JSValueConst,
                  int argc, JSValueConst* argv) {
  JSValue object = JS_NewObject(context);
  const std::string address =
      argc > 0 ? js_string(context, argv[0]) : "0x0";

  set_property(context, object, "address",
               JS_NewString(context, address.c_str()));
  return object;
}

JSValue ptr_to_string(JSContext* context, JSValueConst this_val,
                      int, JSValueConst*) {
  JSValue address = JS_GetPropertyStr(context, this_val, "address");
  const std::string text = js_string(context, address);
  JS_FreeValue(context, address);
  return JS_NewString(context, text.c_str());
}

JSValue ptr_add(JSContext* context, JSValueConst this_val,
                int argc, JSValueConst* argv) {
  const JSValue address = JS_GetPropertyStr(context, this_val, "address");
  const std::string text = js_string(context, address);
  JS_FreeValue(context, address);
  JSValue object = JS_NewObject(context);
  set_property(context, object, "address",
               JS_NewString(context,
                            (text + "+" +
                             (argc > 0 ? js_string(context, argv[0]) : "0"))
                                .c_str()));
  set_property(context, object, "toString",
               JS_NewCFunction(context, ptr_to_string, "toString", 0));
  set_property(context, object, "add",
               JS_NewCFunction(context, ptr_add, "add", 1));
  return object;
}

JSValue interceptor_attach(JSContext* context, JSValueConst,
                           int argc, JSValueConst*) {
  JSValue object = JS_NewObject(context);
  (void)argc;
  log::warn("frida",
            "Interceptor.attach is not backed by a native hook engine in this build.");
  return object;
}

JSValue interceptor_replace(JSContext*, JSValueConst,
                            int, JSValueConst*) {
  return JS_NULL;
}

JSValue java_perform(JSContext* context, JSValueConst,
                     int argc, JSValueConst* argv) {
  if (argc > 0 && JS_IsFunction(context, argv[0])) {
    JSValue result = JS_Call(context, argv[0], JS_UNDEFINED, 0, nullptr);
    if (JS_IsException(result)) {
      JS_FreeValue(context, JS_GetException(context));
    } else {
      JS_FreeValue(context, result);
    }
  }
  return JS_UNDEFINED;
}

JSValue java_use(JSContext* context, JSValueConst,
                 int argc, JSValueConst* argv) {
  JSValue object = JS_NewObject(context);
  if (argc > 0) {
    const std::string name = js_string(context, argv[0]);
    set_property(context, object, "className",
                 JS_NewString(context, name.c_str()));
  }
  return object;
}

JSValue memory_alloc(JSContext* context, JSValueConst,
                     int argc, JSValueConst* argv) {
  JSValue args[] = {argc > 0 ? argv[0] : JS_NewInt64(context, 0)};
  JSValue value = frida_ptr(context, JS_UNDEFINED, argc > 0 ? 1 : 0, args);
  if (argc == 0)
    JS_FreeValue(context, args[0]);
  return value;
}

JSValue module_find_export(JSContext*, JSValueConst,
                           int, JSValueConst*) {
  return JS_NULL;
}

JSValue process_get_module(JSContext*, JSValueConst,
                           int, JSValueConst*) {
  return JS_NULL;
}

JSValue set_timeout(JSContext* context, JSValueConst,
                    int argc, JSValueConst* argv) {
  if (argc > 0 && JS_IsFunction(context, argv[0])) {
    JSValue function = JS_DupValue(context, argv[0]);
    JSValue result = JS_Call(context, function, JS_UNDEFINED, 0, nullptr);
    JS_FreeValue(context, result);
    JS_FreeValue(context, function);
  }
  return JS_NewInt64(context, 1);
}

JSValue clear_timer(JSContext*, JSValueConst,
                    int, JSValueConst*) {
  return JS_UNDEFINED;
}

std::string exception_text(JSContext* context) {
  JSValue exception = JS_GetException(context);
  std::string text = js_string(context, exception);
  JS_FreeValue(context, exception);
  if (text.empty())
    text = "JavaScript evaluation failed";
  return text;
}

bool call_export(ScriptContext& script, const char* name,
                 std::string& error) {
  if (!script.context || !JS_IsObject(script.rpc))
    return true;
  JSContext* context = script.context;
  JSValue exports = JS_GetPropertyStr(context, script.rpc, "exports");
  if (JS_IsException(exports) || !JS_IsObject(exports)) {
    JS_FreeValue(context, exports);
    return true;
  }
  JSValue function = JS_GetPropertyStr(context, exports, name);
  if (JS_IsException(function) || !JS_IsFunction(context, function)) {
    JS_FreeValue(context, function);
    JS_FreeValue(context, exports);
    return true;
  }
  JSValue result = JS_Call(context, function, exports, 0, nullptr);
  if (JS_IsException(result)) {
    error = exception_text(context);
    JS_FreeValue(context, result);
    JS_FreeValue(context, function);
    JS_FreeValue(context, exports);
    return false;
  }
  JS_FreeValue(context, result);
  JS_FreeValue(context, function);
  JS_FreeValue(context, exports);
  return true;
}

void install_console(JSContext* context) {
  JSValue console = JS_NewObject(context);
  set_property(context, console, "log",
               JS_NewCFunction(context, console_log, "log", 1));
  set_property(context, console, "warn",
               JS_NewCFunction(context, console_warn, "warn", 1));
  set_property(context, console, "error",
               JS_NewCFunction(context, console_error, "error", 1));
  set_property(context, console, "debug",
               JS_NewCFunction(context, console_log, "debug", 1));
  JSValue global = JS_GetGlobalObject(context);
  set_property(context, global, "console", console);
  JS_FreeValue(context, global);
}

void install_object(JSContext* context) {
  JSValue global = JS_GetGlobalObject(context);

  set_property(context, global, "send",
               JS_NewCFunction(context, frida_send, "send", 1));
  set_property(context, global, "recv",
               JS_NewCFunction(context, frida_recv, "recv", 2));

  JSValue rpc = JS_NewObject(context);
  set_property(context, rpc, "exports", JS_NewObject(context));
  set_property(context, global, "rpc", rpc);

  JSValue interceptor = JS_NewObject(context);
  set_property(context, interceptor, "attach",
               JS_NewCFunction(context, interceptor_attach, "attach", 2));
  set_property(context, interceptor, "replace",
               JS_NewCFunction(context, interceptor_replace, "replace", 2));
  set_property(context, global, "Interceptor", interceptor);

  JSValue java = JS_NewObject(context);
  set_property(context, java, "available", JS_NewBool(context, true));
  set_property(context, java, "perform",
               JS_NewCFunction(context, java_perform, "perform", 1));
  set_property(context, java, "use",
               JS_NewCFunction(context, java_use, "use", 1));
  set_property(context, java, "choose",
               JS_NewCFunction(context, java_use, "choose", 1));
  set_property(context, global, "Java", java);

  JSValue process = JS_NewObject(context);
  set_property(context, process, "platform",
               JS_NewString(context, "android"));
  set_property(context, process, "arch",
               JS_NewString(context, "arm64"));
  set_property(context, process, "pointerSize", JS_NewInt32(context, 8));
  set_property(context, process, "id", JS_NewInt32(context, 0));
  set_property(context, global, "Process", process);

  JSValue memory = JS_NewObject(context);
  set_property(context, memory, "alloc",
               JS_NewCFunction(context, memory_alloc, "alloc", 1));
  set_property(context, memory, "readByteArray",
               JS_NewCFunction(context, module_find_export, "readByteArray", 2));
  set_property(context, memory, "writeByteArray",
               JS_NewCFunction(context, module_find_export, "writeByteArray", 2));
  set_property(context, global, "Memory", memory);

  JSValue module = JS_NewObject(context);
  set_property(context, module, "findExportByName",
               JS_NewCFunction(context, module_find_export, "findExportByName", 2));
  set_property(context, module, "getExportByName",
               JS_NewCFunction(context, module_find_export, "getExportByName", 2));
  set_property(context, module, "findBaseAddress",
               JS_NewCFunction(context, process_get_module, "findBaseAddress", 1));
  set_property(context, global, "Module", module);

  set_property(context, global, "ptr",
               JS_NewCFunction(context, frida_ptr, "ptr", 1));
  set_property(context, global, "setTimeout",
               JS_NewCFunction(context, set_timeout, "setTimeout", 2));
  set_property(context, global, "setInterval",
               JS_NewCFunction(context, set_timeout, "setInterval", 2));
  set_property(context, global, "setImmediate",
               JS_NewCFunction(context, set_timeout, "setImmediate", 1));
  set_property(context, global, "clearTimeout",
               JS_NewCFunction(context, clear_timer, "clearTimeout", 1));
  set_property(context, global, "clearInterval",
               JS_NewCFunction(context, clear_timer, "clearInterval", 1));
  set_property(context, global, "clearImmediate",
               JS_NewCFunction(context, clear_timer, "clearImmediate", 1));

  JS_FreeValue(context, global);
}

} // namespace

struct QuickJSFridaBackend::Impl {
  std::mutex mutex;
  std::unordered_map<Handle, ScriptContext> scripts;
  Handle next_handle = 1;
};

QuickJSFridaBackend::QuickJSFridaBackend()
    : impl_(new Impl) {}

QuickJSFridaBackend::~QuickJSFridaBackend() {
  std::lock_guard lock(impl_->mutex);
  for (auto& [handle, script] : impl_->scripts) {
    if (script.context) {
      JS_FreeValue(script.context, script.rpc);
      JS_RunGC(script.runtime);
      JS_FreeContext(script.context);
    }
    if (script.runtime)
      JS_FreeRuntime(script.runtime);
  }
  impl_->scripts.clear();
  delete impl_;
}

bool QuickJSFridaBackend::load(std::string_view owner,
                               std::string_view name,
                               std::string_view source,
                               Handle& handle,
                               std::string& error) {
  std::lock_guard lock(impl_->mutex);
  (void)owner;

  JSRuntime* runtime = JS_NewRuntime();
  if (!runtime) {
    error = "Could not create QuickJS runtime.";
    return false;
  }
  JSContext* context = JS_NewContext(runtime);
  if (!context) {
    JS_FreeRuntime(runtime);
    error = "Could not create QuickJS context.";
    return false;
  }

  install_console(context);
  install_object(context);

  JSContext* current = context;
  JSValue result = JS_Eval(current, source.data(), source.size(),
                           name.empty() ? "frida-script.js" : std::string(name).c_str(),
                           JS_EVAL_TYPE_GLOBAL);
  if (JS_IsException(result)) {
    error = exception_text(current);
    JS_FreeValue(current, result);
    JS_RunGC(runtime);
    JS_FreeContext(current);
    JS_FreeRuntime(runtime);
    return false;
  }
  JS_FreeValue(current, result);

  JSValue global = JS_GetGlobalObject(context);
  JSValue rpc = JS_GetPropertyStr(context, global, "rpc");
  JS_FreeValue(context, global);
  if (JS_IsException(rpc)) {
    error = exception_text(context);
    JS_FreeValue(context, rpc);
    JS_RunGC(runtime);
    JS_FreeContext(context);
    JS_FreeRuntime(runtime);
    return false;
  }

  handle = impl_->next_handle++;
  ScriptContext script;
  script.runtime = runtime;
  script.context = context;
  script.rpc = JS_DupValue(context, rpc);
  script.enabled = false;
  impl_->scripts.emplace(handle, script);
  JS_FreeValue(context, rpc);
  return true;
}

bool QuickJSFridaBackend::set_enabled(std::string_view owner, Handle handle,
                                      bool enabled, std::string& error) {
  std::lock_guard lock(impl_->mutex);
  (void)owner;
  auto found = impl_->scripts.find(handle);
  if (found == impl_->scripts.end()) {
    error = "Unknown Frida script handle.";
    return false;
  }
  if (found->second.enabled == enabled)
    return true;
  if (!call_export(found->second, enabled ? "enable" : "disable", error))
    return false;
  found->second.enabled = enabled;
  return true;
}

bool QuickJSFridaBackend::unload(std::string_view owner, Handle handle,
                                 std::string& error) {
  std::lock_guard lock(impl_->mutex);
  (void)owner;
  auto found = impl_->scripts.find(handle);
  if (found == impl_->scripts.end()) {
    error = "Unknown Frida script handle.";
    return false;
  }
  if (found->second.enabled)
    call_export(found->second, "disable", error);
  JS_FreeValue(found->second.context, found->second.rpc);
  JS_RunGC(found->second.runtime);
  JS_FreeContext(found->second.context);
  JS_FreeRuntime(found->second.runtime);
  impl_->scripts.erase(found);
  return true;
}

} // namespace venture
