#pragma once

#include <chrono>
#include <functional>
#include <vector>

#include "hle/ovrplatform/provider.h"

namespace venture::ovrplatform {
// Local platform identity selected automatically when a launch has no account.
std::shared_ptr<Provider> dev_provider(AppIdentity);
struct DevSettings {
  Id user_id = 5000000000000001;
  std::string alias = "Developer", display_name = "Developer";
  std::chrono::milliseconds latency{0};
  std::vector<std::string> problems;
};
DevSettings dev_settings(const std::function<const char*(const char*)>& get);
HttpResponse dev_graph_response(const HttpRequest&);
}  // namespace venture::ovrplatform
