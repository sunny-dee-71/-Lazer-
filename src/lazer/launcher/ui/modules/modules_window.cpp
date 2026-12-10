#include "lazer/launcher/ui/modules/modules_window.h"

#include "launcher/ui/style.h"

#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <imgui_internal.h>

#include <string_view>

namespace venture::launcher::ui::modules {

ModulesWindow::~ModulesWindow() { close(); }

bool ModulesWindow::open(const fs::path& install, const std::string& app_id,
                         const std::string& package, float scale,
                         const std::function<void(bool)>& load_fonts,
                         std::string* error) {
  if (is_open_for(package)) {
    raise();
    return true;
  }
  close();

  window_ = SDL_CreateWindow(
      "Lazer - Modules", 920, 760,
      SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window_) {
    if (error)
      *error = std::string("Could not open the Modules window: ") +
               SDL_GetError();
    return false;
  }
  SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED,
                        SDL_WINDOWPOS_CENTERED);
  renderer_ = SDL_CreateRenderer(window_, nullptr);
  if (!renderer_) {
    if (error)
      *error = std::string("Could not create the Modules window renderer: ") +
               SDL_GetError();
    SDL_DestroyWindow(window_);
    window_ = nullptr;
    return false;
  }
  SDL_SetRenderVSync(renderer_, 0);

  main_context_ = ImGui::GetCurrentContext();
  main_fonts_ = ui::fonts();
  if (!window_font_atlas_)
    window_font_atlas_ = std::make_unique<ImFontAtlas>();
  context_ = ImGui::CreateContext(window_font_atlas_.get());
  ImGui::SetCurrentContext(context_);
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::GetIO().IniFilename = nullptr;
  if (window_fonts_loaded_) ui::fonts() = window_fonts_;
  load_fonts(!window_fonts_loaded_);
  window_fonts_ = ui::fonts();
  window_fonts_loaded_ = true;
  ui::fonts() = main_fonts_;
  ui::set_scale(scale);
  ui::apply_style();
  if (!ImGui_ImplSDL3_InitForSDLRenderer(window_, renderer_)) {
    if (error)
      *error = std::string("Could not initialize the Modules window input: ") +
               SDL_GetError();
    ImGui::DestroyContext(context_);
    context_ = nullptr;
    ui::fonts() = main_fonts_;
    SDL_DestroyRenderer(renderer_);
    renderer_ = nullptr;
    SDL_DestroyWindow(window_);
    window_ = nullptr;
    ImGui::SetCurrentContext(main_context_);
    main_context_ = nullptr;
    return false;
  }
  if (!ImGui_ImplSDLRenderer3_Init(renderer_)) {
    if (error)
      *error = std::string("Could not initialize the Modules window renderer: ") +
               SDL_GetError();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext(context_);
    context_ = nullptr;
    ui::fonts() = main_fonts_;
    SDL_DestroyRenderer(renderer_);
    renderer_ = nullptr;
    SDL_DestroyWindow(window_);
    window_ = nullptr;
    ImGui::SetCurrentContext(main_context_);
    main_context_ = nullptr;
    return false;
  }

  install_ = install;
  app_id_ = app_id;
  package_ = package;
  close_requested_ = false;
  ImGui::SetCurrentContext(main_context_);
  raise();
  return true;
}

void ModulesWindow::close() {
  if (context_) {
    ImGui::SetCurrentContext(context_);
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext(context_);
    context_ = nullptr;
  }
  if (renderer_) {
    SDL_DestroyRenderer(renderer_);
    renderer_ = nullptr;
  }
  if (window_) {
    SDL_DestroyWindow(window_);
    window_ = nullptr;
  }
  install_.clear();
  app_id_.clear();
  package_.clear();
  close_requested_ = false;
  if (main_context_) {
    ImGui::SetCurrentContext(main_context_);
    ui::fonts() = main_fonts_;
    main_context_ = nullptr;
  }
  main_fonts_ = {};
}

void ModulesWindow::raise() const {
  if (window_) SDL_RaiseWindow(window_);
}

bool ModulesWindow::is_open() const { return window_ != nullptr; }

bool ModulesWindow::is_open_for(std::string_view package) const {
  return window_ && package_ == package;
}

ImGuiContext* ModulesWindow::context() const { return context_; }

bool ModulesWindow::process_event(SDL_Event& event) {
  if (!window_ || SDL_GetWindowFromEvent(&event) != window_) return false;
  ImGui::SetCurrentContext(context_);
  SDL_ConvertEventToRenderCoordinates(renderer_, &event);
  ImGui_ImplSDL3_ProcessEvent(&event);
  if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
    close_requested_ = true;
  ImGui::SetCurrentContext(main_context_);
  return true;
}

bool ModulesWindow::take_close_request() {
  const bool requested = close_requested_;
  close_requested_ = false;
  return requested;
}

void ModulesWindow::render(const std::function<void()>& draw_content) {
  if (!window_ || !renderer_ || !context_ ||
      (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED))
    return;

  ImGui::SetCurrentContext(context_);
  ui::fonts() = window_fonts_;
  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  auto& io = ImGui::GetIO();
  int width = 0, height = 0;
  if (SDL_GetCurrentRenderOutputSize(renderer_, &width, &height)) {
    io.DisplaySize = {float(width), float(height)};
    io.DisplayFramebufferScale = {1, 1};
  }
  ImFontAtlasUpdateNewFrame(
      window_font_atlas_.get(), ++window_font_frame_count_,
      (io.BackendFlags & ImGuiBackendFlags_RendererHasTextures) != 0);
  ImGui::NewFrame();
  const char* renderer_name = SDL_GetRendererName(renderer_);
  ui::begin_frame(renderer_name &&
                  std::string_view(renderer_name) != SDL_SOFTWARE_RENDERER);
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize(viewport->WorkSize);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
  ImGui::Begin("Lazer Modules", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus);
  ImGui::PopStyleVar();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::s(28), ui::s(24)});
  ImGui::BeginChild("modules-window-content", {0, 0},
                    ImGuiChildFlags_AlwaysUseWindowPadding);
  ImGui::PopStyleVar();
  draw_content();
  ImGui::EndChild();
  ImGui::End();
  ImGui::Render();
  SDL_SetRenderDrawColor(renderer_, 26, 27, 30, 255);
  SDL_RenderClear(renderer_);
  ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer_);
  SDL_RenderPresent(renderer_);
  ImGui::SetCurrentContext(main_context_);
  ui::fonts() = main_fonts_;
}

const fs::path& ModulesWindow::install() const { return install_; }
const std::string& ModulesWindow::app_id() const { return app_id_; }
const std::string& ModulesWindow::package() const { return package_; }

}  // namespace venture::launcher::ui::modules
