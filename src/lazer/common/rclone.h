#pragma once
#include "common/paths.h"
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace venture {
class Rclone {
public:
  using Progress = std::function<void(double)>;

  struct Result {
    int exit_code = 0;
    std::string output, error;
  };

  static fs::path directory();
  static fs::path executable();
  static bool installed();
  static bool install_if_missing(std::stop_token stop = {});
  static std::optional<double> parse_stats_progress(std::string_view line);
  static Result run(const std::vector<std::string> &args,
                    std::stop_token stop = {}, Progress progress = {});
};
} // namespace venture
