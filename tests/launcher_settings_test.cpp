#include <map>
#include "common/library/library.h"
#include "common/paths.h"
#include "common/environment.h"
#include <doctest/doctest.h>
#include <chrono>

using namespace venture;
namespace {
struct Profile {
  fs::path root = fs::temp_directory_path() / ("venture-settings-" + std::to_string(
      std::chrono::steady_clock::now().time_since_epoch().count()));
  Profile() { fs::create_directories(root); }
  ~Profile() { std::error_code error; fs::remove_all(root, error); }
};
}
namespace {
std::string le32(std::uint32_t value) {
  std::string out(4, '\0');
  for (int i = 0; i < 4; ++i) out[i] = char(value >> (8 * i) & 0xff);
  return out;
}
std::string le64(std::uint64_t value) {
  std::string out(8, '\0');
  for (int i = 0; i < 8; ++i) out[i] = char(value >> (8 * i) & 0xff);
  return out;
}
std::string sized(const std::string& bytes) { return le32(std::uint32_t(bytes.size())) + bytes; }
// A minimal file whose end is enough for the v2 signing-block reader: the block
// holds one signer with one certificate and no digests, then an empty EOCD.
std::string apk_with_v2_certificate(const std::string& cert) {
  const auto signed_data = sized({}) + sized(sized(cert));
  const auto signer = sized(signed_data);
  const auto signers = sized(signer);
  const auto pair = le64(4 + sized(signers).size()) + le32(0x7109871a) + sized(signers);
  const auto size = pair.size() + 24;
  const auto block = le64(size) + pair + le64(size) + "APK Sig Block 42";
  std::string file = "prefix";
  file += block;
  std::string eocd(22, '\0');
  const auto cd = std::uint32_t(file.size());
  for (int i = 0; i < 4; ++i) eocd[16 + i] = char(cd >> (8 * i) & 0xff);
  eocd[0] = 'P'; eocd[1] = 'K'; eocd[2] = 5; eocd[3] = 6;
  return file + eocd;
}
} // namespace
TEST_CASE("Device identity settings round trip, resolve per game, and launch environment") {
  Profile profile;
  auto settings = library::Settings::defaults(profile.root);
  settings.identity.fingerprint = "oculus/eureka/eureka:12/GLOBAL/123:user/release-keys";
  settings.identity.change_fingerprint = true;
  settings.game_identity["com.example.game"] = library::Settings::Identity{
      "oculus/monterey/monterey:12/GAME/456:user/release-keys", false, "0123456789abcdef",
      "02:11:22:33:44:55",
      {{"ro.product.model", "Quest 2"}, {"ro.product.device", "hollywood"}, {"ro.build.id", "GAMEID"}}};
  settings.save(profile.root);
  const auto loaded = library::Settings::load(profile.root);
  CHECK(loaded.identity == settings.identity);
  CHECK(loaded.game_identity.at("com.example.game") == settings.game_identity.at("com.example.game"));
  CHECK(loaded.identity_for("com.example.game").fingerprint == "oculus/monterey/monterey:12/GAME/456:user/release-keys");
  CHECK_FALSE(loaded.identity_for("com.example.game").change_fingerprint.value_or(false));
  CHECK(loaded.identity_for("another.game").fingerprint == "oculus/eureka/eureka:12/GLOBAL/123:user/release-keys");
  CHECK(loaded.identity_for("another.game").change_fingerprint.value_or(false));
  CHECK(loaded.identity_for("another.game").device_id.empty());
  const auto game_env = library::launch_environment(loaded, "com.example.game");
  const auto global_env = library::launch_environment(loaded, "another.game");
  auto value = [](const std::vector<std::pair<std::string, std::string>>& env, std::string_view name) {
    for (const auto& [key, item] : env) if (key == name) return item;
    return std::string("<missing>");
  };
  CHECK(value(game_env, "VENTURE_FINGERPRINT") == "oculus/monterey/monterey:12/GAME/456:user/release-keys");
  CHECK(value(game_env, "VENTURE_ANDROID_ID") == "0123456789abcdef");
  CHECK(value(game_env, "VENTURE_WIFI_MAC") == "02:11:22:33:44:55");
  CHECK(Json::parse(value(game_env, "VENTURE_SPOOF_PROPS")).at("ro.product.model") == "Quest 2");
  CHECK(value(global_env, "VENTURE_FINGERPRINT") == "oculus/eureka/eureka:12/GLOBAL/123:user/release-keys");
  CHECK(value(global_env, "VENTURE_ANDROID_ID").empty());
  CHECK(value(global_env, "VENTURE_SPOOF_PROPS") == "{}");
  // Invalid saved identities are ignored.
  paths::atomic_write(profile.root / "settings.json",
      Json{{"identity", {{"fingerprint", "bad\nvalue"}, {"deviceId", "not-a-device-id"},
                         {"wifiMac", "bad"}, {"props", {{"ro.product.model", "bad\nvalue"}, {"ro.build.version.sdk", "99"}}},
                         {"changeFingerprintOnStart", true}}},
           {"gameIdentity", {{"com.example.game", {{"deviceId", "0123456789ABCDEF"}}}}}}.dump());
  const auto invalid = library::Settings::load(profile.root);
  CHECK(invalid.identity.fingerprint.empty());
  CHECK(invalid.identity.device_id.empty());
  CHECK(invalid.identity.wifi_mac.empty());
  CHECK(invalid.identity.props.empty());
  CHECK(invalid.identity.change_fingerprint.value_or(false));
  CHECK(invalid.game_identity.at("com.example.game").device_id.empty());
}
TEST_CASE("Spoof properties have defaults, validation and new generated values") {
  CHECK(library::default_identity_prop("ro.product.model", "eureka") == "Quest 3");
  CHECK(library::default_identity_prop("ro.product.model", "hollywood") == "Quest 2");
  CHECK(library::default_identity_prop("ro.product.device", "eureka") == "eureka");
  CHECK(library::default_identity_prop("ro.build.id", "eureka") == "Venture");
  CHECK(library::default_identity_prop("ro.build.date.utc", "eureka") == "1646092800");
  CHECK(library::valid_identity_prop_key("ro.product.model"));
  CHECK(library::valid_identity_prop_key("ro.build.date.utc"));
  CHECK_FALSE(library::valid_identity_prop_key("ro.build.version.sdk"));
  CHECK(library::valid_identity_prop_value("ro.product.model", "Quest 3"));
  CHECK_FALSE(library::valid_identity_prop_value("ro.product.model", "bad\nvalue"));
  CHECK(library::valid_identity_prop_value("ro.build.date.utc", "1700000000"));
  CHECK_FALSE(library::valid_identity_prop_value("ro.build.date.utc", "1700x"));
  const auto mac = library::random_wifi_mac();
  CHECK(library::valid_wifi_mac(mac));
  CHECK(mac != "02:00:00:00:00:00");
  CHECK((mac[1] != '1' && mac[1] != '3' && mac[1] != '5' && mac[1] != '7' && mac[1] != '9' && mac[1] != 'b' &&
         mac[1] != 'd' && mac[1] != 'f'));
  CHECK_FALSE(library::valid_wifi_mac("02:00:00:00:00"));
  for (const auto* key : {"ro.product.brand", "ro.product.manufacturer", "ro.product.model",
                          "ro.product.device", "ro.product.name", "ro.product.board", "ro.hardware",
                          "ro.build.id", "ro.build.display.id", "ro.build.host", "ro.build.user",
                          "ro.build.type", "ro.build.tags", "ro.build.version.incremental",
                          "ro.build.date.utc", "ro.serialno"}) {
    const auto value = library::random_identity_prop(key, "eureka");
    CHECK(library::valid_identity_prop_value(key, value));
  }
}
TEST_CASE("Fingerprints follow the emulated headset and randomize their build") {
  CHECK(library::device_name_for("quest3", {}) == "eureka");
  CHECK(library::device_name_for("quest2", {}) == "hollywood");
  CHECK(library::device_name_for("", "quest|quest2|eureka") == "eureka");
  CHECK(library::device_name_for("", "quest|quest2") == "hollywood");
  CHECK(library::device_name_for("", {}) == "monterey");
  const auto base = library::default_fingerprint("eureka");
  CHECK(base == "oculus/eureka/eureka:12/Venture/0:user/release-keys");
  const auto first = library::randomized_fingerprint(base);
  CHECK(first.starts_with("oculus/eureka/eureka:12/SQ3A."));
  CHECK(first.ends_with(":user/release-keys"));
  CHECK(first != base);
  const auto second = library::randomized_fingerprint(first);
  CHECK(second.starts_with("oculus/eureka/eureka:12/SQ3A."));
  CHECK(second != first);
  CHECK(second.find("Venture") == std::string::npos);
}
TEST_CASE("Android device ID follows the APK signing certificate and SSAID key") {
  Profile profile;
  const auto user_dir = profile.root / "users" / "test";
  fs::create_directories(user_dir);
  paths::atomic_write(user_dir / "settings_ssaid.key",
      "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n");
  const auto apk = profile.root / "game.apk";
  paths::atomic_write(apk, apk_with_v2_certificate("test-certificate"));
  const auto id = library::android_device_id(user_dir, apk);
  REQUIRE(id);
  CHECK(*id == "6f64b8dd9519ab7e");
  // A new key gives a new ID; no key yet is reported as unknown.
  paths::atomic_write(user_dir / "settings_ssaid.key",
      "1f1e1d1c1b1a191817161514131211100f0e0d0c0b0a09080706050403020100\n");
  const auto changed = library::android_device_id(user_dir, apk);
  REQUIRE(changed);
  CHECK(*changed != *id);
  fs::remove(user_dir / "settings_ssaid.key");
  CHECK_FALSE(library::android_device_id(user_dir, apk));
}
TEST_CASE("Mixed reality is on unless the saved settings turn it off") {
  Profile profile;
  CHECK(library::Settings::load(profile.root).passthrough);
  paths::atomic_write(profile.root / "settings.json", Json{{"mixedReality", false}}.dump());
  CHECK_FALSE(library::Settings::load(profile.root).passthrough);
  for (const auto& value : {Json(true), Json(nullptr), Json(0), Json("false"), Json::array()}) {
    paths::atomic_write(profile.root / "settings.json", Json{{"mixedReality", value}}.dump());
    CHECK(library::Settings::load(profile.root).passthrough);
  }
  // The earlier opt-in keys recorded a default-off choice; they do not turn it off now.
  for (const auto* key : {"passthrough", "steamFramePassthrough"}) {
    paths::atomic_write(profile.root / "settings.json", Json{{key, false}}.dump());
    CHECK(library::Settings::load(profile.root).passthrough);
  }
}
TEST_CASE("Mixed reality on and off survive a fresh settings load without changing other choices") {
  Profile profile;
  auto settings = library::Settings::defaults(profile.root);
  CHECK(settings.passthrough);
  settings.console = true;
  settings.controls = controls::migrate_menu_button(2);
  settings.texture_compression = 1;
  settings.game_language = "de-DE";
  for (const bool enabled : {false, true, false}) {
    settings.passthrough = enabled;
    settings.save(profile.root);
    const auto loaded = library::Settings::load(profile.root);
    const auto saved = paths::read_json(profile.root / "settings.json");
    CHECK(loaded.passthrough == enabled);
    CHECK(saved["mixedReality"] == enabled);
    CHECK_FALSE(saved.contains("passthrough"));
    CHECK_FALSE(saved.contains("steamFramePassthrough"));
    CHECK(loaded.games == settings.games);
    CHECK(loaded.console);
    CHECK(loaded.controls == settings.controls);
    CHECK(loaded.texture_compression == 1);
    CHECK(loaded.game_language == "de-DE");
  }
}
TEST_CASE("Kept Vulkan layers survive a settings round trip; separators are refused") {
  Profile profile;
  paths::atomic_write(profile.root / "settings.json",
                      Json{{"vulkanLayers", {"VK_LAYER_reshade*", "", "a,b", 3, "*foveabridge*"}}}.dump());
  auto settings = library::Settings::load(profile.root);
  CHECK(settings.vulkan_layers == std::vector<std::string>{"VK_LAYER_reshade*", "*foveabridge*"});
  settings.save(profile.root);
  CHECK(library::Settings::load(profile.root).vulkan_layers == settings.vulkan_layers);
  settings.vulkan_layers.clear();
  settings.save(profile.root);
  CHECK_FALSE(paths::read_json(profile.root / "settings.json").contains("vulkanLayers"));
}
TEST_CASE("Controls are saved globally and per game, and the old menu setting migrates once") {
  Profile profile;
  // Settings > Runtime "Menu from both stick clicks: Always" becomes the two-button menu.
  paths::atomic_write(profile.root / "settings.json", Json{{"menuButton", 1}}.dump());
  auto settings = library::Settings::load(profile.root);
  CHECK(settings.controls == controls::migrate_menu_button(1));
  CHECK_FALSE(settings.controls.empty());
  // Saved without menuButton; a later load keeps the player's edits.
  settings.controls["/interaction_profiles/valve/index_controller"].menu.mode = controls::MenuMode::off;
  settings.game_controls["1234"]["/interaction_profiles/htc/vive_controller"].rows[0][0] = controls::Inputs{"/input/menu/click"};
  settings.save(profile.root);
  const auto json = paths::read_json(profile.root / "settings.json");
  CHECK_FALSE(json.contains("menuButton"));
  const auto loaded = library::Settings::load(profile.root);
  CHECK(loaded.controls == settings.controls);
  CHECK(loaded.game_controls == settings.game_controls);
  CHECK(&loaded.controls_for("1234") == &loaded.game_controls.at("1234"));
  CHECK(&loaded.controls_for("999") == &loaded.controls);
  // Off migrates too; automatic leaves the defaults.
  paths::atomic_write(profile.root / "settings.json", Json{{"menuButton", 2}}.dump());
  CHECK(library::Settings::load(profile.root).controls == controls::migrate_menu_button(2));
  paths::atomic_write(profile.root / "settings.json", Json{{"menuButton", 0}}.dump());
  CHECK(library::Settings::load(profile.root).controls.empty());
  // A settings file that has controls ignores a stale menuButton.
  paths::atomic_write(profile.root / "settings.json", Json{{"menuButton", 1}, {"controls", Json::object()}}.dump());
  CHECK(library::Settings::load(profile.root).controls.empty());
}
TEST_CASE("DLL mod settings survive a settings round trip") {
  Profile profile;
  const Json mod_state{
      {"enabled", true},
      {"modules", {{"graphics", {{"quality", "high"}}}}}};
  paths::atomic_write(
      profile.root / "settings.json",
      Json{{"gameMods", {{"com.example.game", {{"example.mod", mod_state}}}}}}
          .dump());

  auto settings = library::Settings::load(profile.root);
  REQUIRE(settings.game_mods.contains("com.example.game"));
  CHECK(settings.game_mods.at("com.example.game")["example.mod"] == mod_state);

  settings.save(profile.root);
  const auto saved = paths::read_json(profile.root / "settings.json");
  CHECK(saved["gameMods"]["com.example.game"]["example.mod"] == mod_state);
  CHECK(library::Settings::load(profile.root).game_mods == settings.game_mods);
}
TEST_CASE("Gear VR controls and the emulated headset are saved globally and per game") {
  Profile profile;
  auto settings = library::Settings::load(profile.root);
  settings.gear_controls["/interaction_profiles/valve/index_controller"].rows[0][0] = controls::Inputs{"/input/a/click"};
  settings.game_gear_controls["1234"]["/interaction_profiles/htc/vive_controller"].rows[0][0] = controls::Inputs{"/input/menu/click"};
  settings.emulated = {"quest2", "touch"};
  settings.game_emulated["1234"] = {"questpro", ""};
  settings.game_emulated["5678"] = {"nope", "touch_pro"};
  settings.save(profile.root);
  const auto loaded = library::Settings::load(profile.root);
  CHECK(loaded.gear_controls == settings.gear_controls);
  CHECK(loaded.game_gear_controls == settings.game_gear_controls);
  CHECK(&loaded.gear_controls_for("1234") == &loaded.game_gear_controls.at("1234"));
  CHECK(&loaded.gear_controls_for("999") == &loaded.gear_controls);
  // A game's own choice wins field by field; an unknown name is dropped.
  CHECK(loaded.emulated_for("1234") == library::Settings::Emulated{"questpro", "touch"});
  CHECK(loaded.emulated_for("5678") == library::Settings::Emulated{"quest2", "touch_pro"});
  CHECK(loaded.emulated_for("999") == library::Settings::Emulated{"quest2", "touch"});
  std::map<std::string, std::string> env;
  for (const auto &[key, value] : library::launch_environment(loaded, "1234")) env[key] = value;
  CHECK(env["VENTURE_HEADSET"] == "questpro");
  CHECK(env["VENTURE_CONTROLLER"] == "touch");
  CHECK(env.contains("VENTURE_GEAR_VR_CONTROLS"));
}
TEST_CASE("The headset the Meta store is told is Quest 3 unless chosen, and loading settings applies it") {
  Profile profile;
  auto settings = library::Settings::load(profile.root);
  CHECK(settings.store_headset.empty());
  CHECK(meta::store_headset() == "EUREKA");
  settings.store_headset = "PANTHER";
  settings.save(profile.root);
  CHECK(library::Settings::load(profile.root).store_headset == "PANTHER");
  CHECK(meta::store_headset() == "PANTHER");
  paths::atomic_write(profile.root / "settings.json", Json{{"storeHeadset", "VISOR"}}.dump());
  CHECK(library::Settings::load(profile.root).store_headset.empty());
  CHECK(meta::store_headset() == "EUREKA");
}
TEST_CASE("Color key passthrough is off unless chosen and keeps a valid key color") {
  Profile profile;
  auto loaded = library::Settings::load(profile.root);
  CHECK_FALSE(loaded.color_key);
  CHECK(loaded.key_color == "FF00FF");
  paths::atomic_write(profile.root / "settings.json",
                      Json{{"passthroughColorKey", true}, {"passthroughKeyColor", "#00ff00"}}.dump());
  loaded = library::Settings::load(profile.root);
  CHECK(loaded.color_key);
  CHECK(loaded.key_color == "00ff00");
  for (const auto& bad : {Json("00ff0"), Json("GG0000"), Json(12), Json(nullptr)}) {
    paths::atomic_write(profile.root / "settings.json", Json{{"passthroughKeyColor", bad}}.dump());
    CHECK(library::Settings::load(profile.root).key_color == "FF00FF");
  }
  auto settings = library::Settings::defaults(profile.root);
  settings.color_key = true;
  settings.key_color = "0000FF";
  settings.save(profile.root);
  loaded = library::Settings::load(profile.root);
  CHECK(loaded.color_key);
  CHECK(loaded.key_color == "0000FF");
  CHECK(loaded.passthrough);
}
TEST_CASE("Color key values parse as six hex digits only") {
  CHECK(environment::parse_color_key("FF00FF") == std::array<std::uint8_t, 3>{255, 0, 255});
  CHECK(environment::parse_color_key("#99007f") == std::array<std::uint8_t, 3>{153, 0, 127});
  for (const auto* bad : {"", "#", "FF00F", "FF00FF0", "FF00FG", " FF00FF"})
    CHECK_FALSE(environment::parse_color_key(bad));
}
TEST_CASE("Hidden library entries and Show hidden survive a settings round trip") {
  Profile profile;
  auto settings = library::Settings::load(profile.root);
  CHECK(settings.hidden.empty());
  CHECK_FALSE(settings.show_hidden);
  CHECK(settings.listed("1234567890"));
  settings.hidden = {"1234567890", "com.example.import", "2345678901@abc"};
  settings.steam_skip = {"1234567890"};
  settings.save(profile.root);
  auto loaded = library::Settings::load(profile.root);
  CHECK(loaded.hidden == settings.hidden);
  CHECK(loaded.steam_skip == settings.steam_skip);  // hiding and Steam are separate choices
  CHECK_FALSE(loaded.show_hidden);
  CHECK_FALSE(loaded.listed("1234567890"));
  CHECK(loaded.listed("3456789012"));
  loaded.show_hidden = true;
  loaded.save(profile.root);
  loaded = library::Settings::load(profile.root);
  CHECK(loaded.show_hidden);
  CHECK(loaded.listed("1234567890"));
  // Malformed entries are dropped, not fatal.
  paths::atomic_write(profile.root / "settings.json",
                      Json{{"hiddenGames", Json::array({"1234567890", 5, "", std::string(65, '1'), nullptr})},
                           {"showHiddenGames", "yes"}}
                          .dump());
  loaded = library::Settings::load(profile.root);
  CHECK(loaded.hidden == std::set<std::string>{"1234567890"});
  CHECK_FALSE(loaded.show_hidden);
}
TEST_CASE("Sidebar collapsed state survives a settings round trip") {
  Profile profile;
  auto settings = library::Settings::load(profile.root);
  CHECK_FALSE(settings.sidebar_collapsed);
  settings.sidebar_collapsed = true;
  settings.save(profile.root);
  CHECK(library::Settings::load(profile.root).sidebar_collapsed);
  settings.sidebar_collapsed = false;
  settings.save(profile.root);
  CHECK_FALSE(library::Settings::load(profile.root).sidebar_collapsed);
}
TEST_CASE("Pinned game updates survive a settings round trip") {
  Profile profile;
  auto settings = library::Settings::load(profile.root);
  CHECK(settings.pinned_updates.empty());
  settings.pinned_updates = {"26291709480509388", "2448060205267927"};
  settings.save(profile.root);
  const auto loaded = library::Settings::load(profile.root);
  CHECK(loaded.pinned_updates == std::set<std::string>{"26291709480509388", "2448060205267927"});
}
TEST_CASE("Meta Store developer posts parse from storefront HTML and GraphQL responses") {
  const std::string html = R"({"label":"MDCAppStoreV2ParityAppDevposts_app","data":{"id":"26291709480509388",)"
                           R"("grouping":{"posts":{"count_up_to":3,"nodes":[)"
                           R"({"id":"1125297213670110","title":"Patch 2","publish_time":1795554000,)"
                           R"("tile_landscape_image":{"uri":"https://scontent-dfw5-1.oculuscdn.com/v/t64/a.webp"}},)"
                           R"({"id":"1291259603205685","title":"Update 1","publish_time":1796332500,)"
                           R"("tile_landscape_image":{"uri":"https://scontent-dfw6-1.oculuscdn.com/v/t64/b.webp"}})"
                           R"(]}}})";
  const auto posts = meta::parse_developer_posts_from_page(html);
  REQUIRE(posts.size() == 2);
  CHECK(posts[0].id == "1291259603205685");
  CHECK(posts[0].title == "Update 1");
  CHECK(posts[0].publish_time == 1796332500);
  CHECK(posts[0].url() == "https://www.meta.com/experiences/app/developer-post/1291259603205685/");
  CHECK(posts[1].id == "1125297213670110");

  const Json reply = Json::parse(R"({
    "data": {
      "post": {
        "id": "1291259603205685",
        "title": "H3VR2 - Update 1 is now LIVE!!!",
        "publish_time": 1796332500,
        "body_text_with_markdown": "Greetings!\n\n- New gun\n- Economy rebalance",
        "organization": { "builder_profile": { "name": "RUST LTD." } }
      }
    }
  })");
  const auto full = meta::parse_developer_post_response(reply);
  CHECK(full.id == "1291259603205685");
  CHECK(full.author == "RUST LTD.");
  CHECK(full.body_markdown.find("New gun") != std::string::npos);
}
TEST_CASE("SteamVR runtime manifests are recognised by path, link or contents") {
  CHECK(environment::steamvr_manifest("/home/u/.local/share/Steam/steamapps/common/SteamVR/steamxr_linux64.json", ""));
  CHECK(environment::steamvr_manifest("/home/u/.config/openxr/1/active_runtime.json /x/SteamVR/steamxr_linux64.json", ""));
  CHECK(environment::steamvr_manifest("/tmp/active_runtime.json",
                                      R"({"runtime":{"library_path":"../bin/linux64/vrclient.so","name":"SteamVR"}})"));
  CHECK_FALSE(environment::steamvr_manifest("/usr/share/openxr/1/openxr_monado.json",
                                            R"({"runtime":{"library_path":"../../../lib/libopenxr_monado.so"}})"));
  CHECK_FALSE(environment::steamvr_manifest("/home/u/.config/openxr/1/active_runtime.json",
                                            R"({"runtime":{"name":"WiVRn","library_path":"libopenxr_wivrn.so"}})"));
}
TEST_CASE("A runtime manifest's library resolves beside the manifest") {
  const std::string manifest = "/nonexistent/SteamVR/steamxr_linux64.json";
  CHECK(environment::steamvr_library(manifest, R"({"runtime":{"library_path" : "bin/linux64/vrclient.so"}})") ==
        "/nonexistent/SteamVR/bin/linux64/vrclient.so");
  CHECK(environment::steamvr_library(manifest, R"({"runtime":{"library_path":"/opt/x/libxr.so"}})") ==
        "/opt/x/libxr.so");
  CHECK(environment::steamvr_library(manifest, R"({"runtime":{"name":"none"}})").empty());
}
