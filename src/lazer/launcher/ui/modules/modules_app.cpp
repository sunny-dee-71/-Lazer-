#include "launcher/app.h"

#include "lazer/launcher/ui/modules/modules_tab.h"
#include "lazer/launcher/ui/modules/modules_window.h"
#include "launcher/ui/style.h"

namespace venture::launcher {

// MODULES-TAB: app hooks delegate the page's window lifecycle to this feature.
bool App::open_modules_window(const fs::path& install,
                              const std::string& app_id,
                              const std::string& package) {
  if (modules_window_->is_open() &&
      !modules_window_->is_open_for(package)) {
    modules_tab_->forget_context(modules_window_->context());
    modules_window_->close();
    modules_tab_->clear_capture();
  }
  std::string message;
  ImGuiContext* created_context = nullptr;
  if (!modules_window_->open(
          install, app_id, package, scale_,
          [this, &created_context](bool load_base_fonts) {
            created_context = ImGui::GetCurrentContext();
            if (load_base_fonts) ui::load_fonts();
            modules_tab_->load_fonts();
          },
          &message)) {
    modules_tab_->forget_context(created_context);
    error(message);
    return false;
  }
  return true;
}

void App::close_modules_window() {
  modules_tab_->forget_context(modules_window_->context());
  modules_window_->close();
  modules_tab_->clear_capture();
}

void App::render_modules_window() {
  if (!modules_window_->is_open()) return;
  const std::string& package = modules_window_->package();
  const auto& installed = modules_tab_->installed(data_, package);
  Json& game = settings_.game_mods[package];
  const std::string& app_id = modules_window_->app_id();
  const bool running =
      (running_.contains(app_id) && running_[app_id].process.active()) ||
      options_.smoke_view == "running";
  modules_window_->render([&] {
    modules_tab_->draw_window(installed, game, package, running,
                              [this] {
                                action([this] { save_settings(); });
                              });
  });
}

}  // namespace venture::launcher
