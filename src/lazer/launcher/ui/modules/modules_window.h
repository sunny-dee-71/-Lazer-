#pragma once

#include "common/paths.h"
#include "launcher/ui/style.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace venture::launcher::ui::modules {

class ModulesWindow {
public:
  ~ModulesWindow();

  bool open(const fs::path& install, const std::string& app_id,
            const std::string& package, float scale,
            const std::function<void(bool)>& load_fonts, std::string* error);
  void close();
  void raise() const;
  bool is_open() const;
  bool is_open_for(std::string_view package) const;
  ImGuiContext* context() const;
  bool process_event(SDL_Event& event);
  bool take_close_request();
  void render(const std::function<void()>& draw_content);

  const fs::path& install() const;
  const std::string& app_id() const;
  const std::string& package() const;

private:
  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  ImGuiContext* context_ = nullptr;
  ImGuiContext* main_context_ = nullptr;
  std::unique_ptr<ImFontAtlas> window_font_atlas_;
  int window_font_frame_count_ = 0;
  ui::Fonts main_fonts_;
  ui::Fonts window_fonts_;
  bool window_fonts_loaded_ = false;
  bool close_requested_ = false;
  fs::path install_;
  std::string app_id_;
  std::string package_;
};

}  // namespace venture::launcher::ui::modules
