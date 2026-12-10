#pragma once
#include "common/library/import.h"
#include <functional>
#include <stop_token>

namespace venture::launcher::vr_source {
struct Game {
  std::string name, release, package, version, hash;
  double downloads = 0, rating = 0;
  uint64_t rating_count = 0;
};
struct Catalog {
  std::vector<Game> games;
  std::vector<std::string> fresh_art;
};

std::vector<Game> parse_catalog(std::string_view text);
bool valid_base_uri(std::string_view uri);
std::string decode_password_b64(std::string_view encoded);
std::string load_password_b64(const fs::path& data);
void save_password_b64(const fs::path& data, std::string encoded);
bool cache_thumbnail(const fs::path& source, const fs::path& destination);
Catalog load_catalog(const fs::path& data, std::stop_token stop = {},
                     std::function<void(double)> progress = {});
std::unique_ptr<import::Source> open_game(const fs::path& data,
                                          std::string_view spec,
                                          std::string_view package,
                                          std::stop_token stop = {},
                                          std::function<void(double)> progress = {});
} // namespace venture::launcher::vr_source
