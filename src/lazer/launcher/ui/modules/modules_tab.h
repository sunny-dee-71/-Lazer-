#pragma once

#include "lazer/common/mods.h"

#include <imgui.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace venture::launcher::ui::modules {

class ModulesTab {
public:
  void load_fonts();
  void clear_capture();
  void forget_context(ImGuiContext* context);
  const std::vector<lazer::mods::Installed>& installed(const fs::path& data,
                                                std::string_view package);
  void invalidate(std::string_view package);
  void draw(const std::vector<lazer::mods::Installed>& installed, Json& game,
            std::string_view package, bool running, bool popped_out,
            const std::function<void()>& open_window,
            const std::function<void()>& raise_window,
            const std::function<void()>& dock_window,
            const std::function<void()>& save);
  void draw_window(const std::vector<lazer::mods::Installed>& installed, Json& game,
                   std::string_view package, bool running,
                   const std::function<void()>& save);

private:
  struct OpacityState {
    float value;
    int frame;
  };
  float animate_opacity(ImGuiID id, float target);
  void draw_modules(const std::vector<lazer::mods::Installed>& installed, Json& game,
                    std::string_view package, bool running,
                    bool show_description,
                    const std::function<void()>& save);

  std::unordered_map<ImGuiContext*,
                     std::unordered_map<ImGuiID, OpacityState>>
      opacity_states_;
  std::unordered_map<ImGuiContext*, ImFont*> mono_fonts_;
  std::unordered_map<ImFontAtlas*, ImFont*> mono_fonts_by_atlas_;
  struct DllCache {
    bool checked = false;
    std::uint64_t checked_at = 0;
    std::vector<lazer::mods::Installed> installed;
  };
  std::map<std::string, DllCache, std::less<>> dll_cache_;
  std::string key_capture_;
};

}  // namespace venture::launcher::ui::modules
