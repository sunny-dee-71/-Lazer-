#pragma once

#include "common/json.h"
#include "lazer/common/mod_api.h"
#include "common/paths.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace venture::lazer::mods {
enum class SettingType { dropdown, slider, toggle, keybind };
struct Choice {
  std::string id, label;
};
struct Setting {
  std::string id, name;
  SettingType type{};
  Json default_value;
  std::vector<Choice> choices;
  double minimum{}, maximum{}, step{};
};
struct Module {
  std::string id, name, description;
  std::vector<Setting> settings;
};
struct FridaScriptConfig {
  std::string path, name, description;
  bool enabled{true};
};
struct FridaConfig {
  bool enabled{};
  std::vector<FridaScriptConfig> scripts;
};
struct FridaScript {
  std::string name;
  fs::path file;
  std::optional<std::string> embedded_source;
};
struct Manifest {
  std::string id, name, version, package, binary;
  std::uint32_t api_version{};
  std::vector<std::string> architectures;
  std::vector<std::string> shader_targets;
  std::vector<Module> modules;
  FridaConfig frida;
};
struct Installed {
  fs::path file;
  std::optional<Manifest> manifest;
  std::vector<FridaScript> frida_scripts;
  std::string frida_error;
  std::string error;
};
struct ShaderOverride {
  std::string owner, entry_point;
  bool always_visible{};
  float depth_bias_strength{1.0f};
};
using SavedGameMods = std::map<std::string, Json>;
using GameState = std::map<std::string, std::map<std::string, Json>>;

fs::path dll_mods_dir(const fs::path& data, std::string_view package);
SavedGameMods load_game_settings(const Json& settings);
void save_game_settings(Json& settings, const SavedGameMods& game_mods);
bool obb_mods_enabled(const SavedGameMods& game_mods,
                      std::string_view package);
std::optional<Manifest> parse_manifest(const Json& json, const fs::path& file,
                                       std::string* error = nullptr);
std::optional<Manifest> parse_script_manifest(
    const Json& json, const fs::path& mod_directory, std::string_view package,
    std::string* error = nullptr);
std::optional<std::vector<fs::path>> resolve_frida_scripts(
    const Manifest& manifest, const fs::path& mod_directory,
    std::string* error = nullptr);
Json module_values(const Module& module, const Json& saved);
std::vector<Installed> scan(const fs::path& directory);
bool register_shader_override(std::string owner, std::string entry_point,
                              bool always_visible, float depth_bias_strength);
bool declare_shader_target(std::string_view entry_point);
bool is_shader_target(std::string_view entry_point);
bool has_shader_override(std::string_view entry_point);
bool has_active_shader_overrides();
bool has_shader_targets();
bool remove_shader_override(std::string_view owner,
                            std::string_view entry_point);
void remove_shader_overrides(std::string_view owner);
std::vector<ShaderOverride> shader_overrides();
bool valid_id(std::string_view id);
}  // namespace venture::lazer::mods
