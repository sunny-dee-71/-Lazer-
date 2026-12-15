#include "lazer/common/mods.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace venture::lazer::mods {
namespace {
constexpr std::uint32_t manifest_resource = 101;
constexpr std::size_t max_manifest_bytes = 1024 * 1024;
std::mutex overrides_mutex;
std::vector<ShaderOverride> overrides;
std::set<std::string, std::less<>> shader_targets;
std::atomic<bool> active_shader_overrides{};

bool valid_text(std::string_view value, std::size_t maximum) {
  return !value.empty() && value.size() <= maximum &&
         value.find_first_of("\r\n") == std::string_view::npos &&
         value.find('\0') == std::string_view::npos;
}

bool valid_keybind(std::string_view value) {
  return value.size() <= 64 &&
         value.find_first_of("\r\n") == std::string_view::npos &&
         value.find('\0') == std::string_view::npos;
}

void fail(std::string* error, std::string message) {
  if (error) *error = std::move(message);
}

std::optional<Json> read_resource(const fs::path& file, std::string* error) {
#ifdef _WIN32
  HMODULE module = LoadLibraryExW(
      file.c_str(), nullptr,
      LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
  if (!module) {
    fail(error, "Could not read the DLL as a data file.");
    return std::nullopt;
  }
  const auto resource = FindResourceW(module, MAKEINTRESOURCEW(manifest_resource),
                                      RT_RCDATA);
  if (!resource) {
    FreeLibrary(module);
    fail(error, "DLL does not contain the Lazer mod manifest resource.");
    return std::nullopt;
  }
  const DWORD size = SizeofResource(module, resource);
  const HGLOBAL loaded = LoadResource(module, resource);
  const auto* bytes = static_cast<const char*>(LockResource(loaded));
  if (!size || size > max_manifest_bytes || !bytes) {
    FreeLibrary(module);
    fail(error, "DLL mod manifest is empty or too large.");
    return std::nullopt;
  }
  const std::string_view text(bytes, size);
  Json json;
  try {
    json = parse_json(text);
  } catch (const std::exception&) {
    FreeLibrary(module);
    fail(error, "DLL mod manifest contains invalid JSON.");
    return std::nullopt;
  }
  FreeLibrary(module);
  return json;
#else
  (void)file;
  fail(error, "Windows DLL mods are not supported on this platform.");
  return std::nullopt;
#endif
}

}  // namespace

bool valid_id(std::string_view id) {
  return !id.empty() && id.size() <= 96 &&
         id.find_first_not_of(
             "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") ==
             std::string_view::npos;
}

fs::path dll_mods_dir(const fs::path& data, std::string_view package) {
  if (!paths::safe_package(package))
    throw std::runtime_error("Invalid game package.");
  return data / "mods" / paths::from_utf8(package) / "dlls";
}

SavedGameMods load_game_settings(const Json& settings) {
  SavedGameMods result;
  const auto& game_mods = field(settings, "gameMods");
  if (!game_mods.is_object()) return result;
  for (const auto& [package, entries] : game_mods.items()) {
    if (!paths::safe_package(package) || !entries.is_object()) continue;
    Json valid = Json::object();
    for (const auto& [id, state] : entries.items()) {
      if (valid_id(id) && state.is_object() &&
          field(state, "enabled").is_boolean() &&
          field(state, "modules").is_object()) {
        Json clean{{"enabled", field(state, "enabled")},
                   {"modules", field(state, "modules")}};
        valid[id] = std::move(clean);
      }
    }
    if (!valid.empty()) result[package] = std::move(valid);
  }
  return result;
}

void save_game_settings(Json& settings, const SavedGameMods& game_mods) {
  if (!game_mods.empty()) settings["gameMods"] = game_mods;
}

bool obb_mods_enabled(const SavedGameMods& game_mods,
                      std::string_view package) {
  const auto game = game_mods.find(std::string(package));
  if (game == game_mods.end()) return true;
  const auto& enabled = field(field(game->second, "lazer.obb-overrides"),
                              "enabled");
  return !enabled.is_boolean() || enabled.get<bool>();
}

std::optional<Manifest> parse_manifest(const Json& json, const fs::path& file,
                                       std::string* error) {
  try {
    if (!json.is_object() || number(json, "manifestVersion") != 1)
      throw std::runtime_error("Unsupported or missing mod manifest version.");
    Manifest manifest;
    manifest.id = str(json, "modId");
    manifest.name = str(json, "name");
    manifest.version = str(json, "version");
    manifest.package = str(json, "targetPackage");
    manifest.binary = str(json, "binary");
    manifest.api_version = static_cast<std::uint32_t>(number(json, "apiVersion"));
    if (!valid_id(manifest.id) || !valid_text(manifest.name, 128) ||
        !valid_text(manifest.version, 64) ||
        !paths::safe_package(manifest.package) ||
        manifest.api_version != LAZER_MOD_API_VERSION)
      throw std::runtime_error("Invalid mod identity, game package, or API version.");
    if (manifest.binary != paths::utf8(file.filename()))
      throw std::runtime_error("Manifest binary name does not match the DLL filename.");

    const auto& architectures = field(json, "architectures");
    if (!architectures.is_array() || architectures.empty())
      throw std::runtime_error("Mod manifest has no supported host architecture.");
    std::set<std::string> seen_architectures;
    for (const auto& value : architectures) {
      if (!value.is_string()) throw std::runtime_error("Invalid host architecture.");
      auto arch = value.get<std::string>();
      if (arch != "windows-x64" || !seen_architectures.insert(arch).second)
        throw std::runtime_error("Unsupported or duplicate host architecture.");
      manifest.architectures.push_back(std::move(arch));
    }

    if (json.contains("shaderTargets")) {
      const auto& targets = field(json, "shaderTargets");
      if (!targets.is_array() || targets.size() > 64)
        throw std::runtime_error("Mod manifest has an invalid shader target list.");
      std::set<std::string> seen_targets;
      for (const auto& value : targets) {
        if (!value.is_string())
          throw std::runtime_error("Invalid shader target.");
        auto target = value.get<std::string>();
        if (!valid_text(target, 256) || !seen_targets.insert(target).second)
          throw std::runtime_error("Invalid or duplicate shader target.");
        manifest.shader_targets.push_back(std::move(target));
      }
    }

    const auto& modules = field(json, "modules");
    if (!modules.is_array() || modules.empty() || modules.size() > 32)
      throw std::runtime_error("Mod must declare between 1 and 32 modules.");
    std::set<std::string> seen_modules;
    for (const auto& value : modules) {
      Module module;
      module.id = str(value, "id");
      module.name = str(value, "name");
      module.description = str(value, "description");
      if (!valid_id(module.id) || !valid_text(module.name, 128) ||
          !seen_modules.insert(module.id).second)
        throw std::runtime_error("Invalid or duplicate module declaration.");
      if (value.contains("categories")) {
        const auto& categories = field(value, "categories");
        if (!categories.is_array() || categories.size() > 16)
          throw std::runtime_error("Module has an invalid category list.");
        std::set<std::string> seen_categories;
        for (const auto& item : categories) {
          if (!item.is_string())
            throw std::runtime_error("Invalid module category.");
          auto category = item.get<std::string>();
          if (!valid_text(category, 32) ||
              !seen_categories.insert(category).second)
            throw std::runtime_error("Invalid or duplicate module category.");
          module.categories.push_back(std::move(category));
        }
      }
      const auto& settings = field(value, "settings");
      if (!settings.is_array() || settings.size() > 64)
        throw std::runtime_error("Invalid module settings list.");
      std::set<std::string> seen_settings;
      for (const auto& item : settings) {
        Setting setting;
        setting.id = str(item, "id");
        setting.name = str(item, "name");
        const auto type = str(item, "type");
        if (!valid_id(setting.id) || !valid_text(setting.name, 128) ||
            !seen_settings.insert(setting.id).second)
          throw std::runtime_error("Invalid or duplicate module setting.");
        if (type == "dropdown") {
          setting.type = SettingType::dropdown;
          const auto& choices = field(item, "options");
          if (!choices.is_array() || choices.empty() || choices.size() > 64)
            throw std::runtime_error("Dropdown setting has invalid options.");
          std::set<std::string> seen_choices;
          bool found_default = false;
          for (const auto& choice : choices) {
            Choice parsed{str(choice, "id"), str(choice, "label")};
            if (!valid_id(parsed.id) || !valid_text(parsed.label, 128) ||
                !seen_choices.insert(parsed.id).second)
              throw std::runtime_error("Invalid or duplicate dropdown option.");
            found_default |= field(item, "default") == parsed.id;
            setting.choices.push_back(std::move(parsed));
          }
          if (!field(item, "default").is_string() || !found_default)
            throw std::runtime_error("Dropdown default is not one of its options.");
          setting.default_value = field(item, "default");
        } else if (type == "slider") {
          setting.type = SettingType::slider;
          const auto& minimum = field(item, "min");
          const auto& maximum = field(item, "max");
          const auto& step = field(item, "step");
          const auto& default_value = field(item, "default");
          if (!minimum.is_number() || !maximum.is_number() || !step.is_number() ||
              !default_value.is_number())
            throw std::runtime_error("Slider setting requires numeric bounds, step, and default.");
          setting.minimum = minimum.get<double>();
          setting.maximum = maximum.get<double>();
          setting.step = step.get<double>();
          const double initial = default_value.get<double>();
          if (!std::isfinite(setting.minimum) || !std::isfinite(setting.maximum) ||
              !std::isfinite(setting.step) || !std::isfinite(initial) ||
              setting.minimum >= setting.maximum || setting.step <= 0 ||
              initial < setting.minimum || initial > setting.maximum)
            throw std::runtime_error("Slider setting has invalid bounds or default.");
          setting.default_value = initial;
        } else if (type == "toggle") {
          setting.type = SettingType::toggle;
          if (!field(item, "default").is_boolean())
            throw std::runtime_error("Toggle setting requires a boolean default.");
          setting.default_value = field(item, "default");
        } else if (type == "keybind") {
          setting.type = SettingType::keybind;
          const auto& default_value = field(item, "default");
          if (!default_value.is_string() ||
              !valid_keybind(default_value.get_ref<const std::string&>()))
            throw std::runtime_error("Keybind setting requires a valid string default.");
          setting.default_value = default_value;
        } else {
          throw std::runtime_error("Unsupported module setting type.");
        }
        module.settings.push_back(std::move(setting));
      }
      manifest.modules.push_back(std::move(module));
    }
    return manifest;
  } catch (const std::exception& e) {
    fail(error, e.what());
    return std::nullopt;
  }
}

Json module_values(const Module& module, const Json& saved) {
  Json values = Json::object();
  for (const auto& setting : module.settings) {
    const auto& value = field(saved, setting.id);
    if (setting.type == SettingType::dropdown) {
      const auto choice = value.is_string() ? value.get<std::string>() : std::string();
      const auto valid = std::ranges::find_if(
          setting.choices, [&](const Choice& option) { return option.id == choice; });
      values[setting.id] =
          valid == setting.choices.end() ? setting.default_value : Json(choice);
    } else if (setting.type == SettingType::slider) {
      const double raw = value.is_number() ? value.get<double>()
                                           : setting.default_value.get<double>();
      const double clamped = std::isfinite(raw)
                                 ? std::clamp(raw, setting.minimum, setting.maximum)
                                 : setting.default_value.get<double>();
      const double steps = std::round((clamped - setting.minimum) / setting.step);
      values[setting.id] =
          std::clamp(setting.minimum + steps * setting.step, setting.minimum,
                     setting.maximum);
    } else if (setting.type == SettingType::toggle) {
      values[setting.id] =
          value.is_boolean() ? value : setting.default_value;
    } else {
      const auto keybind =
          value.is_string() ? value.get<std::string>() : std::string();
      values[setting.id] =
          valid_keybind(keybind) ? Json(keybind) : setting.default_value;
    }
  }
  return values;
}

std::vector<Installed> scan(const fs::path& directory) {
  std::vector<Installed> result;
  std::error_code ec;
  if (!fs::is_directory(directory, ec)) return result;
  for (const auto& entry : fs::directory_iterator(directory, ec)) {
    if (ec) break;
    const auto entry_status = entry.symlink_status(ec);
    if (ec || fs::is_symlink(entry_status)) continue;
    const bool native_mod = fs::is_regular_file(entry_status) &&
                            entry.path().extension() == ".dll";
    if (!native_mod) continue;

    Installed mod{entry.path()};
    std::string error;
    if (native_mod) {
      if (auto json = read_resource(mod.file, &error))
        mod.manifest = parse_manifest(*json, mod.file, &error);
    }
    mod.error = std::move(error);
    result.push_back(std::move(mod));
  }
  std::map<std::string, std::size_t> ids;
  for (std::size_t i = 0; i < result.size(); ++i)
    if (result[i].manifest) {
      const auto [it, inserted] =
          ids.emplace(result[i].manifest->id, i);
      if (!inserted) {
        result[it->second].error = "Duplicate mod ID in this game's DLL folder.";
        result[it->second].manifest.reset();
        result[i].error = "Duplicate mod ID in this game's DLL folder.";
        result[i].manifest.reset();
      }
    }
  return result;
}

bool register_shader_override(std::string owner, std::string entry_point,
                              bool always_visible, float depth_bias_strength) {
  if (!valid_text(owner, 256) || !valid_text(entry_point, 256) ||
      !std::isfinite(depth_bias_strength) || depth_bias_strength < 0.1f ||
      depth_bias_strength > 1.0f)
    return false;
  std::lock_guard lock(overrides_mutex);
  shader_targets.insert(entry_point);
  auto existing = std::ranges::find_if(overrides, [&](const auto& value) {
    return value.owner == owner && value.entry_point == entry_point;
  });
  ShaderOverride rule{std::move(owner), std::move(entry_point), always_visible,
                      depth_bias_strength};
  if (existing == overrides.end())
    overrides.push_back(std::move(rule));
  else
    *existing = std::move(rule);
  active_shader_overrides.store(!overrides.empty(), std::memory_order_release);
  return true;
}

bool declare_shader_target(std::string_view entry_point) {
  if (!valid_text(entry_point, 256)) return false;
  std::lock_guard lock(overrides_mutex);
  shader_targets.emplace(entry_point);
  return true;
}

bool is_shader_target(std::string_view entry_point) {
  std::lock_guard lock(overrides_mutex);
  return shader_targets.contains(entry_point);
}

bool has_shader_override(std::string_view entry_point) {
  std::lock_guard lock(overrides_mutex);
  return std::ranges::any_of(overrides, [&](const auto& rule) {
    return rule.always_visible && rule.entry_point == entry_point;
  });
}

bool has_active_shader_overrides() {
  return active_shader_overrides.load(std::memory_order_acquire);
}

bool has_shader_targets() {
  std::lock_guard lock(overrides_mutex);
  return !shader_targets.empty();
}

bool remove_shader_override(std::string_view owner,
                            std::string_view entry_point) {
  std::lock_guard lock(overrides_mutex);
  const auto found = std::ranges::find_if(overrides, [&](const auto& value) {
    return value.owner == owner && value.entry_point == entry_point;
  });
  if (found == overrides.end()) return false;
  overrides.erase(found);
  active_shader_overrides.store(!overrides.empty(), std::memory_order_release);
  return true;
}

void remove_shader_overrides(std::string_view owner) {
  std::lock_guard lock(overrides_mutex);
  std::erase_if(overrides,
                [&](const auto& value) { return value.owner == owner; });
  active_shader_overrides.store(!overrides.empty(), std::memory_order_release);
}

std::vector<ShaderOverride> shader_overrides() {
  std::lock_guard lock(overrides_mutex);
  return overrides;
}
}  // namespace venture::lazer::mods
