#include "lazer/launcher/vr_source.h"

#include "common/digest.h"
#include "common/library/library.h"
#include "common/paths.h"
#include "common/process.h"
#include "lazer/common/rclone.h"
#include "common/secret_store.h"
#include "lazer/launcher/vr_source_config.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace venture::launcher::vr_source {
namespace {
constexpr std::uint64_t kMaxThumbnailBytes = 20 * 1024 * 1024;
constexpr std::string_view kPasswordSlot = "7a4c91f20d6e";
constexpr std::string_view kEncodedPasswordPrefix = "vrSrc-password-b64-v1:";
constexpr std::string_view kBase64Alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

struct Config {
  std::string base_uri, api_key, password;
};

std::string environment(const char* name, std::string fallback = {}) {
  const char* value = std::getenv(name);
  return value && *value ? value : std::move(fallback);
}

SecretStore password_store(const fs::path& data) {
  return SecretStore(data / "vr-source-secrets", std::string(kPasswordSlot));
}

std::string encode_base64(std::string_view input) {
  std::string encoded;
  encoded.reserve(((input.size() + 2) / 3) * 4);
  for (std::size_t i = 0; i < input.size(); i += 3) {
    const auto a = static_cast<unsigned char>(input[i]);
    const auto b = i + 1 < input.size()
                       ? static_cast<unsigned char>(input[i + 1])
                       : 0;
    const auto c = i + 2 < input.size()
                       ? static_cast<unsigned char>(input[i + 2])
                       : 0;
    encoded.push_back(kBase64Alphabet[a >> 2]);
    encoded.push_back(kBase64Alphabet[((a & 3) << 4) | (b >> 4)]);
    encoded.push_back(i + 1 < input.size()
                          ? kBase64Alphabet[((b & 15) << 2) | (c >> 6)]
                          : '=');
    encoded.push_back(i + 2 < input.size() ? kBase64Alphabet[c & 63] : '=');
  }
  return encoded;
}

bool valid_utf8(std::string_view text) {
  for (std::size_t i = 0; i < text.size();) {
    const auto first = static_cast<unsigned char>(text[i]);
    if (first < 0x80) {
      ++i;
      continue;
    }
    const unsigned count = first >= 0xc2 && first <= 0xdf ? 1
                           : first >= 0xe0 && first <= 0xef ? 2
                           : first >= 0xf0 && first <= 0xf4 ? 3
                                                            : 0;
    if (!count || i + count >= text.size())
      return false;
    std::uint32_t codepoint = first & (0x7f >> (count + 1));
    for (unsigned j = 1; j <= count; ++j) {
      const auto next = static_cast<unsigned char>(text[i + j]);
      if ((next & 0xc0) != 0x80)
        return false;
      codepoint = (codepoint << 6) | (next & 0x3f);
    }
    if ((count == 1 && codepoint < 0x80) ||
        (count == 2 && codepoint < 0x800) ||
        (count == 3 && codepoint < 0x10000) ||
        (codepoint >= 0xd800 && codepoint <= 0xdfff) ||
        codepoint > 0x10ffff)
      return false;
    i += count + 1;
  }
  return true;
}

Config config(const fs::path& data) {
  Config out{library::Settings::load(data).vr_source_base_uri,
             std::string(api_key),
             decode_password_b64(load_password_b64(data))};
  if (!valid_base_uri(out.base_uri))
    throw std::runtime_error("Set a valid HTTPS Base URI in Settings > vrSrc.");
  if (out.base_uri.back() != '/')
    out.base_uri.push_back('/');
  if (out.password.empty())
    throw std::runtime_error("Set the archive password in Settings > vrSrc.");
  return out;
}

void run_rclone(const Config& settings, std::vector<std::string> args,
                std::stop_token stop,
                std::function<void(double)> progress = {}) {
  if (stop.stop_requested())
    throw std::runtime_error("Transfer paused.");
  args.insert(args.end(), {"--inplace", "--http-url", settings.base_uri,
                            "--tpslimit", "1.0", "--tpslimit-burst", "3",
                            "--header", "X-API-Key: " + settings.api_key,
                            "--progress", "--stats", "1s", "--stats-one-line",
                            "--retries", "3", "--low-level-retries", "10"});
  const auto result = Rclone::run(args, stop, std::move(progress));
  if (result.exit_code != 0) {
    const auto detail = result.error.empty() ? result.output : result.error;
    throw std::runtime_error("rclone failed" +
                             (detail.empty() ? std::string(".")
                                             : ": " + detail));
  }
}

fs::path seven_zip() {
  const auto configured = environment("LAZER_7ZIP");
  if (!configured.empty())
    return paths::from_utf8(configured);
#ifdef _WIN32
  for (const auto& candidate : {
           fs::path(L"C:\\Program Files\\7-Zip\\7z.exe"),
           fs::path(L"C:\\Program Files (x86)\\7-Zip\\7z.exe")})
    if (fs::is_regular_file(candidate))
      return candidate;
  return {};
#else
  return "7z";
#endif
}

void extract(const Config& settings, const fs::path& archive,
             const fs::path& destination, std::stop_token stop) {
  const auto executable = seven_zip();
  if (executable.empty())
    throw std::runtime_error(
        "7-Zip was not found. Set LAZER_7ZIP to the 7z executable.");
  fs::create_directories(destination);
  std::string error;
  const int code = run_tool(
      executable,
      {"x", "-y", "-p" + settings.password, paths::utf8(archive),
       "-o" + paths::utf8(destination)},
      [](std::string_view) {}, &error, stop);
  if (code != 0) {
    if (stop.stop_requested())
      throw std::runtime_error("Transfer paused.");
    throw std::runtime_error("7-Zip could not extract the vrSrc archive" +
                             (error.empty() ? std::string(".")
                                            : ": " + error));
  }
}

std::vector<std::string_view> columns(std::string_view line) {
  std::vector<std::string_view> out;
  std::size_t start = 0;
  while (true) {
    const auto end = line.find(';', start);
    out.push_back(line.substr(start, end == line.npos ? line.size() - start
                                                       : end - start));
    if (end == line.npos)
      break;
    start = end + 1;
  }
  return out;
}

double number(std::string_view text) {
  std::string copy(text);
  char* end = nullptr;
  const auto value = std::strtod(copy.c_str(), &end);
  return end == copy.c_str() || !std::isfinite(value) ? 0 : value;
}

std::uint64_t integer(std::string_view text) {
  std::uint64_t value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  return result.ec == std::errc{} ? value : 0;
}

std::string trim(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == text.npos)
    return {};
  const auto last = text.find_last_not_of(" \t\r\n");
  return std::string(text.substr(first, last - first + 1));
}

