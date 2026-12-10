#include "common/http/client.h"
#include "common/rclone.h"
#include <doctest/doctest.h>

TEST_CASE("rclone release downloads are limited to official x64 assets") {
  using venture::http::allowed_rclone_release_url;
  CHECK(allowed_rclone_release_url(
      "https://github.com/rclone/rclone/releases/download/v1.76.0/"
      "rclone-v1.76.0-windows-amd64.zip"));
  CHECK(allowed_rclone_release_url(
      "https://github.com/rclone/rclone/releases/download/v1.76.0/"
      "rclone-v1.76.0-linux-amd64.zip"));
  CHECK(allowed_rclone_release_url(
      "https://release-assets.githubusercontent.com/"
      "github-production-release-asset/123/file.zip?signature=valid"));
  CHECK_FALSE(allowed_rclone_release_url(
      "https://release-assets.githubusercontent.com/other/file.zip?signature=valid"));
  CHECK_FALSE(allowed_rclone_release_url(
      "http://github.com/rclone/rclone/releases/download/v1.76.0/"
      "rclone-v1.76.0-windows-amd64.zip"));
  CHECK_FALSE(allowed_rclone_release_url(
      "https://github.com/other/rclone/releases/download/v1.76.0/"
      "rclone-v1.76.0-windows-amd64.zip"));
  CHECK_FALSE(allowed_rclone_release_url(
      "https://github.com/rclone/rclone/releases/download/v1.76.0/"
      "rclone-v1.75.0-windows-amd64.zip"));
  CHECK_FALSE(allowed_rclone_release_url(
      "https://github.com/rclone/rclone/releases/download/v1.76.0/"
      "rclone-v1.76.0-linux-arm64.zip"));
  CHECK_FALSE(allowed_rclone_release_url(
      "https://attacker.example/rclone-v1.76.0-linux-amd64.zip"));
}

TEST_CASE("rclone one-line stats report normalized transfer progress") {
  using venture::Rclone;
  auto progress = Rclone::parse_stats_progress(
      "Transferred: 1.234 GiB / 2.000 GiB, 61%, 10 MiB/s, ETA 1m5s");
  REQUIRE(progress);
  CHECK(*progress == doctest::Approx(0.61));
  progress =
      Rclone::parse_stats_progress("2.996 MiB / 8 MiB, 37%, 2 MiB/s, ETA 3s");
  REQUIRE(progress);
  CHECK(*progress == doctest::Approx(0.37));
  progress = Rclone::parse_stats_progress(
      "2.996 MiB / 8 MiB, 37%, 2 MiB/s, ETA 3s"
      "4.996 MiB / 8 MiB, 62%, 2 MiB/s, ETA 1s");
  REQUIRE(progress);
  CHECK(*progress == doctest::Approx(0.37));
  CHECK_FALSE(Rclone::parse_stats_progress("Transferred: 0 B / 0 B"));
  CHECK_FALSE(Rclone::parse_stats_progress(
      "Transferred: 1 GiB / 2 GiB, 101%, 10 MiB/s, ETA 1m5s"));
  CHECK_FALSE(Rclone::parse_stats_progress(
      "Transferred: 1 GiB / 2 GiB, unknown%, 10 MiB/s, ETA 1m5s"));
}
