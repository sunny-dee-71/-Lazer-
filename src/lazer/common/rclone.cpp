#include "lazer/common/rclone.h"
#include "common/android/archive.h"
#include "common/digest.h"
#include "common/file_ops.h"
#include "common/http/client.h"
#include "common/json.h"
#include "common/process.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <regex>

namespace venture {
namespace {
constexpr uint64_t kMaxArchiveSize = 128ull * 1024 * 1024;
constexpr uint64_t kMaxExecutableSize = 256ull * 1024 * 1024;

std::string platform_name() {
#ifdef _WIN32
  return "windows";
#elif defined(__linux__)
  return "linux";
#else
  throw std::runtime_error(
      "Lazer's bundled rclone installer supports Windows and Linux only.");
#endif
}

std::string executable_name() {
#ifdef _WIN32
  return "rclone.exe";
#else
  return "rclone";
#endif
}

bool valid_sha256(std::string_view value) {
  return value.size() == 64 &&
         std::all_of(value.begin(), value.end(), [](unsigned char c) {
           return std::isxdigit(c) != 0;
         });
}

void remove_if_present(const fs::path &path) {
  std::error_code error;
  fs::remove(path, error);
}
} // namespace

fs::path Rclone::directory() { return paths::data_dir() / "RCLONE"; }

fs::path Rclone::executable() { return directory() / executable_name(); }

bool Rclone::installed() {
  const auto dir = directory();
  const auto exe = executable();
  if (is_link(dir) || is_link(exe))
    return false;
  std::error_code error;
  return fs::is_regular_file(exe, error) && !error &&
         fs::file_size(exe, error) > 0 && !error;
}

bool Rclone::install_if_missing(std::stop_token stop) {
  const auto data = paths::data_dir();
  const auto install_dir = directory();
  if (is_link(install_dir) || is_link(executable()))
    throw std::runtime_error(
        "Refusing to install rclone through a linked folder.");

  FileLock lock(data / "locks" / "rclone-install.lock");
  if (fs::exists(executable())) {
    if (fs::is_regular_file(executable()) && fs::file_size(executable()) > 0)
      return false;
    fs::remove(executable());
  }
  if (stop.stop_requested())
    return false;
  fs::create_directories(install_dir);

  const auto release_response = http::get_latest_rclone_release(stop);
  if (release_response.status != 200)
    throw std::runtime_error("Could not check the latest rclone release (HTTP " +
                             std::to_string(release_response.status) + ").");
  const auto release = parse_json(release_response.body);
  const auto tag = str(release, "tag_name");
  static const std::regex tag_pattern(R"(v[0-9]+\.[0-9]+\.[0-9]+)");
  if (!std::regex_match(tag, tag_pattern) ||
      !field(release, "draft").is_boolean() ||
      field(release, "draft").get<bool>() ||
      !field(release, "prerelease").is_boolean() ||
      field(release, "prerelease").get<bool>())
    throw std::runtime_error(
        "GitHub did not return a valid stable rclone release.");

  const auto asset_name =
      "rclone-" + tag + "-" + platform_name() + "-amd64.zip";
  const auto &assets = field(release, "assets");
  if (!assets.is_array())
    throw std::runtime_error("The latest rclone release has no assets.");
  const Json *asset = nullptr;
  for (const auto &candidate : assets) {
    if (str(candidate, "name") == asset_name) {
      asset = &candidate;
      break;
    }
  }
  if (!asset)
    throw std::runtime_error(
        "The latest rclone release has no compatible x64 build.");
  const auto digest_text = str(*asset, "digest");
  if (!digest_text.starts_with("sha256:") ||
      !valid_sha256(std::string_view(digest_text).substr(7)))
    throw std::runtime_error(
        "The latest rclone release has no valid SHA-256 digest.");
  const auto expected = number(*asset, "size");
  if (!expected || expected > kMaxArchiveSize)
    throw std::runtime_error("The rclone release archive has an invalid size.");

  const auto download_url =
      "https://github.com/rclone/rclone/releases/download/" + tag + "/" +
      asset_name;
  if (str(*asset, "browser_download_url") != download_url)
    throw std::runtime_error(
        "The latest rclone release has an unexpected download URL.");

  const auto archive_path = install_dir / (asset_name + ".download");
  const auto temporary_executable =
      install_dir / (executable_name() + ".new-" +
                     std::to_string(current_process_id()));
  try {
    http::download_rclone_release(download_url, archive_path, expected, stop,
                                  [](uint64_t, uint64_t) {});
    std::ifstream archive_file(archive_path, std::ios::binary);
    if (!archive_file ||
        digest::sha256(archive_file) != digest_text.substr(7)) {
      remove_if_present(archive_path);
      auto partial = archive_path;
      partial += ".part";
      remove_if_present(partial);
      throw std::runtime_error(
          "The rclone release archive failed SHA-256 verification.");
    }

    android::Archive archive(archive_path);
    const auto member_name = asset_name.substr(0, asset_name.size() - 4) +
                             "/" + executable_name();
    const auto *member = archive.find(member_name);
    if (!member || !member->size || member->size > kMaxExecutableSize)
      throw std::runtime_error(
          "The rclone release archive has no valid executable.");
    std::ofstream output(temporary_executable,
                         std::ios::binary | std::ios::trunc);
    if (!output)
      throw std::runtime_error("Could not create the rclone executable.");
    archive.extract(*member, [&](std::span<const std::uint8_t> bytes) {
      output.write(reinterpret_cast<const char *>(bytes.data()),
                   std::streamsize(bytes.size()));
      if (!output)
        throw std::runtime_error("Could not write the rclone executable.");
    }, stop);
    output.close();
    if (!output || fs::file_size(temporary_executable) != member->size)
      throw std::runtime_error("The extracted rclone executable is incomplete.");
#ifndef _WIN32
    fs::permissions(temporary_executable,
                    fs::perms::owner_read | fs::perms::owner_write |
                        fs::perms::owner_exec,
                    fs::perm_options::replace);
#endif
    const auto license = http::get_rclone_license(tag, stop);
    if (license.find("Permission is hereby granted, free of charge") ==
            std::string::npos ||
        license.find("THE SOFTWARE IS PROVIDED \"AS IS\"") ==
            std::string::npos)
      throw std::runtime_error("The downloaded rclone license is invalid.");
    paths::atomic_write(install_dir / "COPYING", license);
    paths::atomic_write(install_dir / "version.txt", tag + "\n");
    flush_file(temporary_executable);
    fs::rename(temporary_executable, executable());
    flush_directory(install_dir);
    remove_if_present(archive_path);
    auto partial = archive_path;
    partial += ".part";
    remove_if_present(partial);
    return true;
  } catch (...) {
    remove_if_present(temporary_executable);
    throw;
  }
}

std::optional<double> Rclone::parse_stats_progress(std::string_view line) {
  const auto percent = line.find('%');
  if (percent == line.npos)
    return std::nullopt;
  const auto comma = line.rfind(',', percent);
  auto start = comma == line.npos ? 0 : comma + 1;
  while (start < percent &&
         std::isspace(static_cast<unsigned char>(line[start])))
    ++start;
  std::string number(line.substr(start, percent - start));
  char *end = nullptr;
  const auto value = std::strtod(number.c_str(), &end);
  while (end && std::isspace(static_cast<unsigned char>(*end)))
    ++end;
  if (end == number.c_str() || (end && *end) || !std::isfinite(value) ||
      value < 0 || value > 100)
    return std::nullopt;
  return value / 100.0;
}

Rclone::Result Rclone::run(const std::vector<std::string> &args,
                           std::stop_token stop, Progress progress) {
  if (!installed())
    throw std::runtime_error(
        "rclone is not installed yet. Start Lazer while online and try again.");
  Result result;
  std::string stdout_progress, stderr_progress;
  double last_progress = 0;
  auto emit_progress = [&](std::optional<double> value) {
    if (!progress || !value || *value < last_progress)
      return;
    last_progress = *value;
    progress(*value);
  };
  auto consume_progress = [&](std::string &buffer, std::string_view chunk) {
    buffer.append(chunk);
    auto percent = buffer.find('%');
    while (percent != buffer.npos) {
      emit_progress(
          parse_stats_progress(std::string_view(buffer).substr(0, percent + 1)));
      buffer.erase(0, percent + 1);
      percent = buffer.find('%');
    }
    if (buffer.size() > 8192)
      buffer.erase(0, buffer.size() - 256);
  };
  if (progress)
    progress(0);
  result.exit_code = run_tool(
      executable(), args,
      [&](std::string_view chunk) {
        result.output.append(chunk);
        consume_progress(stdout_progress, chunk);
      },
      &result.error, stop, [&](std::string_view chunk) {
        consume_progress(stderr_progress, chunk);
      });
  if (progress && result.exit_code == 0)
    progress(1);
  return result;
}
} // namespace venture
