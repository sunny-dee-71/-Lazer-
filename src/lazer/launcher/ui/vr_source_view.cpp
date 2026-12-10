#include "lazer/launcher/ui/vr_source_view.h"

#include "launcher/ui/style.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <imgui_stdlib.h>

namespace venture::launcher {
namespace {
std::string lowercase(std::string text) {
  std::ranges::transform(text, text.begin(),
                         [](unsigned char ch) { return char(std::tolower(ch)); });
  return text;
}

bool matches(const vr_source::Game& game, std::string_view query) {
  if (query.empty())
    return true;
  const auto needle = lowercase(std::string(query));
  return lowercase(game.name).find(needle) != std::string::npos ||
         lowercase(game.release).find(needle) != std::string::npos ||
         lowercase(game.package).find(needle) != std::string::npos;
}

// Cover art cropped to the tile, like the library's tiles.
void draw_art(TextureCache& textures, const std::string& id, ImVec2 size,
              float rounding) {
  using namespace ui;
  ImVec2 p = ImGui::GetCursorScreenPos();
  p = {std::round(p.x), std::round(p.y)};
  const ImVec2 q{std::round(p.x + size.x), std::round(p.y + size.y)};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  if (ImGui::IsRectVisible(p, q)) {
    const meta::Game art{.id = id};
    textures.request(art, false);
  }
  if (auto* texture = textures.get(id, size.x)) {
    float w = 0, h = 0;
    SDL_GetTextureSize(texture, &w, &h);
    const float aspect = size.x / size.y, source = h > 0 ? w / h : aspect;
    ImVec2 uv0{0, 0}, uv1{1, 1};
    if (source > aspect) {
      const float crop = aspect / source;
      uv0.x = (1 - crop) / 2;
      uv1.x = 1 - uv0.x;
    } else {
      const float crop = source / aspect;
      uv0.y = (1 - crop) / 2;
      uv1.y = 1 - uv0.y;
    }
    draw_image(dl, ImTextureID(reinterpret_cast<uintptr_t>(texture)), p, q,
               uv0, uv1, IM_COL32_WHITE, rounding);
  } else {
    dl->AddRectFilled(p, q, color::surface_hi, rounding);
    draw_glyph(dl, icons::game, std::clamp(size.y / s(1) * 0.22f, 14.f, 40.f),
               {(p.x + q.x) * 0.5f, (p.y + q.y) * 0.5f}, color::text3);
  }
  ImGui::Dummy(size);
}

std::string compact_count(double value) {
  if (value >= 1e6) return std::format("{:.1f}M", value / 1e6);
  if (value >= 1e3) return std::format("{:.1f}K", value / 1e3);
  return std::format("{:.0f}", value);
}
} // namespace

VrSourceView::VrSourceView(fs::path data, std::function<void()> wake)
    : data_(std::move(data)), worker_(std::move(wake)) {}

VrSourceView::~VrSourceView() { worker_.stop(); }

void VrSourceView::refresh() {
  if (loading_)
    return;
  requested_ = true;
  loading_ = true;
  error_.clear();
  progress_.store(0);
  worker_.submit([this](std::stop_token stop) -> Worker::Completion {
    try {
      auto catalog = vr_source::load_catalog(data_, stop, [this](double value) {
        progress_.store(value);
      });
      return [this, catalog = std::move(catalog)]() mutable {
        games_ = std::move(catalog.games);
        filtered_sort_ = -1;
        catalog_changed_ = true;
        loading_ = false;
        progress_.store(1);
        error_.clear();
        if (std::ranges::none_of(games_, [&](const auto& game) {
              return game.package == selected_;
            }))
          selected_.clear();
        fresh_art_ = std::move(catalog.fresh_art);
      };
    } catch (const std::exception& error) {
      const std::string message = error.what();
      return [this, message] {
        loading_ = false;
        progress_.store(-1);
        error_ = message;
      };
    }
  });
}

void VrSourceView::sync_on_startup() {
  if (!requested_)
    refresh();
}

void VrSourceView::drain(
    const std::function<void(std::string_view)>& art_changed,
    const std::function<void(const std::vector<vr_source::Game>&)>&
        catalog_changed) {
  worker_.drain();
  auto fresh = std::move(fresh_art_);
  fresh_art_.clear();
  if (art_changed)
    for (const auto& id : fresh)
      art_changed(id);
  if (catalog_changed_ && catalog_changed) {
    catalog_changed(games_);
    catalog_changed_ = false;
  }
}

void VrSourceView::draw(
    TextureCache& textures,
    const std::function<void(const vr_source::Game&)>& download,
    const std::function<VrSourceInstallStatus(const vr_source::Game&)>&
        install_status) {
  using namespace ui;
  if (!requested_)
    refresh();

  // ---- Title -------------------------------------------------------------
  text(fonts().semibold, kDisplay, color::text, "Download from vrSrc", false);
  gap(18);

  // ---- One toolbar line: [search ------] [refresh] [sort] ----------------
  const char* sorts[] = {"Popularity", "Name"};
  const float sort_w =
      measure(fonts().semibold, kSmall + 1, "Sort by: Popularity").x + s(52);
  const float refresh_w = s(38), gap_w = s(10);
  const float search_w = std::max(
      s(120), ImGui::GetContentRegionAvail().x - refresh_w - sort_w - gap_w * 2);
  search_field("vrsrc-search", "Search games", &search_, search_w);
  ImGui::SameLine(0, gap_w);
  if (loading_) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy({refresh_w, refresh_w});
    ImGui::SetCursorScreenPos({p.x + s(10), p.y + s(10)});
    spinner(9, color::text2);
  } else if (icon_button("vrsrc-refresh", icons::refresh, nullptr, 38, true,
                         true)) {
    refresh();
  }
  ImGui::SameLine(0, gap_w);
  dropdown("vrsrc-sort", "Sort by: ", sorts, 2, &sort_, sort_w);
  gap(16);

