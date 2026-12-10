#include "lazer/launcher/rclone_setup.h"
#include "common/log.h"
#include "common/paths.h"
#include "lazer/common/rclone.h"
#include "launcher/ui/style.h"
#include <imgui.h>
#include <algorithm>
#include <exception>

namespace venture::launcher {
RcloneSetup::~RcloneSetup() { stop(); }

void RcloneSetup::start(bool enabled, std::function<void()> wake) {
  if (!enabled || Rclone::installed())
    return;
  state_.store(State::installing);
  worker_ = std::jthread([this, wake = std::move(wake)](std::stop_token stop) {
    try {
      if (Rclone::install_if_missing(stop))
        log::info("rclone", "Installed the latest rclone release in {}.",
                  paths::utf8(Rclone::directory()));
      if (!stop.stop_requested())
        state_.store(State::complete);
    } catch (const std::exception &error) {
      if (!stop.stop_requested()) {
        log::error("rclone", "Could not install rclone: {}", error.what());
        {
          std::lock_guard lock(error_mutex_);
          error_ = error.what();
        }
        state_.store(State::failed);
      }
    }
    if (wake)
      wake();
  });
}

void RcloneSetup::stop() {
  worker_.request_stop();
  if (worker_.joinable())
    worker_.join();
}

void RcloneSetup::draw() {
  const auto state = state_.load();
  if (state == State::inactive ||
      ((state == State::installing || state == State::complete) &&
       dialog_dismissed_) ||
      (state == State::failed && failure_dismissed_))
    return;

  constexpr const char *dialog = "Installing rclone";
  if (!ImGui::IsPopupOpen(dialog))
    ImGui::OpenPopup(dialog);
  const auto *viewport = ImGui::GetMainViewport();
  const ImVec2 window_size{
      std::min(ui::s(520), std::max(1.0f, viewport->WorkSize.x - ui::s(32))),
      std::min(ui::s(260), std::max(1.0f, viewport->WorkSize.y - ui::s(32)))};
  ImGui::SetNextWindowPos(
      {viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
       viewport->WorkPos.y + viewport->WorkSize.y * 0.5f},
      ImGuiCond_Appearing, {0.5f, 0.5f});
  ImGui::SetNextWindowSize(window_size, ImGuiCond_Appearing);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::s(28), ui::s(24)});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui::s(16));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, ui::s(1));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::color::v(ui::color::surface));
  ImGui::PushStyleColor(ImGuiCol_Border, ui::color::v(ui::color::stroke));
  const auto flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse;
  if (!ImGui::BeginPopupModal(dialog, nullptr, flags)) {
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    return;
  }

  const char *title = state == State::failed
                          ? "Rclone setup failed"
                          : state == State::complete ? "Rclone is ready"
                                                     : "Setting up rclone";
  ui::text(ui::fonts().semibold, ui::kTitle, ui::color::text, title, false);
  ui::gap(8);
  if (state == State::installing) {
    ui::text(ui::fonts().regular, ui::kBody, ui::color::text2,
             "Downloading and verifying the latest stable rclone release.");
    ui::gap(18);
    ImGui::ProgressBar(-1.0f, {-1, ui::s(6)});
  } else if (state == State::complete) {
    ui::text(ui::fonts().regular, ui::kBody, ui::color::text2,
             "Rclone is installed and ready.");
  } else {
    ui::text(ui::fonts().regular, ui::kBody, ui::color::text2,
             "Couldn't install rclone. Lazer will retry next time.");
    std::string error;
    {
      std::lock_guard lock(error_mutex_);
      error = error_;
    }
    if (!error.empty()) {
      ui::gap(10);
      ImGui::BeginChild("rclone-install-error", {0, ui::s(72)}, false);
      ui::text(ui::fonts().regular, ui::kSmall, ui::color::text3, error);
      ImGui::EndChild();
    }
  }

  const char *button_label = state == State::installing
                                 ? "Continue in background"
                                 : state == State::complete ? "Continue"
                                                            : "Close";
  const auto button_width = ui::button_width(button_label);
  const auto padding = ImGui::GetStyle().WindowPadding;
  const auto button_y =
      ImGui::GetWindowHeight() - padding.y - ui::s(40);
  const auto window_pos = ImGui::GetWindowPos();
  const auto window_width = ImGui::GetWindowWidth();
  const auto footer_y = window_pos.y + button_y - ui::s(12);
  ui::hline(ImGui::GetWindowDrawList(), window_pos.x + padding.x,
            window_pos.x + window_width - padding.x, footer_y);
  ImGui::SetCursorPos({window_width - padding.x - button_width, button_y});
  const auto tone = state == State::failed ? ui::Tone::secondary
                                           : ui::Tone::primary;
  if (ui::button(button_label, 0, tone,
                 {button_width, ui::s(40)})) {
    if (state == State::failed)
      failure_dismissed_ = true;
    else
      dialog_dismissed_ = true;
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
  ImGui::PopStyleColor(2);
  ImGui::PopStyleVar(3);
}
} // namespace venture::launcher
