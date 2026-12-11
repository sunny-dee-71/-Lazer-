#include "lazer/launcher/ui/modules/modules_tab.h"

#include "common/system_fonts.h"
#include "launcher/ui/style.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>

namespace venture::launcher::ui::modules {
namespace {

std::string stable_keybind_name(ImGuiKey key) {
  if (key >= ImGuiKey_0 && key <= ImGuiKey_9)
    return std::string(1, char('0' + key - ImGuiKey_0));
  if (key >= ImGuiKey_A && key <= ImGuiKey_Z)
    return std::string(1, char('A' + key - ImGuiKey_A));
  if (key >= ImGuiKey_F1 && key <= ImGuiKey_F24)
    return std::format("F{}", 1 + key - ImGuiKey_F1);
  if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9)
    return std::format("Keypad{}", key - ImGuiKey_Keypad0);
  switch (key) {
    case ImGuiKey_Tab: return "Tab";
    case ImGuiKey_LeftArrow: return "Left";
    case ImGuiKey_RightArrow: return "Right";
    case ImGuiKey_UpArrow: return "Up";
    case ImGuiKey_DownArrow: return "Down";
    case ImGuiKey_PageUp: return "PageUp";
    case ImGuiKey_PageDown: return "PageDown";
    case ImGuiKey_Home: return "Home";
    case ImGuiKey_End: return "End";
    case ImGuiKey_Insert: return "Insert";
    case ImGuiKey_Delete: return "Delete";
    case ImGuiKey_Backspace: return "Backspace";
    case ImGuiKey_Space: return "Space";
    case ImGuiKey_Enter: return "Enter";
    case ImGuiKey_Apostrophe: return "Apostrophe";
    case ImGuiKey_Comma: return "Comma";
    case ImGuiKey_Minus: return "Minus";
    case ImGuiKey_Period: return "Period";
    case ImGuiKey_Slash: return "Slash";
    case ImGuiKey_Semicolon: return "Semicolon";
    case ImGuiKey_Equal: return "Equal";
    case ImGuiKey_LeftBracket: return "LeftBracket";
    case ImGuiKey_Backslash: return "Backslash";
    case ImGuiKey_RightBracket: return "RightBracket";
    case ImGuiKey_GraveAccent: return "GraveAccent";
    case ImGuiKey_CapsLock: return "CapsLock";
    case ImGuiKey_ScrollLock: return "ScrollLock";
    case ImGuiKey_NumLock: return "NumLock";
    case ImGuiKey_PrintScreen: return "PrintScreen";
    case ImGuiKey_Pause: return "Pause";
    case ImGuiKey_KeypadDecimal: return "KeypadDecimal";
    case ImGuiKey_KeypadDivide: return "KeypadDivide";
    case ImGuiKey_KeypadMultiply: return "KeypadMultiply";
    case ImGuiKey_KeypadSubtract: return "KeypadSubtract";
    case ImGuiKey_KeypadAdd: return "KeypadAdd";
    case ImGuiKey_KeypadEnter: return "KeypadEnter";
    case ImGuiKey_KeypadEqual: return "KeypadEqual";
    case ImGuiKey_AppBack: return "AppBack";
    case ImGuiKey_AppForward: return "AppForward";
    case ImGuiKey_Oem102: return "Oem102";
    default: return {};
  }
}

}

float ModulesTab::animate_opacity(ImGuiID id, float target) {
  auto& context_states = opacity_states_[ImGui::GetCurrentContext()];
  const int frame = ImGui::GetFrameCount();
  auto [it, inserted] =
      context_states.try_emplace(id, OpacityState{target, frame});
  if (!inserted && it->second.frame != frame) {
    const float k = 1 - std::exp(-14.0f * ImGui::GetIO().DeltaTime);
    it->second.value += (target - it->second.value) * k;
    if (std::abs(target - it->second.value) < 0.001f)
      it->second.value = target;
    it->second.frame = frame;
  }
  return it->second.value;
}

