#include "lazer/runtime/core/mod_loader.h"

#include "common/library/library.h"
#include "common/log.h"
#include "lazer/common/mod_api.h"
#include "lazer/common/mods.h"
#include "lazer/runtime/core/guest_api.h"
#include "common/paths.h"
#include "common/saves_migration.h"
#include "core/process.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <stop_token>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace venture {
namespace {
struct RuntimeMod {
  lazer::mods::Manifest manifest;
  fs::path file;
  Json saved;
  std::vector<LazerModuleV2> modules;
  std::vector<std::string> registered_modules;
  LazerHostApiV2 api{};
  lazer::GuestApi guest_api;
#ifdef _WIN32
  HMODULE handle{};
#endif
};

std::vector<std::unique_ptr<RuntimeMod>>& loaded_mods() {
  static std::vector<std::unique_ptr<RuntimeMod>> loaded;
  return loaded;
}

std::jthread& settings_watcher() {
  static std::jthread watcher;
  return watcher;
}

const Json& mod_state(const library::Settings& settings, std::string_view package,
                      std::string_view id) {
  static const Json empty;
  const auto game = settings.game_mods.find(std::string(package));
  if (game == settings.game_mods.end()) return empty;
  return field(game->second, id);
}

bool enabled(const Json& state, bool fallback = false) {
  const auto& value = field(state, "enabled");
  return value.is_boolean() ? value.get<bool>() : fallback;
}

bool module_enabled(const Json& state, std::string_view id) {
  return enabled(field(field(state, "modules"), id), true);
}

const lazer::mods::Module* find_module(const RuntimeMod& runtime, std::string_view id) {
  const auto found = std::ranges::find_if(
      runtime.manifest.modules,
      [&](const auto& module) { return module.id == id; });
  return found == runtime.manifest.modules.end() ? nullptr : &*found;
}

const lazer::mods::Setting* find_setting(const lazer::mods::Module& module,
                                  std::string_view id) {
  const auto found = std::ranges::find_if(
      module.settings, [&](const auto& setting) { return setting.id == id; });
  return found == module.settings.end() ? nullptr : &*found;
}

Json setting_values(const RuntimeMod& runtime, const lazer::mods::Module& module) {
  const auto& values = field(field(runtime.saved, "modules"), module.id);
  return lazer::mods::module_values(module, values);
}

int register_module(void* context, const LazerModuleV2* module) {
  constexpr std::size_t module_base_size =
      offsetof(LazerModuleV2, shader_targets);
  if (!context || !module || module->struct_size < module_base_size ||
      (module->struct_size > module_base_size &&
       module->struct_size < sizeof(LazerModuleV2)) ||
      !module->module_id || (!module->on_enable && !module->on_disable) ||
      (module->setting_count && !module->setting_ids) ||
      (module->setting_count && !module->on_setting_changed))
    return 1;
  auto& runtime = *static_cast<RuntimeMod*>(context);
  const bool has_target_fields = module->struct_size >= sizeof(LazerModuleV2);
  const std::uint32_t shader_target_count =
      has_target_fields ? module->shader_target_count : 0;
  const char* const* shader_targets =
      has_target_fields ? module->shader_targets : nullptr;
  const auto* declared = find_module(runtime, module->module_id);
  if (!declared ||
      std::ranges::find(runtime.registered_modules, module->module_id) !=
          runtime.registered_modules.end())
    return 2;
  if (shader_target_count > 64 ||
      (shader_target_count && !shader_targets))
    return 4;
  std::vector<std::string_view> setting_ids;
  setting_ids.reserve(module->setting_count);
  for (std::uint32_t i = 0; i < module->setting_count; ++i) {
    if (!module->setting_ids[i] ||
        !find_setting(*declared, module->setting_ids[i]) ||
        std::ranges::find(setting_ids, module->setting_ids[i]) !=
            setting_ids.end())
      return 3;
    setting_ids.emplace_back(module->setting_ids[i]);
  }
  std::vector<std::string_view> target_names;
  target_names.reserve(shader_target_count);
  for (std::uint32_t i = 0; i < shader_target_count; ++i) {
    if (!shader_targets[i] ||
        std::ranges::find(target_names, shader_targets[i]) !=
            target_names.end())
      return 4;
    target_names.emplace_back(shader_targets[i]);
  }
  for (const auto target : target_names)
    if (!lazer::mods::declare_shader_target(target)) return 4;

  runtime.registered_modules.emplace_back(module->module_id);
  runtime.modules.push_back(*module);
  return 0;
}

std::string shader_owner(const RuntimeMod& runtime, std::string_view module_id) {
  return runtime.manifest.id + "." + std::string(module_id);
}

int add_esp_shader(void* context, const char* module_id,
                   const char* shader_name) {
  if (!context || !module_id || !shader_name)
    return 1;
  auto& runtime = *static_cast<RuntimeMod*>(context);
  if (std::ranges::find(runtime.registered_modules, module_id) ==
      runtime.registered_modules.end())
    return 2;
  if (!lazer::mods::register_shader_override(shader_owner(runtime, module_id),
                                      shader_name, true, 1.0f))
    return 3;
  log::info("mod", "{} registered always-visible shader rule '{}' in module '{}'.",
            runtime.manifest.name, shader_name, module_id);
  return 0;
}

int remove_esp_shader(void* context, const char* module_id,
                      const char* shader_name) {
  if (!context || !module_id || !shader_name) return 1;
  auto& runtime = *static_cast<RuntimeMod*>(context);
  if (std::ranges::find(runtime.registered_modules, module_id) ==
      runtime.registered_modules.end())
    return 2;
  lazer::mods::remove_shader_override(shader_owner(runtime, module_id), shader_name);
  log::info("mod", "{} removed shader rule '{}' in module '{}'.",
            runtime.manifest.name, shader_name, module_id);
  return 0;
}

void mod_log(void*, std::uint32_t level, const char* message) {
  if (!message) return;
  const std::string text(message, std::min<std::size_t>(std::strlen(message), 1024));
  if (level >= 3)
    log::error("mod", "{}", text);
  else if (level == 2)
    log::warn("mod", "{}", text);
  else
    log::info("mod", "{}", text);
}

int read_guest_bytes(void* context, std::uint64_t address, std::uint8_t* out,
                     std::size_t size) {
  if (!context || !out) return 1;
  try {
    return static_cast<RuntimeMod*>(context)->guest_api.read_bytes(address, out, size)
               ? 0
               : 2;
  } catch (const std::exception& error) {
    log::error("mod", "Guest memory read failed: {}", error.what());
    return 3;
  } catch (...) {
    log::error("mod", "Guest memory read failed with an unknown error.");
    return 3;
  }
}

int write_guest_bytes(void* context, std::uint64_t address,
                      const std::uint8_t* data, std::size_t size) {
  if (!context || !data) return 1;
  try {
    return static_cast<RuntimeMod*>(context)->guest_api.write_bytes(address, data, size)
               ? 0
               : 2;
  } catch (const std::exception& error) {
    log::error("mod", "Guest memory write failed: {}", error.what());
    return 3;
  } catch (...) {
    log::error("mod", "Guest memory write failed with an unknown error.");
    return 3;
  }
}

std::uint64_t scan_guest_pattern(void* context, std::uint64_t address,
                                 std::size_t size, const char* pattern) {
  if (!context || !pattern) return 0;
  try {
    return static_cast<RuntimeMod*>(context)->guest_api.pattern_scan(
        address, size, pattern);
  } catch (const std::exception& error) {
    log::error("mod", "Guest pattern scan failed: {}", error.what());
    return 0;
  } catch (...) {
    log::error("mod", "Guest pattern scan failed with an unknown error.");
    return 0;
  }
}

std::uint64_t guest_module_base(void* context, const char* name) {
  if (!context || !name) return 0;
  try {
    return static_cast<RuntimeMod*>(context)->guest_api.module_base(name);
  } catch (const std::exception& error) {
    log::error("mod", "Module lookup failed: {}", error.what());
    return 0;
  } catch (...) {
    log::error("mod", "Module lookup failed with an unknown error.");
    return 0;
  }
}

std::uint64_t guest_module_size(void* context, const char* name) {
  if (!context || !name) return 0;
  try {
    return static_cast<RuntimeMod*>(context)->guest_api.module_size(name);
  } catch (const std::exception& error) {
    log::error("mod", "Module size lookup failed: {}", error.what());
    return 0;
  } catch (...) {
    log::error("mod", "Module size lookup failed with an unknown error.");
    return 0;
  }
}

std::uint64_t allocate_guest_memory(void* context, std::size_t size) {
  if (!context) return 0;
  try {
    return static_cast<RuntimeMod*>(context)->guest_api.allocate(size);
  } catch (const std::exception& error) {
    log::error("mod", "Guest allocation failed: {}", error.what());
    return 0;
  } catch (...) {
    log::error("mod", "Guest allocation failed with an unknown error.");
    return 0;
  }
}

int free_guest_memory(void* context, std::uint64_t address) {
  if (!context || !address) return 1;
  try {
    return static_cast<RuntimeMod*>(context)->guest_api.free(address) ? 0 : 2;
  } catch (const std::exception& error) {
    log::error("mod", "Guest free failed: {}", error.what());
    return 3;
  } catch (...) {
    log::error("mod", "Guest free failed with an unknown error.");
    return 3;
  }
}

int call_guest_function(void* context, std::uint64_t function,
                        const std::uint64_t* args, std::size_t arg_count,
                        std::uint64_t* result) {
  if (!context || !result || (arg_count && !args) || arg_count > 8) return 1;
  try {
    const auto arguments = std::span(args, arg_count);
    return static_cast<RuntimeMod*>(context)->guest_api.call(function, arguments,
                                                             result)
               ? 0
               : 2;
  } catch (const std::exception& error) {
    log::error("mod", "Guest function call failed: {}", error.what());
    return 3;
  } catch (...) {
    log::error("mod", "Guest function call failed with an unknown error.");
    return 3;
  }
}

void setting_changed(const LazerModuleV2& registered,
                     const lazer::mods::Module& declared, std::string_view id,
                     const Json& state) {
  if (!registered.on_setting_changed) return;
  const auto* setting = find_setting(declared, id);
  if (!setting) return;
  const Json values =
      lazer::mods::module_values(declared,
                          field(field(state, "modules"), declared.id));
  const Json& value = values.at(setting->id);
  LazerSettingValueV2 changed{};
  if (setting->type == lazer::mods::SettingType::dropdown ||
      setting->type == lazer::mods::SettingType::keybind) {
    changed.type = LAZER_SETTING_STRING;
    changed.string_value = value.get_ref<const std::string&>().c_str();
  } else if (setting->type == lazer::mods::SettingType::toggle) {
    changed.type = LAZER_SETTING_NUMBER;
    changed.number_value = value.get<bool>() ? 1.0 : 0.0;
  } else {
    changed.type = LAZER_SETTING_NUMBER;
    changed.number_value = value.get<double>();
  }
  registered.on_setting_changed(registered.user_data, setting->id.c_str(),
                               &changed);
  log::info("mod", "Applied setting '{}' for module '{}'.", setting->id,
            registered.module_id);
}

void notify_settings(const LazerModuleV2& registered,
                     const lazer::mods::Module& declared, const Json& state) {
  for (std::uint32_t i = 0; i < registered.setting_count; ++i)
    setting_changed(registered, declared, registered.setting_ids[i], state);
}

void enable_module(RuntimeMod& runtime, const LazerModuleV2& registered,
                   const Json& state) {
  const auto* declared = find_module(runtime, registered.module_id);
  if (!declared) return;
  if (registered.on_enable) registered.on_enable(registered.user_data);
  notify_settings(registered, *declared, state);
  log::info("mod", "Enabled module '{}' in {}.", registered.module_id,
            runtime.manifest.name);
}

void disable_module(RuntimeMod& runtime, const LazerModuleV2& registered) {
  if (registered.on_disable) registered.on_disable(registered.user_data);
  lazer::mods::remove_shader_overrides(shader_owner(runtime, registered.module_id));
  log::info("mod", "Disabled module '{}' in {}.", registered.module_id,
            runtime.manifest.name);
}

void update_module_settings(RuntimeMod& runtime, const Json& next) {
  for (const auto& registered : runtime.modules) {
    const auto* declared = find_module(runtime, registered.module_id);
    if (!declared) continue;
    const bool was_enabled = module_enabled(runtime.saved, registered.module_id);
    const bool is_enabled = module_enabled(next, registered.module_id);
    if (was_enabled && !is_enabled) {
      disable_module(runtime, registered);
    } else if (!was_enabled && is_enabled) {
      enable_module(runtime, registered, next);
    } else if (is_enabled && registered.on_setting_changed) {
      const Json before = setting_values(runtime, *declared);
      const Json after = lazer::mods::module_values(
          *declared, field(field(next, "modules"), declared->id));
      for (std::uint32_t i = 0; i < registered.setting_count; ++i) {
        const auto id = std::string_view(registered.setting_ids[i]);
        const auto* setting = find_setting(*declared, id);
        if (setting && before.at(setting->id) != after.at(setting->id))
          setting_changed(registered, *declared, id, next);
      }
    }
  }
  runtime.saved = next;
}

void watch_settings(std::stop_token stop, fs::path data,
                    std::promise<void> started) {
  const auto file = data / "settings.json";
  std::string last_contents;
  bool have_snapshot = false;
  std::string last_read_error;
  std::string last_parse_error;
  try {
    last_contents = paths::read(file);
    have_snapshot = true;
  } catch (const std::exception& e) {
    last_read_error = e.what();
    log::warn("mod", "Could not read live mod settings yet: {}",
              last_read_error);
  }
  for (auto& runtime : loaded_mods())
    for (const auto& module : runtime->modules)
      if (module_enabled(runtime->saved, module.module_id))
        enable_module(*runtime, module, runtime->saved);
  started.set_value();
  while (!stop.stop_requested()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    if (stop.stop_requested()) break;
    std::string current_contents;
    try {
      current_contents = paths::read(file);
      last_read_error.clear();
    } catch (const std::exception& e) {
      const std::string message = e.what();
      if (message != last_read_error)
        log::warn("mod", "Could not read live mod settings; will retry: {}",
                  message);
      last_read_error = message;
      continue;
    }
    if (have_snapshot && current_contents == last_contents) continue;
    try {
      const auto settings = library::Settings::load(data);
      for (auto& runtime : loaded_mods())
        update_module_settings(
            *runtime,
            mod_state(settings, process_config().package,
                      runtime->manifest.id));
      last_contents = std::move(current_contents);
      have_snapshot = true;
      last_parse_error.clear();
    } catch (const std::exception& e) {
      const std::string message = e.what();
      if (message != last_parse_error)
        log::error("mod", "Could not reload live mod settings; will retry: {}",
                   message);
      last_parse_error = message;
    }
  }
}

void load_mod(RuntimeMod& runtime) {
#ifdef _WIN32
  runtime.handle = LoadLibraryW(runtime.file.c_str());
  if (!runtime.handle) {
    log::error("mod", "Could not load {} (Windows error {}).",
               runtime.manifest.name, GetLastError());
    return;
  }
  const auto init = reinterpret_cast<LazerModInitV2>(
      GetProcAddress(runtime.handle, "lazer_mod_init_v2"));
  if (!init) {
    log::error("mod", "{} does not export lazer_mod_init_v2.",
               runtime.manifest.name);
    FreeLibrary(runtime.handle);
    runtime.handle = nullptr;
    return;
  }

  runtime.api = {sizeof(LazerHostApiV2), LAZER_MOD_API_VERSION, &runtime,
                 register_module, add_esp_shader, remove_esp_shader, mod_log,
                 read_guest_bytes, write_guest_bytes, scan_guest_pattern,
                 guest_module_base, guest_module_size, allocate_guest_memory,
                 free_guest_memory, call_guest_function};
  if (init(&runtime.api) != 0) {
    log::error("mod", "{} failed during mod initialization.",
               runtime.manifest.name);
    FreeLibrary(runtime.handle);
    runtime.handle = nullptr;
    return;
  }

  for (const auto& target : runtime.manifest.shader_targets) {
    if (!lazer::mods::declare_shader_target(target)) {
      log::error("mod", "{} could not declare shader target '{}'.",
                 runtime.manifest.name, target);
      continue;
    }
    log::info("mod", "{} declared shader target '{}'.",
              runtime.manifest.name, target);
  }

  log::info("mod", "Loaded {} v{} for {}.", runtime.manifest.name,
            runtime.manifest.version, process_config().package);
#else
  (void)runtime;
#endif
}

}  // namespace

