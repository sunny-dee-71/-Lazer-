#include "lazer/launcher/ui/modules/modules_tab.h"
#include "lazer/launcher/ui/modules/modules_window.h"

namespace venture::launcher {
using namespace ui;
using namespace i18n::markers;

void App::draw_mods(const fs::path& install, const std::string& app_id,
                    const std::string& package, float bw) {
  const auto& m = mods_summary(package, install);
  const bool running =
      (running_.contains(app_id) && running_[app_id].process.active()) ||
      options_.smoke_view == "running";
  Json& game = settings_.game_mods[package];
  if (!game.is_object()) game = Json::object();
  auto state_for = [&](std::string_view id, bool default_enabled) -> Json& {
    Json& state = game[std::string(id)];
    if (!state.is_object()) state = Json::object();
    if (!field(state, "enabled").is_boolean())
      state["enabled"] = default_enabled;
    if (!field(state, "modules").is_object())
      state["modules"] = Json::object();
    return state;
  };
  auto save = [&] { action([this] { save_settings(); }); };
  const auto& installed_dlls = modules_tab_->installed(data_, package);

  ImGui::PushID(package.c_str());
  std::vector<const lazer::mods::Installed*> ordered_mods;
  ordered_mods.reserve(installed_dlls.size());
  for (const auto& installed : installed_dlls)
    ordered_mods.push_back(&installed);
  std::ranges::sort(ordered_mods, [](const auto* a, const auto* b) {
    const std::string a_name =
        a->manifest ? a->manifest->name : paths::utf8(a->file.filename());
    const std::string b_name =
        b->manifest ? b->manifest->name : paths::utf8(b->file.filename());
    if (a_name != b_name) return a_name < b_name;
    return a->file.filename() < b->file.filename();
  });

  const char* tab_items[]{"Install Mods", "Modules"};
  ImGuiStorage* storage = ImGui::GetStateStorage();
  const ImGuiID selection_id = ImGui::GetID("selected-mods-main-tab");
  int selected = storage->GetInt(selection_id, 0);
  if (selected < 0 || selected >= 2) selected = 0;
  tabs("mods-main-tabs", tab_items, 2, &selected, bw);
  storage->SetInt(selection_id, selected);
  int install_tab = storage->GetInt(ImGui::GetID("install-mods-tab"), 0);
  if (install_tab < 0 || install_tab >= 2) install_tab = 0;
  if (selected == 0) {
    const char* install_items[]{"OBB", "DLL & JS Mods"};
    tabs("install-mods-tabs", install_items, 2, &install_tab, bw);
    storage->SetInt(ImGui::GetID("install-mods-tab"), install_tab);
  }
  gap(16);

  if (selected == 0 && install_tab == 0) {
    Json& obb = state_for("lazer.obb-overrides", true);
    bool obb_enabled = field(obb, "enabled").get<bool>();
    const std::string obb_status =
        m.active ? std::format("{} matching file{}", m.active, m.active == 1 ? "" : "s")
                 : (m.unused ? std::format("{} unused file{}", m.unused, m.unused == 1 ? "" : "s")
                             : "No replacement files");
    begin_card("obb-replacements", bw);
    text(fonts().semibold, kTitle, color::text, "OBB replacements");
    gap(4);
    text(fonts().regular, kSmall, color::text2,
         "Replace game data files with files from this game's OBB mods folder.");
    gap(12);
    setting_row("OBB replacements", obb_status, s(44), s(24), [&] {
      if (toggle("obb-enabled", &obb_enabled)) {
        obb["enabled"] = obb_enabled;
        save();
      }
    });
    gap(8);
    if (button("Open OBB folder##mods", icons::folder, Tone::secondary,
               {button_width("Open OBB folder", icons::folder), s(38)}))
      action([&] {
        auto folder = mods_dir(data_, package);
        fs::create_directories(folder);
        open_folder(folder);
        mods_.erase(package);
      });
    end_card();
  } else if (selected == 0) {
    if (ordered_mods.empty()) {
      text(fonts().semibold, kBody, color::text, "No mods installed.");
      text(fonts().regular, kSmall, color::text2,
           "Add a compatible DLL or Frida script-only mod to this game's mods folder.");
    }
    for (const auto* installed : ordered_mods) {
      ImGui::PushID(paths::utf8(installed->file.filename()).c_str());
      begin_card("dll-mod", bw, {20, 8});
      if (!installed->manifest) {
        text(fonts().semibold, kBody, color::text,
             paths::utf8(installed->file.filename()));
        text(fonts().regular, kSmall, color::warning, installed->error);
        end_card();
        gap(12);
        ImGui::PopID();
        continue;
      }
      const auto& manifest = *installed->manifest;
      if (manifest.package != package) {
        text(fonts().semibold, kBody, color::text, manifest.name);
        text(fonts().regular, kSmall, color::warning,
             "Targets a different APK package: " + manifest.package);
        end_card();
        gap(12);
        ImGui::PopID();
        continue;
      }
      Json& mod = state_for(manifest.id, false);
      bool mod_enabled = field(mod, "enabled").get<bool>();
      setting_row(manifest.name, "", s(44), s(24), [&] {
        if (toggle("mod-enabled", &mod_enabled)) {
          mod["enabled"] = mod_enabled;
          save();
        }
      });
      if (!manifest.frida.scripts.empty()) {
        gap(8);
        text(fonts().semibold, kSmall, color::text,
             std::format("Frida scripts ({})", manifest.frida.scripts.size()));
        for (const auto& script : manifest.frida.scripts)
          text(fonts().regular, kSmall, color::text2,
               script.name + " - " + script.path);
        if (!installed->frida_error.empty())
          text(fonts().regular, kSmall, color::warning,
               "Frida script validation failed: " + installed->frida_error);
        else if (!mod_enabled)
          text(fonts().regular, kSmall, color::text3,
               "Scripts will not load while this mod is disabled.");
        else if (!manifest.frida.enabled)
          text(fonts().regular, kSmall, color::text3,
               "Scripts are disabled in the manifest.");
        else
          text(fonts().regular, kSmall, color::text3,
               "Execution requires a configured Frida JavaScript runtime backend.");
      }
      end_card();
      gap(12);
      ImGui::PopID();
    }
    if (button("Open mods folder##mods", icons::folder, Tone::secondary,
               {button_width("Open mods folder", icons::folder), s(38)}))
      action([&] {
        auto folder = lazer::mods::dll_mods_dir(data_, package);
        fs::create_directories(folder);
        open_folder(folder);
        modules_tab_->invalidate(package);
        mods_.erase(package);
      });
  } else {
    // MODULES-TAB: hand the page and pop-out actions to the feature component.
    modules_tab_->draw(
        installed_dlls, game, package, running,
        modules_window_->is_open_for(package),
        [this, &install, &app_id, &package] {
          open_modules_window(install, app_id, package);
        },
        [this] { modules_window_->raise(); },
        [this] { close_modules_window(); }, save);
  }
  ImGui::PopID();
}

}  // namespace venture::launcher
