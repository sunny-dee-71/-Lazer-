#pragma once
#include "launcher/assets/texture_cache.h"
#include "lazer/launcher/vr_source.h"
#include "launcher/worker.h"
#include <atomic>

namespace venture::launcher {
struct VrSourceInstallStatus {
  bool installed = false, tracked = false, update_available = false;
  bool busy = false, running = false;
  std::string version;
};

class VrSourceView {
public:
  VrSourceView(fs::path data, std::function<void()> wake);
  ~VrSourceView();
  void drain(
      const std::function<void(std::string_view)>& art_changed,
      const std::function<void(const std::vector<vr_source::Game>&)>&
          catalog_changed);
  void sync_on_startup();
  void draw(TextureCache& textures,
            const std::function<void(const vr_source::Game&)>& download,
            const std::function<VrSourceInstallStatus(
                const vr_source::Game&)>& install_status);

private:
  fs::path data_;
  Worker worker_;
  std::vector<vr_source::Game> games_;
  std::vector<const vr_source::Game*> filtered_;
  std::vector<std::string> fresh_art_;
  bool catalog_changed_ = false;
  std::string error_, search_, selected_;
  std::string filtered_search_;
  int sort_ = 0;
  int filtered_sort_ = -1;
  bool open_modal_ = false;
  std::atomic<double> progress_{-1};
  bool requested_ = false, loading_ = false;
  void refresh();
};
} // namespace venture::launcher