  if (loading_) {
    const auto value = progress_.load();
    progress_bar(value, {ImGui::GetContentRegionAvail().x, s(4)}, value < 0);
    gap(14);
  }
  if (!error_.empty()) {
    text(fonts().regular, kBody, color::warning, error_);
    gap(14);
  }

  // ---- Filter and sort ---------------------------------------------------
  if (filtered_search_ != search_ || filtered_sort_ != sort_) {
    filtered_.clear();
    for (const auto& game : games_)
      if (matches(game, search_))
        filtered_.push_back(&game);
    std::ranges::stable_sort(filtered_, [&](auto* a, auto* b) {
      if (sort_ == 0 && a->downloads != b->downloads)
        return a->downloads > b->downloads;
      return lowercase(a->name) < lowercase(b->name);
    });
    filtered_search_ = search_;
    filtered_sort_ = sort_;
  }

  if (filtered_.empty() && !loading_) {
    gap(40);
    text(fonts().regular, kBody, color::text2,
         games_.empty() ? "No games loaded." : "No results.", false);
  }

  // ---- Grid, in the library's style --------------------------------------
  const float grid_w = ImGui::GetContentRegionAvail().x;
  const float gap_x = std::round(s(20)), gap_y = std::round(s(22));
  const int columns = std::max(1, int((grid_w + gap_x) / (s(236) + gap_x)));
  const float card_w = std::floor((grid_w - gap_x * (columns - 1)) / columns);
  const float art_h = std::round(card_w * 9 / 16);
  const float card_h = art_h + std::round(s(58));
  const float row_h = std::max(1.f, card_h + gap_y);
  const int rows =
      int((filtered_.size() + size_t(columns) - 1) / size_t(columns));
  ImVec2 start = ImGui::GetCursorScreenPos();
  start = {std::round(start.x), std::round(start.y + s(8))};
  ImDrawList* gdl = ImGui::GetWindowDrawList();

