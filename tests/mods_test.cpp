#include "common/mods.h"
#include "common/library/library.h"
#include "common/paths.h"

#include <doctest/doctest.h>

#include <chrono>

using namespace venture;

namespace {
struct Profile {
  fs::path root = fs::temp_directory_path() / ("venture-mods-" + std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count()));
  Profile() { fs::create_directories(root); }
  ~Profile() { std::error_code error; fs::remove_all(root, error); }
};

Json manifest() {
  return Json{
      {"manifestVersion", 1},
      {"modId", "org.example.visibility"},
      {"name", "Visibility Example"},
      {"version", "0.1.0"},
      {"apiVersion", 2},
      {"targetPackage", "com.example.game"},
      {"architectures", {"windows-x64"}},
      {"binary", "visibility.dll"},
      {"shaderTargets", {"fragment_main"}},
      {"modules",
       Json::array(
           {Json{{"id", "visibility"},
                 {"name", "Visibility"},
                 {"description", "Example settings"},
                 {"settings",
                  Json::array(
                      {Json{{"id", "draw_mode"},
                            {"name", "Rendering"},
                            {"type", "dropdown"},
                            {"default", "visible"},
                            {"options",
                             Json::array({Json{{"id", "visible"},
                                               {"label", "Visible"}},
                                          Json{{"id", "depth"},
                                               {"label", "Depth tested"}}})}},
                       Json{{"id", "strength"},
                            {"name", "Strength"},
                            {"type", "slider"},
                            {"min", 0.1},
                            {"max", 1.0},
                            {"step", 0.1},
                            {"default", 0.5}},
                       Json{{"id", "enabled"},
                            {"name", "Enabled"},
                            {"type", "toggle"},
                            {"default", true}},
                       Json{{"id", "activate_key"},
                            {"name", "Activate key"},
                            {"type", "keybind"},
                            {"default", ""}}})}}})}};
}
}  // namespace

TEST_CASE("Mod manifests validate their identity and declare module settings") {
  std::string error;
  const auto parsed =
      mods::parse_manifest(manifest(), "visibility.dll", &error);
  REQUIRE(parsed);
  CHECK(error.empty());
  CHECK(parsed->id == "org.example.visibility");
  CHECK(parsed->package == "com.example.game");
  REQUIRE(parsed->shader_targets.size() == 1);
  CHECK(parsed->shader_targets[0] == "fragment_main");
  REQUIRE(parsed->modules.size() == 1);
  CHECK(parsed->modules[0].settings.size() == 4);

  auto manifest_without_shader_targets = manifest();
  manifest_without_shader_targets.erase("shaderTargets");
  const auto legacy =
      mods::parse_manifest(manifest_without_shader_targets, "visibility.dll");
  REQUIRE(legacy);
  CHECK(legacy->shader_targets.empty());

  auto wrong_binary = manifest();
  wrong_binary["binary"] = "other.dll";
  CHECK_FALSE(mods::parse_manifest(wrong_binary, "visibility.dll"));

  auto bad_default = manifest();
  bad_default["modules"][0]["settings"][0]["default"] = "missing-choice";
  CHECK_FALSE(mods::parse_manifest(bad_default, "visibility.dll"));

  auto unsupported_architecture = manifest();
  unsupported_architecture["architectures"] = {"windows-arm64"};
  CHECK_FALSE(mods::parse_manifest(unsupported_architecture, "visibility.dll"));

  auto duplicate_shader_targets = manifest();
  duplicate_shader_targets["shaderTargets"] = {"fragment_main", "fragment_main"};
  CHECK_FALSE(mods::parse_manifest(duplicate_shader_targets, "visibility.dll"));

  auto invalid_shader_targets = manifest();
  invalid_shader_targets["shaderTargets"] = "fragment_main";
  CHECK_FALSE(mods::parse_manifest(invalid_shader_targets, "visibility.dll"));
}

TEST_CASE("Mod module values fall back to defaults and clamp slider steps") {
  const auto parsed = mods::parse_manifest(manifest(), "visibility.dll");
  REQUIRE(parsed);
  const auto& module = parsed->modules[0];
  const auto values = mods::module_values(
      module, Json{{"draw_mode", "unknown"}, {"strength", 0.96},
                   {"enabled", false}, {"activate_key", "F8"}});
  CHECK(values["draw_mode"] == "visible");
  CHECK(values["strength"] == doctest::Approx(1.0));
  CHECK_FALSE(values["enabled"].get<bool>());
  CHECK(values["activate_key"] == "F8");

  const auto clamped =
      mods::module_values(module, Json{{"strength", -4.0}});
  CHECK(clamped["strength"] == doctest::Approx(0.1));
}

TEST_CASE("Per-game mod toggles and module settings survive a settings round trip") {
  Profile profile;
  auto settings = library::Settings::defaults(profile.root);
  settings.game_mods["com.example.game"] = Json{
      {"org.example.visibility",
       {{"enabled", true},
        {"modules",
         {{"visibility",
           {{"enabled", true}, {"draw_mode", "always_visible"}}}}}}},
      {"lazer.obb-overrides",
       {{"enabled", false}, {"modules", Json::object()}}}};
  settings.save(profile.root);

  const auto loaded = library::Settings::load(profile.root);
  const auto& game_mods = loaded.game_mods.at("com.example.game");
  CHECK(game_mods["org.example.visibility"]["enabled"] == true);
  CHECK(game_mods["org.example.visibility"]["modules"]["visibility"]
        ["enabled"] == true);
  CHECK(game_mods["org.example.visibility"]["modules"]["visibility"]
        ["draw_mode"] == "always_visible");
  CHECK(game_mods["lazer.obb-overrides"]["enabled"] == false);
}

TEST_CASE("OBB mod state defaults to enabled and honors an explicit disable") {
  CHECK(mods::obb_mods_enabled({}, "com.example.game"));
  const mods::SavedGameMods game_mods{
      {"com.example.game",
       {{"lazer.obb-overrides",
         {{"enabled", false}, {"modules", Json::object()}}}}}};
  CHECK_FALSE(mods::obb_mods_enabled(game_mods, "com.example.game"));
  CHECK(mods::obb_mods_enabled(
      {{"com.example.game",
        {{"lazer.obb-overrides",
          {{"enabled", "invalid"}, {"modules", Json::object()}}}}}},
      "com.example.game"));
}