fs::path thumbnail(const fs::path& meta, std::string_view package) {
  const auto directory = meta / ".meta" / "thumbnails";
  for (const auto* extension : {".jpg", ".jpeg", ".png", ".webp"}) {
    const auto candidate = directory / paths::from_utf8(std::string(package) + extension);
    if (fs::is_regular_file(candidate))
      return candidate;
  }
  return {};
}

} // namespace

std::vector<Game> parse_catalog(std::string_view text) {
  std::vector<Game> games;
  std::istringstream input{std::string(text)};
  std::string line;
  bool header = true;
  while (std::getline(input, line)) {
    if (header) {
      header = false;
      if (line.starts_with("\xEF\xBB\xBF"))
        line.erase(0, 3);
      continue;
    }
    if (line.empty())
      continue;
    const auto fields = columns(line);
    if (fields.size() < 9)
      continue;
    Game game;
    game.name = trim(fields[0]);
    game.release = trim(fields[1]);
    game.package = trim(fields[2]);
    game.version = trim(fields[3]);
    if (game.name.empty() || game.release.empty() ||
        !paths::safe_package(game.package))
      continue;
    game.downloads = number(fields[6]);
    game.rating = number(fields[7]);
    game.rating_count = integer(trim(fields[8]));
    game.hash = digest::md5(game.release + "\n");
    games.push_back(std::move(game));
  }
  std::ranges::stable_sort(games, [](const Game& a, const Game& b) {
    if (a.downloads != b.downloads)
      return a.downloads > b.downloads;
    return a.name < b.name;
  });
  return games;
}

bool valid_base_uri(std::string_view uri) {
  return library::valid_vr_source_base_uri(uri);
}

std::string decode_password_b64(std::string_view encoded) {
  if (encoded.empty())
    return {};
  if (encoded.size() % 4)
    throw std::runtime_error("The vrSrc archive password is not valid Base64.");

  std::string decoded;
  decoded.reserve((encoded.size() / 4) * 3);
  auto value = [](char c) {
    const auto at = kBase64Alphabet.find(c);
    return at == kBase64Alphabet.npos ? -1 : int(at);
  };
  for (std::size_t i = 0; i < encoded.size(); i += 4) {
    const bool last = i + 4 == encoded.size();
    const int a = value(encoded[i]);
    const int b = value(encoded[i + 1]);
    const int c = encoded[i + 2] == '=' ? -2 : value(encoded[i + 2]);
    const int d = encoded[i + 3] == '=' ? -2 : value(encoded[i + 3]);
    if (a < 0 || b < 0 ||
        (c == -2 && (!last || d != -2 || (b & 15))) ||
        (c >= 0 && d == -2 && (!last || (c & 3))) ||
        c == -1 || d == -1 || (c == -2 && d != -2))
      throw std::runtime_error("The vrSrc archive password is not valid Base64.");
    decoded.push_back(char((a << 2) | (b >> 4)));
    if (c >= 0) {
      decoded.push_back(char(((b & 15) << 4) | (c >> 2)));
      if (d >= 0)
        decoded.push_back(char(((c & 3) << 6) | d));
    }
  }
  if (decoded.empty() || !valid_utf8(decoded))
    throw std::runtime_error(
        "The decoded vrSrc archive password is not valid UTF-8.");
  return decoded;
}