  const ImVec2 clip_min = gdl->GetClipRectMin();
  const ImVec2 clip_max = gdl->GetClipRectMax();
  const int first_row = std::clamp(
      int(std::floor((clip_min.y - start.y) / row_h)), 0, rows);
  const int last_row = std::clamp(
      int(std::ceil((clip_max.y - start.y) / row_h)), first_row, rows);
  for (int row = first_row; row < last_row; ++row) {
    for (int col = 0; col < columns; ++col) {
      const size_t i = size_t(row) * size_t(columns) + size_t(col);
      if (i >= filtered_.size())
        break;
      const auto& g = *filtered_[i];
      const ImVec2 p{std::round(start.x + col * (card_w + gap_x)),
                     std::round(start.y + row * row_h)};
      ImGui::SetCursorScreenPos(p);
      ImGui::PushID(g.package.c_str());
      const bool clicked = ImGui::InvisibleButton("card", {card_w, card_h});
      const bool hovered = ImGui::IsItemHovered();
      if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      const float t = anim(ImGui::GetID("hover"), hovered ? 1.f : 0.f, 16);

      const float lift = std::round(s(3) * t);
      const ImVec2 a0{p.x, p.y - lift}, a1{p.x + card_w, p.y + art_h - lift};
      const float r = s(12);
      if (t > 0.01f) soft_shadow(gdl, a0, a1, r, s(18), 0.7f * t);
      ImGui::SetCursorScreenPos(a0);
      draw_art(textures, g.package, {card_w, art_h}, r);
      if (t > 0.01f)
        gdl->AddRect({a0.x - s(3), a0.y - s(3)},
                     {a1.x + s(3), a1.y + s(3)},
                     color::alpha(color::selected, t), r + s(3), 0, s(2));

      const float ty = p.y + art_h + std::round(s(12));
      draw_text(gdl, fonts().semibold, kBody, {p.x, ty}, color::text,
                ellipsize(fonts().semibold, kBody, g.name, card_w));
      const float sy = ty + std::round(s(22));
      const std::string status = std::format(
          "{}  \xC2\xB7  {} downloads", g.release,
          compact_count(g.downloads));
      draw_text(gdl, fonts().regular, kSmall, {p.x, sy}, color::text2,
                ellipsize(fonts().regular, kSmall, status, card_w));

      if (clicked) {
        selected_ = g.package;
        open_modal_ = true;
      }
      ImGui::PopID();
    }
  }
  if (rows > 0) {
    ImGui::SetCursorScreenPos({start.x, start.y + rows * row_h});
    ImGui::Dummy({grid_w, s(10)});
  }
  // ---- Game modal --------------------------------------------------------
  if (open_modal_) {
    ImGui::OpenPopup("vrsrc-game");
    open_modal_ = false;
  }
  const auto selected =
      std::ranges::find(games_, selected_, &vr_source::Game::package);
  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos({vp->WorkPos.x + vp->WorkSize.x * 0.5f,
                           vp->WorkPos.y + vp->WorkSize.y * 0.5f},
                          ImGuiCond_Always, {0.5f, 0.5f});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {s(28), s(24)});
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, s(16));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, color::surface);
  const bool open = ImGui::BeginPopupModal(
      "vrsrc-game", nullptr,
      ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar);
  if (!open) {
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return;
  }
  if (selected == games_.end() || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
    ImGui::CloseCurrentPopup();
  } else {
    const auto& g = *selected;
    const auto status = install_status ? install_status(g)
                                       : VrSourceInstallStatus{};
    const float left_w = s(320), col_gap = s(24), right_w = s(360);
    const float art_h2 = std::round(left_w * 9 / 16);
    const ImVec2 top = ImGui::GetCursorScreenPos();

    // Left: cover, then the download button under it.
    ImGui::BeginGroup();
    draw_art(textures, g.package, {left_w, art_h2}, s(12));
    gap(12);
    const char* action_label =
        status.busy ? "Already queued"
        : status.update_available ? "Update"
        : status.installed ? "Reinstall"
                           : "Install";
    if (button(action_label, status.update_available ? icons::update : icons::download,
               Tone::primary, {left_w, s(44)},
               !status.busy && !status.running)) {
      download(g);
      ImGui::CloseCurrentPopup();
    }
    if (status.running) {
      gap(6);
      text(fonts().regular, kSmall, color::warning,
           "Close the game before updating or reinstalling.", false);
    }
    ImGui::EndGroup();

    // Right: title and details.
    ImGui::SameLine(0, col_gap);
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + right_w - s(40));
    text(fonts().semibold, kTitle, color::text, g.name);
    ImGui::PopTextWrapPos();
    gap(12);
    auto row = [&](std::string_view key, const std::string& value) {
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + right_w);
      text(fonts().regular, kSmall, color::text3, std::string(key), false);
      text(fonts().regular, kBody, color::text, value);
      ImGui::PopTextWrapPos();
      gap(6);
    };
    row("Release", g.release);
    row("Package", g.package);
    row("Downloads", std::format("{:.2f}", g.downloads));
    if (status.installed) {
      row("Installed version",
          status.version.empty() ? std::string("Installed") : status.version);
      if (status.update_available)
        text(fonts().regular, kSmall, color::accent_text,
             "A newer vrSrc release is available.", false);
      else if (status.busy)
        text(fonts().regular, kSmall, color::text2,
             "This game already has a queued download.", false);
      else if (!status.tracked)
        text(fonts().regular, kSmall, color::text3,
             "Reinstall from vrSrc to track future updates.", false);
      else if (!status.version.empty())
        text(fonts().regular, kSmall, color::text3,
             "No newer vrSrc release is listed.", false);
    }
    ImGui::EndGroup();

    // Close button, top right of the modal.
    const float close = s(32);
    ImGui::SetCursorScreenPos({top.x + left_w + col_gap + right_w - close, top.y});
    if (icon_button("vrsrc-modal-close", icons::cancel, nullptr, 32))
      ImGui::CloseCurrentPopup();

  }
  ImGui::EndPopup();
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
}
} // namespace venture::launcher