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

Json frida_manifest(std::vector<std::string> scripts =
                        {"frida/main.js", "frida/hooks.js"}) {
  auto value = manifest();
  value["frida"] = {{"enabled", true}, {"scripts", std::move(scripts)}};
  return value;
}

Json script_manifest() {
  return Json{{"name", "Script Example"},
              {"version", "1.0.0"},
              {"frida",
               {{"enabled", true},
                {"scripts", {"frida/main.js", "frida/hooks.js"}}}}};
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
  CHECK_FALSE(legacy->frida.enabled);
  CHECK(legacy->frida.scripts.empty());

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

  const auto with_frida =
      mods::parse_manifest(frida_manifest(), "visibility.dll");
  REQUIRE(with_frida);
  CHECK(with_frida->frida.enabled);
  REQUIRE(with_frida->frida.scripts.size() == 2);
  CHECK(with_frida->frida.scripts[0].path == "frida/main.js");
  CHECK(with_frida->frida.scripts[0].name == "main.js");
  CHECK(with_frida->frida.scripts[0].enabled);

  auto metadata_manifest = manifest();
  metadata_manifest["frida"] = {
      {"enabled", true},
      {"scripts",
       Json::array({Json{{"path", "frida/main.js"},
                         {"name", "Main diagnostics"},
                         {"description", "Reports runtime details."},
                         {"enabled", false}}})}};
  const auto with_metadata =
      mods::parse_manifest(metadata_manifest, "visibility.dll");
  REQUIRE(with_metadata);
  REQUIRE(with_metadata->frida.scripts.size() == 1);
  CHECK(with_metadata->frida.scripts[0].name == "Main diagnostics");
  CHECK(with_metadata->frida.scripts[0].description ==
        "Reports runtime details.");
  CHECK_FALSE(with_metadata->frida.scripts[0].enabled);

  auto bad_frida_path = frida_manifest({"../outside.js"});
  CHECK_FALSE(mods::parse_manifest(bad_frida_path, "visibility.dll"));
  auto wrong_frida_extension = frida_manifest({"frida/main.ts"});
  CHECK_FALSE(mods::parse_manifest(wrong_frida_extension, "visibility.dll"));
  auto duplicate_frida_script =
      frida_manifest({"frida/main.js", "frida/main.js"});
  CHECK_FALSE(mods::parse_manifest(duplicate_frida_script, "visibility.dll"));
  auto missing_enabled_script = frida_manifest({});
  CHECK_FALSE(mods::parse_manifest(missing_enabled_script, "visibility.dll"));
  auto invalid_script_metadata = manifest();
  invalid_script_metadata["frida"] = {
      {"enabled", true},
      {"scripts",
       Json::array({Json{{"path", "frida/main.js"}, {"enabled", "yes"}}})}};
  CHECK_FALSE(mods::parse_manifest(invalid_script_metadata, "visibility.dll"));
}

TEST_CASE("Frida script references resolve only to regular files in a mod directory") {
  Profile profile;
  const auto parsed =
      mods::parse_manifest(frida_manifest({"frida/main.js"}), "visibility.dll");
  REQUIRE(parsed);
  const auto mod_directory = profile.root / parsed->id;
  fs::create_directories(mod_directory / "frida");
  paths::atomic_write(mod_directory / "frida" / "main.js",
                      "send('ready');");

  std::string error;
  const auto scripts =
      mods::resolve_frida_scripts(*parsed, mod_directory, &error);
  REQUIRE(scripts);
  CHECK(error.empty());
  REQUIRE(scripts->size() == 1);
  CHECK((*scripts)[0] == mod_directory / "frida" / "main.js");

  fs::remove(mod_directory / "frida" / "main.js");
  const auto missing =
      mods::resolve_frida_scripts(*parsed, mod_directory, &error);
  CHECK_FALSE(missing);
  CHECK_FALSE(error.empty());
}