std::string load_password_b64(const fs::path& data) {
  const auto saved = password_store(data).load();
  if (!saved)
    return {};
  if (saved->access_token.starts_with(kEncodedPasswordPrefix))
    return saved->access_token.substr(kEncodedPasswordPrefix.size());

  const auto encoded = encode_base64(saved->access_token);
  save_password_b64(data, encoded);
  return encoded;
}

void save_password_b64(const fs::path& data, std::string encoded) {
  auto store = password_store(data);
  if (encoded.empty()) {
    store.clear();
    return;
  }
  decode_password_b64(encoded);
  Session credential;
  credential.access_token = std::string(kEncodedPasswordPrefix) + encoded;
  credential.source = "vrSrc";
  store.save(credential);
}

bool cache_thumbnail(const fs::path& source, const fs::path& destination) {
  std::error_code ec;
  const auto size = fs::file_size(source, ec);
  if (ec || !size || size > kMaxThumbnailBytes)
    return false;
  auto contents = paths::read(source, kMaxThumbnailBytes);
  if (fs::is_regular_file(destination, ec) && !ec &&
      fs::file_size(destination, ec) == size && !ec &&
      paths::read(destination, kMaxThumbnailBytes) == contents)
    return false;
  paths::atomic_write(destination, contents);
  return true;
}

Catalog load_catalog(const fs::path& data, std::stop_token stop,
                     std::function<void(double)> progress) {
  const auto settings = config(data);
  Rclone::install_if_missing(stop);
  const auto root = data / "cache" / "vr-source";
  const auto archive_dir = root / "catalog-download";
  const auto meta_dir = root / "catalog";
  fs::create_directories(archive_dir);
  run_rclone(settings, {"copy", ":http:/meta.7z", paths::utf8(archive_dir)},
             stop, progress);
  if (progress)
    progress(-1);
  const auto archive = archive_dir / "meta.7z";
  if (!fs::is_regular_file(archive))
    throw std::runtime_error("vrSrc metadata archive was not downloaded.");

  std::error_code ec;
  fs::remove_all(meta_dir, ec);
  if (ec)
    throw std::runtime_error("Could not replace the cached vrSrc metadata.");
  extract(settings, archive, meta_dir, stop);
  const auto game_list = meta_dir / "GameList.txt";
  if (!fs::is_regular_file(game_list))
    throw std::runtime_error("GameList.txt was not found in the metadata archive.");

  Catalog catalog;
  catalog.games = parse_catalog(paths::read(game_list, 16 * 1024 * 1024));
  if (catalog.games.empty())
    throw std::runtime_error("The vrSrc catalog contains no valid games.");

  const auto art_dir = data / "cache" / "art";
  fs::create_directories(art_dir);
  for (const auto& game : catalog.games) {
    if (stop.stop_requested())
      throw std::runtime_error("Catalog refresh cancelled.");
    const auto image = thumbnail(meta_dir, game.package);
    if (image.empty())
      continue;
    const auto target = art_dir / paths::from_utf8(game.package + ".image");
    if (cache_thumbnail(image, target))
      catalog.fresh_art.push_back(game.package);
  }
  return catalog;
}

std::unique_ptr<import::Source> open_game(const fs::path& data,
                                          std::string_view spec,
                                          std::string_view package,
                                          std::stop_token stop,
                                          std::function<void(double)> progress) {
  if (!spec.starts_with("vrsrc:") || spec.size() != 38 ||
      !paths::safe_package(package))
    throw std::runtime_error("Invalid vrSrc download.");
  const auto hash = spec.substr(6);
  if (!std::ranges::all_of(hash, [](unsigned char c) {
        return std::isxdigit(c) != 0;
      }))
    throw std::runtime_error("Invalid vrSrc game identifier.");
  const auto settings = config(data);
  Rclone::install_if_missing(stop);
  const auto root = data / "cache" / "vr-source" / "games" /
                    paths::from_utf8(std::string(hash));
  const auto archive_dir = root / "archive";
  const auto extracted = root / "extracted";
  fs::create_directories(archive_dir);
  run_rclone(settings,
             {"copy", ":http:/" + std::string(hash),
              paths::utf8(archive_dir)},
             stop, std::move(progress));
  const auto first_volume =
      archive_dir / paths::from_utf8(std::string(hash) + ".7z.001");
  if (!fs::is_regular_file(first_volume))
    throw std::runtime_error("The vrSrc game archive is incomplete.");
  std::error_code ec;
  fs::remove_all(extracted, ec);
  if (ec)
    throw std::runtime_error("Could not prepare the vrSrc extraction folder.");
  extract(settings, first_volume, extracted, stop);
  auto sources = import::open_local(extracted, stop);
  auto found = std::ranges::find(sources, package, [](const auto& source) {
    return source->manifest.package;
  });
  if (found == sources.end())
    throw std::runtime_error(
        "The downloaded archive does not contain the catalog package.");
  fs::remove_all(archive_dir, ec);
  if (ec)
    throw std::runtime_error("Could not remove the temporary vrSrc archive.");
  return std::move(*found);
}
} // namespace venture::launcher::vr_source