namespace {

void begin_card(const char* id, float width, ImVec2 padding,
                ImU32 background = color::surface) {
  ImGui::PushStyleColor(ImGuiCol_ChildBg, background);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      {ui::s(padding.x), ui::s(padding.y)});
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui::s(12));
  ImGui::BeginChild(id, {width, 0},
                    ImGuiChildFlags_AlwaysUseWindowPadding |
                        ImGuiChildFlags_AutoResizeY,
                    ImGuiWindowFlags_NoScrollbar |
                        ImGuiWindowFlags_NoScrollWithMouse);
}

void end_card() {
  ImGui::EndChild();
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor();
}

template <class Control>
void setting_row(std::string_view title, float control_width,
                float control_height, Control control) {
  const float available = ImGui::GetContentRegionAvail().x;
  const float label_width =
      std::max(ui::s(120), available - control_width - ui::s(24));
  constexpr float row_padding = 12;
  const float spacing = ImGui::GetStyle().ItemSpacing.y;
  const ImVec2 start = ImGui::GetCursorPos();
  const ImVec2 screen = ImGui::GetCursorScreenPos();
  const auto label = ui::ellipsize(ui::fonts().regular, ui::kBody, title,
                                   label_width);
  const float row_height =
      std::max({ui::measure(ui::fonts().regular, ui::kBody, label).y,
                control_height, ui::s(38)});
  ui::draw_text(ImGui::GetWindowDrawList(), ui::fonts().regular, ui::kBody,
                {std::round(screen.x),
                 ui::text_y(ui::fonts().regular, ui::kBody,
                            screen.y + ui::s(row_padding), row_height)},
                color::text, label);
  ImGui::SetCursorPos(
      {start.x + available - control_width,
       start.y + ui::s(row_padding) + (row_height - control_height) * 0.5f});
  ImGui::BeginGroup();
  control();
  ImGui::EndGroup();
  ImGui::SetCursorPos(
      {start.x, start.y + ui::s(row_padding) + row_height +
                    ui::s(row_padding) - spacing});
  ImGui::Dummy({0, 0});
}

bool is_modifier(ImGuiKey key) {
  return key == ImGuiKey_LeftCtrl || key == ImGuiKey_RightCtrl ||
         key == ImGuiKey_LeftShift || key == ImGuiKey_RightShift ||
         key == ImGuiKey_LeftAlt || key == ImGuiKey_RightAlt ||
         key == ImGuiKey_LeftSuper || key == ImGuiKey_RightSuper;
}

}  // namespace

void ModulesTab::load_fonts() {
  ImFontAtlas* atlas = ImGui::GetIO().Fonts;
  if (const auto found = mono_fonts_by_atlas_.find(atlas);
      found != mono_fonts_by_atlas_.end()) {
    mono_fonts_[ImGui::GetCurrentContext()] = found->second;
    return;
  }

  std::string path;
#ifdef _WIN32
  for (const char* candidate : {"C:/Windows/Fonts/CascadiaMono.ttf",
                                "C:/Windows/Fonts/consola.ttf"}) {
    std::error_code ec;
    if (std::filesystem::exists(candidate, ec)) {
      path = candidate;
      break;
    }
  }
#else
  path = system_fonts::fontconfig_file(
      "JetBrains Mono,Consolas,Noto Sans Mono,monospace:style=Regular");
#endif
  ImFont* mono_font = nullptr;
  if (!path.empty())
    mono_font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(),
                                                         ui::kBody);
  mono_fonts_by_atlas_[atlas] = mono_font;
  mono_fonts_[ImGui::GetCurrentContext()] = mono_font;
}

void ModulesTab::clear_capture() { key_capture_.clear(); }

void ModulesTab::forget_context(ImGuiContext* context) {
  opacity_states_.erase(context);
  mono_fonts_.erase(context);
  ui::forget_context_animations(context);
}

const std::vector<lazer::mods::Installed>& ModulesTab::installed(
    const fs::path& data, std::string_view package) {
  auto& cache = dll_cache_[std::string(package)];
  const std::uint64_t now = SDL_GetTicks();
  if (cache.checked && now - cache.checked_at < 2000) return cache.installed;
  cache.checked = true;
  cache.checked_at = now;
  cache.installed = lazer::mods::scan(lazer::mods::dll_mods_dir(data, package));
  return cache.installed;
}

void ModulesTab::invalidate(std::string_view package) {
  dll_cache_.erase(std::string(package));
}