void load_game_mods() {
  auto& loaded = loaded_mods();
  if (!loaded.empty()) return;

  const auto settings = library::Settings::load(paths::data_dir());
  for (auto& found : lazer::mods::scan(
           lazer::mods::dll_mods_dir(paths::data_dir(), process_config().package))) {
    if (!found.manifest) {
      log::warn("mod", "Ignoring {}: {}", paths::utf8(found.file.filename()),
                found.error);
      continue;
    }
    if (found.manifest->package != process_config().package) {
      log::warn("mod", "Ignoring {}: it targets {}, not {}.",
                found.manifest->name, found.manifest->package,
                process_config().package);
      continue;
    }
    const Json& state =
        mod_state(settings, process_config().package, found.manifest->id);
    if (!enabled(state)) continue;
    auto runtime = std::make_unique<RuntimeMod>();
    runtime->manifest = std::move(*found.manifest);
    runtime->file = std::move(found.file);
    runtime->saved = state;
    load_mod(*runtime);
#ifdef _WIN32
    if (runtime->handle) loaded.push_back(std::move(runtime));
#endif
  }
  if (!loaded.empty()) {
    std::promise<void> started;
    auto ready = started.get_future();
    settings_watcher() =
        std::jthread(watch_settings, paths::data_dir(), std::move(started));
    ready.get();
  }
}

void unload_game_mods() {
  auto& watcher = settings_watcher();
  if (watcher.joinable()) {
    watcher.request_stop();
    watcher.join();
  }
  auto& loaded = loaded_mods();
  for (auto mod = loaded.rbegin(); mod != loaded.rend(); ++mod) {
#ifdef _WIN32
    if ((*mod)->handle) {
      for (auto module = (*mod)->modules.rbegin();
           module != (*mod)->modules.rend(); ++module)
        lazer::mods::remove_shader_overrides(
            shader_owner(**mod, module->module_id));
      // The runtime process is exiting; FreeLibrary from teardown can race
      // guest threads and trigger a process crash. Let process teardown unload
      // the host module image.
      (*mod)->handle = nullptr;
    }
#endif
  }
  loaded.clear();
}

GameModsLifetime::GameModsLifetime() { load_game_mods(); }

GameModsLifetime::~GameModsLifetime() { unload_game_mods(); }
}  // namespace venture