TEST_CASE("Frida script paths resolve from the DLL mods folder layout") {
  Profile profile;
  const auto parsed =
      mods::parse_manifest(frida_manifest({"frida/main.js"}), "visibility.dll");
  REQUIRE(parsed);
  const auto dll_mods_directory = profile.root / "dlls";
  fs::create_directories(dll_mods_directory / "frida");
  paths::atomic_write(dll_mods_directory / "frida" / "main.js",
                      "send('ready');");

  std::string error;
  const auto scripts =
      mods::resolve_frida_scripts(*parsed, dll_mods_directory, &error);
  REQUIRE(scripts);
  CHECK(error.empty());
  REQUIRE(scripts->size() == 1);
  CHECK((*scripts)[0] == dll_mods_directory / "frida" / "main.js");
}

TEST_CASE("Script-only mod manifests infer their ID and game package from their folder") {
  const auto parsed = mods::parse_script_manifest(
      script_manifest(), "org.example.script", "com.example.game");
  REQUIRE(parsed);
  CHECK(parsed->id == "org.example.script");
  CHECK(parsed->package == "com.example.game");
  CHECK(parsed->binary.empty());
  CHECK(parsed->modules.empty());
  CHECK(parsed->frida.enabled);
  CHECK(parsed->frida.scripts.size() == 2);

  auto invalid = script_manifest();
  invalid["frida"]["scripts"] = {"../outside.js"};
  CHECK_FALSE(mods::parse_script_manifest(
      invalid, "org.example.script", "com.example.game"));
}

TEST_CASE("Mod scanning validates script-only manifests and referenced files") {
  Profile profile;
  const auto mods_directory =
      profile.root / "com.example.game" / "dlls";
  const auto mod_directory = mods_directory / "org.example.script";
  fs::create_directories(mod_directory / "frida");
  paths::atomic_write(mod_directory / "manifest.json",
                      script_manifest().dump());
  paths::atomic_write(mod_directory / "frida" / "main.js", "send('main');");
  paths::atomic_write(mod_directory / "frida" / "hooks.js", "send('hooks');");

  auto installed = mods::scan(mods_directory);
  REQUIRE(installed.size() == 1);
  REQUIRE(installed[0].manifest);
  CHECK(installed[0].manifest->id == "org.example.script");
  CHECK(installed[0].manifest->package == "com.example.game");
  CHECK(installed[0].frida_error.empty());
  CHECK(installed[0].frida_scripts.size() == 2);
  CHECK(installed[0].frida_scripts[0].name == "frida/main.js");
  CHECK(installed[0].frida_scripts[0].file ==
        mod_directory / "frida" / "main.js");

  fs::remove(mod_directory / "frida" / "hooks.js");
  installed = mods::scan(mods_directory);
  REQUIRE(installed.size() == 1);
  REQUIRE(installed[0].manifest);
  CHECK_FALSE(installed[0].frida_error.empty());
  CHECK(installed[0].frida_scripts.empty());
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

TEST_CASE("Per-script enabled preferences survive validation and settings round trips") {
  const auto loaded = mods::load_game_settings(Json{
      {"gameMods",
       {{"com.example.game",
         {{"org.example.visibility",
           {{"enabled", true},
            {"modules", Json::object()},
            {"fridaScripts",
             {{"frida/main.js", false},
              {"../outside.js", true},
              {"frida/hooks.js", "invalid"}}}}}}}}}});
  const auto& state =
      loaded.at("com.example.game").at("org.example.visibility");
  CHECK(state["fridaScripts"].size() == 1);
  CHECK(state["fridaScripts"]["frida/main.js"] == false);

  Json saved = Json::object();
  mods::save_game_settings(saved, loaded);
  const auto round_trip = mods::load_game_settings(saved);
  CHECK(round_trip.at("com.example.game")
            .at("org.example.visibility")["fridaScripts"]["frida/main.js"] ==
        false);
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