void ModulesTab::draw(const std::vector<lazer::mods::Installed>& installed,
                      Json& game, std::string_view package, bool running,
                      bool popped_out,
                      const std::function<void()>& open_window,
                      const std::function<void()>& raise_window,
                      const std::function<void()>& dock_window,
                      const std::function<void()>& save) {
  const float width = ImGui::GetContentRegionAvail().x;
  if (popped_out) {
    begin_card("modules-popout-status", width, {20, 18});
    ui::text(ui::fonts().semibold, ui::kTitle, color::text,
             "Modules are in a separate window");
    ui::gap(4);
    ui::text(ui::fonts().regular, ui::kSmall, color::text2,
             "Module controls for this game are currently open in the Lazer Modules window.");
    ui::gap(12);
    const float forward_width = ui::button_width("Bring modules window forward");
    if (ui::button("Bring modules window forward", ui::icons::view,
                   ui::Tone::secondary, {forward_width, ui::s(38)}))
      raise_window();
    ImGui::SameLine();
    if (ui::button("Dock modules here", 0, ui::Tone::ghost,
                   {ui::button_width("Dock modules here"), ui::s(38)}))
      dock_window();
    end_card();
    return;
  }

  if (ui::button("Pop out modules", ui::icons::view, ui::Tone::secondary,
                 {ui::button_width("Pop out modules", ui::icons::view),
                  ui::s(38)}))
    open_window();
  ui::gap(14);
  draw_modules(installed, game, package, running, true, save);
}

void ModulesTab::draw_window(const std::vector<lazer::mods::Installed>& installed,
                             Json& game, std::string_view package,
                             bool running,
                             const std::function<void()>& save) {
  draw_modules(installed, game, package, running, false, save);
}

