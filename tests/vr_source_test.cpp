#include "common/digest.h"
#include "common/paths.h"
#include "launcher/vr_source.h"
#include <doctest/doctest.h>
#include <chrono>
#include <filesystem>
#include <fstream>

TEST_CASE("vrSrc catalog sorts by downloads and skips invalid packages") {
  constexpr std::string_view input =
      "Game Name;Release Name;Package Name;Version Code;Last Updated;Size "
      "(MB);Downloads;Rating;Rating Count\n"
      "Less popular;Release B;com.example.less;1;2026-01-01;10;12.5;4.0;2\n"
      "Most popular;Release A;com.example.more;2;2026-01-01;10;99.25;4.5;8\n"
      "Invalid;Release C;../outside;3;2026-01-01;10;1000;5;1\n";

  const auto games = venture::launcher::vr_source::parse_catalog(input);
  REQUIRE(games.size() == 2);
  CHECK(games[0].name == "Most popular");
  CHECK(games[0].downloads == doctest::Approx(99.25));
  CHECK(games[1].name == "Less popular");
  CHECK(games[0].hash.size() == 32);
}

TEST_CASE("MD5 matches the legacy vrSrc identifier digest") {
  CHECK(venture::digest::md5("abc") ==
        "900150983cd24fb0d6963f7d28e17f72");
}

TEST_CASE("vrSrc archive password is stored and cleared through SecretStore") {
  namespace fs = std::filesystem;
  const auto data = fs::temp_directory_path() /
                    ("venture-vrsrc-secret-" +
                     std::to_string(std::chrono::steady_clock::now()
                                        .time_since_epoch()
                                        .count()));
  struct Cleanup {
    fs::path path;
    ~Cleanup() {
      try {
      venture::launcher::vr_source::save_password_b64(path, {});
      } catch (...) {
      }
      std::error_code ec;
      fs::remove_all(path, ec);
    }
  } cleanup{data};

  venture::launcher::vr_source::save_password_b64(data, "dGVzdC1hcmNoaXZlLXBhc3N3b3Jk");
  CHECK(venture::launcher::vr_source::load_password_b64(data) ==
        "dGVzdC1hcmNoaXZlLXBhc3N3b3Jk");
  CHECK(venture::launcher::vr_source::decode_password_b64(
            venture::launcher::vr_source::load_password_b64(data)) ==
        "test-archive-password");
  CHECK_THROWS(venture::launcher::vr_source::decode_password_b64("invalid"));
  venture::launcher::vr_source::save_password_b64(data, {});
  CHECK(venture::launcher::vr_source::load_password_b64(data).empty());
}

TEST_CASE("vrSrc thumbnails replace stale cached artwork and skip identical files") {
  namespace fs = std::filesystem;
  const auto data = fs::temp_directory_path() /
                    ("venture-vrsrc-art-" +
                     std::to_string(std::chrono::steady_clock::now()
                                        .time_since_epoch()
                                        .count()));
  const auto source = data / "source.jpg";
  const auto destination = data / "art" / "com.example.game.image";
  struct Cleanup {
    fs::path path;
    ~Cleanup() {
      std::error_code ec;
      fs::remove_all(path, ec);
    }
  } cleanup{data};
  fs::create_directories(destination.parent_path());
  {
    std::ofstream(destination, std::ios::binary) << "old-cache";
    std::ofstream(source, std::ios::binary) << "new-image";
  }

  CHECK(venture::launcher::vr_source::cache_thumbnail(source, destination));
  CHECK(venture::paths::read(destination) == "new-image");
  CHECK_FALSE(
      venture::launcher::vr_source::cache_thumbnail(source, destination));
  {
    std::ofstream(source, std::ios::binary | std::ios::trunc) << "same-size";
  }
  CHECK(venture::launcher::vr_source::cache_thumbnail(source, destination));
  CHECK(venture::paths::read(destination) == "same-size");
}

TEST_CASE("vrSrc release hashes persist in installation plans") {
  venture::meta::Plan plan;
  plan.app_id = "com.example.game";
  plan.package = "com.example.game";
  plan.version = "1.0";
  plan.version_code = "1";
  plan.local = true;
  plan.vr_source_hash = "0123456789abcdef0123456789abcdef";
  plan.files.push_back({{}, "com.example.game.apk", {}, "apk", 1});

  const auto parsed = venture::meta::parse_plan(plan.json());
  CHECK(parsed.vr_source_hash == plan.vr_source_hash);
  plan.vr_source_hash = "not-a-release-hash";
  CHECK_THROWS(venture::meta::parse_plan(plan.json()));
}