void ModulesTab::draw_modules(
    const std::vector<lazer::mods::Installed>& installed, Json& game,
    std::string_view package, bool running, bool show_description,
    const std::function<void()>& save) {
  if (!game.is_object()) game = Json::object();
  auto state_for = [&](std::string_view id) -> Json& {
    Json& state = game[std::string(id)];
    if (!state.is_object()) state = Json::object();
    if (!state["enabled"].is_boolean()) state["enabled"] = false;
    if (!state["modules"].is_object()) state["modules"] = Json::object();
    return state;
  };

  if (show_description) {
    ui::text(ui::fonts().regular, ui::kSmall, color::text2,
             "Module toggles and settings apply live. Enabling or disabling a mod requires a game restart.");
    if (running)
      ui::text(
          ui::fonts().regular, ui::kSmall, color::text3,
          "Shader overrides take effect as the game records command buffers; previously recorded buffers are unchanged.");
    ui::gap(14);
  }
  ImFont* mono_font = ui::fonts().regular;
  if (const auto found = mono_fonts_.find(ImGui::GetCurrentContext());
      found != mono_fonts_.end() && found->second)
    mono_font = found->second;

  std::vector<const lazer::mods::Installed*> ordered;
  ordered.reserve(installed.size());
  for (const auto& entry : installed)
    if (entry.manifest && entry.manifest->package == package &&
        (!entry.manifest->modules.empty() ||
         !entry.manifest->frida.scripts.empty()))
      ordered.push_back(&entry);
  std::ranges::sort(ordered, [](const auto* a, const auto* b) {
    if (a->manifest->name != b->manifest->name)
      return a->manifest->name < b->manifest->name;
    return a->manifest->id < b->manifest->id;
  });

  if (ordered.empty()) {
    ui::text(ui::fonts().semibold, ui::kBody, color::text,
             "No module or Frida script controls available");
    ui::text(ui::fonts().regular, ui::kSmall, color::text2,
             "DLL module controls appear here; script-only mods are managed in the Install Mods tab.");
    return;
  }

  ImGui::PushID(std::string(package).c_str());
  for (const auto* entry : ordered) {
    const auto& manifest = *entry->manifest;
    ImGui::PushID(manifest.id.c_str());
    Json& mod = state_for(manifest.id);
    const bool mod_enabled = mod["enabled"].get<bool>();

    begin_card("module-mod-card", ImGui::GetContentRegionAvail().x,
               {20, 18});
    ui::text(ui::fonts().semibold, ui::kTitle, color::text, manifest.name);
    ui::gap(10);

    for (const auto& module : manifest.modules) {
      ImGui::PushID(module.id.c_str());
      Json& module_state = mod["modules"][module.id];
      if (!module_state.is_object()) module_state = Json::object();
      if (!module_state["enabled"].is_boolean())
        module_state["enabled"] = true;
      bool module_enabled = module_state["enabled"].get<bool>();
      const float alpha = animate_opacity(
          ImGui::GetID("module-opacity"),
          mod_enabled && module_enabled ? 1.0f : 0.55f);

      ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
      ImGui::PushStyleVar(ImGuiStyleVar_DisabledAlpha, 1.0f);
      ImGui::PushStyleColor(ImGuiCol_ChildBg, color::surface_hi);
      ImGui::PushStyleColor(ImGuiCol_Border, color::stroke);
      ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, ui::s(1));
      ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui::s(10));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                          {ui::s(16), ui::s(12)});
      ImGui::BeginChild(
          "module-box", {0, 0},
          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
              ImGuiChildFlags_AlwaysUseWindowPadding);

      setting_row(module.name, ui::s(44), ui::s(24), [&] {
        ImGui::BeginDisabled(!mod_enabled);
        if (ui::toggle("module-enabled", &module_enabled)) {
          module_state["enabled"] = module_enabled;
          save();
        }
        ImGui::EndDisabled();
      });

      if (module_enabled) {
        if (!module.description.empty())
          ui::text(ui::fonts().regular, ui::kSmall, color::text2,
                   module.description);
        if (!module.settings.empty()) {
          ui::gap(4);
          ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                              {ui::s(14), 0});
          ImGui::BeginChild(
              "module-settings", {0, 0},
              ImGuiChildFlags_AutoResizeY |
                  ImGuiChildFlags_AlwaysUseWindowPadding,
              ImGuiWindowFlags_NoBackground);
          const float settings_width = ImGui::GetContentRegionAvail().x;
          const Json values = lazer::mods::module_values(module, module_state);
          for (const auto& setting : module.settings) {
            if (setting.type == lazer::mods::SettingType::dropdown) {
              std::vector<const char*> labels;
              labels.reserve(setting.choices.size());
              int selected = 0;
              const std::string current =
                  values.at(setting.id).get<std::string>();
              for (std::size_t i = 0; i < setting.choices.size(); ++i) {
                labels.push_back(setting.choices[i].label.c_str());
                if (setting.choices[i].id == current)
                  selected = static_cast<int>(i);
              }
              const float width = ui::dropdown_width(
                  "", labels.data(), static_cast<int>(labels.size()));
              setting_row(setting.name, width, ui::s(38), [&] {
                ImGui::BeginDisabled(!mod_enabled);
                if (ui::dropdown(setting.id.c_str(), "", labels.data(),
                                 static_cast<int>(labels.size()), &selected,
                                 width)) {
                  module_state[setting.id] =
                      setting.choices[static_cast<std::size_t>(selected)].id;
                  save();
                }
                ImGui::EndDisabled();
              });
            } else if (setting.type == lazer::mods::SettingType::slider) {
              float value =
                  static_cast<float>(values.at(setting.id).get<double>());
              const float minimum = static_cast<float>(setting.minimum);
              const float maximum = static_cast<float>(setting.maximum);
              const float width =
                  std::min(settings_width * 0.68f, ui::s(420));
              setting_row(setting.name, width, ui::s(40), [&] {
                ImGui::BeginDisabled(!mod_enabled);
                const float value_width = ui::s(58);
                ImGui::SetNextItemWidth(
                    std::max(ui::s(90), width - value_width - ui::s(10)));
                if (ImGui::SliderFloat(setting.id.c_str(), &value, minimum,
                                       maximum, "")) {
                  const double steps = std::round(
                      (double(value) - setting.minimum) / setting.step);
                  module_state[setting.id] = std::clamp(
                      setting.minimum + steps * setting.step,
                      setting.minimum, setting.maximum);
                }
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                  save();
                }
                ImGui::SameLine(0, ui::s(10));
                ImGui::PushFont(mono_font);
                ImGui::Text("%.2f", double(value));
                ImGui::PopFont();
                ImGui::EndDisabled();
              });
            } else if (setting.type == lazer::mods::SettingType::toggle) {
              bool value = values.at(setting.id).get<bool>();
              setting_row(setting.name, ui::s(44), ui::s(24), [&] {
                ImGui::BeginDisabled(!mod_enabled);
                if (ui::toggle(setting.id.c_str(), &value)) {
                  module_state[setting.id] = value;
                  save();
                }
                ImGui::EndDisabled();
              });
            } else {
              const std::string capture_id =
                  manifest.id + ":" + module.id + ":" + setting.id;
              bool capturing = key_capture_ == capture_id;
              if (capturing) {
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                  key_capture_.clear();
                  capturing = false;
                } else {
                  const auto& io = ImGui::GetIO();
                  for (int code = ImGuiKey_NamedKey_BEGIN;
                       code < ImGuiKey_NamedKey_END; ++code) {
                    const auto key = static_cast<ImGuiKey>(code);
                    if (key == ImGuiKey_Escape || is_modifier(key) ||
                        !ImGui::IsKeyPressed(key, false))
                      continue;
                    const std::string name = stable_keybind_name(key);
                    if (name.empty()) continue;
                    std::string binding;
                    if (io.KeyCtrl) binding += "Ctrl+";
                    if (io.KeyAlt) binding += "Alt+";
                    if (io.KeyShift) binding += "Shift+";
                    if (io.KeySuper) binding += "Super+";
                    binding += name;
                    module_state[setting.id] = binding;
                    save();
                    key_capture_.clear();
                    capturing = false;
                    break;
                  }
                }
              }
              const std::string current =
                  values.at(setting.id).get<std::string>();
              const std::string label =
                  capturing ? "Press a key..." :
                  current.empty() ? "Set key" : current;
              const float width = std::max(
                  ui::s(130), ui::button_width(label));
              setting_row(setting.name, width, ui::s(38), [&] {
                ImGui::BeginDisabled(!mod_enabled);
                const std::string button_id =
                    label + "##keybind-" + setting.id;
                if (ui::button(button_id.c_str(), 0, ui::Tone::secondary,
                               {width, ui::s(38)}))
                  key_capture_ = capture_id;
                ImGui::EndDisabled();
              });
            }
          }
          ImGui::EndChild();
          ImGui::PopStyleVar();
        }
      }

      ImGui::EndChild();
      ImGui::PopStyleVar(3);
      ImGui::PopStyleColor(2);
      ImGui::PopStyleVar(2);
      ui::gap(10);
      ImGui::PopID();
    }

    if (!manifest.frida.scripts.empty()) {
      ui::gap(4);
      ui::text(ui::fonts().semibold, ui::kBody, color::text, "Frida scripts");
      if (!manifest.frida.enabled) {
        ui::text(ui::fonts().regular, ui::kSmall, color::text3,
                 "Frida scripts are disabled in this mod's manifest.");
      } else {
        ui::text(ui::fonts().regular, ui::kSmall, color::text3,
                 "Toggles call each script's enable() or disable() method live when a runtime backend is configured.");
        for (const auto& script : manifest.frida.scripts) {
          ImGui::PushID(script.path.c_str());
          Json& script_states = mod["fridaScripts"];
          if (!script_states.is_object())
            script_states = Json::object();
          Json& saved_enabled = script_states[script.path];
          if (!saved_enabled.is_boolean())
            saved_enabled = script.enabled;
          bool script_enabled = saved_enabled.get<bool>();

          setting_row(script.name, ui::s(44), ui::s(24), [&] {
            ImGui::BeginDisabled(!mod_enabled);
            if (ui::toggle("frida-script-enabled", &script_enabled)) {
              saved_enabled = script_enabled;
              save();
            }
            ImGui::EndDisabled();
          });
          ui::text(ui::fonts().regular, ui::kSmall, color::text2,
                   script.path);
          if (!script.description.empty())
            ui::text(ui::fonts().regular, ui::kSmall, color::text3,
                     script.description);
          ImGui::PopID();
        }
      }
      ui::text(ui::fonts().regular, ui::kSmall, color::text3,
               "Execution requires a configured Frida JavaScript runtime backend.");
    }
    end_card();
    ui::gap(12);
    ImGui::PopID();
  }
  ImGui::PopID();
}

}  // namespace venture::launcher::ui::modules
