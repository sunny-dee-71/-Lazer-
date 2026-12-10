#include <map>
#include <stop_token>
#include <string>

#include <nlohmann/json.hpp>

#include "hle/ovrplatform/dev_provider.h"
#include "ovrplatform_support.h"

using namespace venture::ovrplatform;
namespace optest = venture::ovrplatform::test;

TEST_CASE("Dev identity answers platform identity and entitlement locally") {
  auto provider = dev_provider(optest::app());
  CHECK_FALSE(provider->prepare());
  CHECK_FALSE(provider->entitlement({}).error);

  const auto user = provider->logged_in_user({});
  REQUIRE_FALSE(user.error);
  CHECK(user.user.id == 5000000000000001);
  CHECK(user.user.alias == "Developer");
  CHECK(user.user.display_name == "Developer");

  const auto token = provider->access_token({});
  REQUIRE_FALSE(token.error);
  CHECK(token.user.id == user.user.id);
  CHECK(token.text == "venture-dev-token");

  const auto proof = provider->user_proof({});
  REQUIRE_FALSE(proof.error);
  CHECK(proof.text == "venture-dev-nonce");
  CHECK(provider->heartbeat("", {}).text == "60");

  std::stop_source cancelled;
  cancelled.request_stop();
  CHECK(provider->entitlement(cancelled.get_token()).error.code ==
        ErrorCode::cancelled);
}

TEST_CASE("Dev identity uses canned platform and purchase responses") {
  auto provider = dev_provider(optest::app());

  const auto age = provider->graph_request({"identity-age"}, {});
  REQUIRE(age.status == 200);
  CHECK(nlohmann::json::parse(age.body).at("age_category") == "UNKNOWN");

  HttpRequest user_request{"identity-user"};
  user_request.id = "5000000000000001";
  const auto user = provider->graph_request(std::move(user_request), {});
  REQUIRE(user.status == 200);
  const auto user_body = nlohmann::json::parse(user.body);
  CHECK(user_body.at("id") == "5000000000000001");
  CHECK(user_body.at("alias") == "Developer");
  CHECK(user_body.at("display_name") == "Developer");

  RequestArgs user_args;
  user_args.values.emplace_back(std::uint64_t{5000000000000001});
  const auto user_model = provider->service("ovr_User_Get", user_args, {});
  REQUIRE_FALSE(user_model.error);
  CHECK(user_model.model.kind == "User");
  CHECK(std::get<std::string>(user_model.model.fields.at("OculusID")) ==
        "Developer");
  CHECK(std::get<std::string>(user_model.model.fields.at("DisplayName")) ==
        "Developer");

  const auto leaderboard =
      provider->graph_request({"leaderboard-entries"}, {});
  REQUIRE(leaderboard.status == 200);
  CHECK(nlohmann::json::parse(leaderboard.body).at("data").empty());

  const auto purchases =
      provider->service("ovr_IAP_GetViewerPurchases", {}, {});
  REQUIRE_FALSE(purchases.error);
  CHECK(purchases.model.kind == "PurchaseArray");
  CHECK(purchases.model.elements.empty());

  const auto durable =
      provider->service("ovr_IAP_GetViewerPurchasesDurableCache", {}, {});
  REQUIRE_FALSE(durable.error);
  CHECK(durable.model.kind == "PurchaseArray");
  CHECK(durable.model.elements.empty());

  const auto checkout =
      provider->service("ovr_IAP_LaunchCheckoutFlow", {}, {});
  CHECK(checkout.error.code == ErrorCode::unsupported);
}

TEST_CASE("Dev identity environment overrides are validated") {
  const std::map<std::string, std::string> valid{
      {"VENTURE_DEV_USER_ID", "123456789"},
      {"VENTURE_DEV_USER_ALIAS", "LocalDev"},
      {"VENTURE_DEV_USER_NAME", "Local Developer"},
      {"VENTURE_DEV_LATENCY_MS", "250"}};
  auto lookup = [&](const char* name) -> const char* {
    const auto found = valid.find(name);
    return found == valid.end() ? nullptr : found->second.c_str();
  };
  const auto settings = dev_settings(lookup);
  CHECK(settings.user_id == 123456789);
  CHECK(settings.alias == "LocalDev");
  CHECK(settings.display_name == "Local Developer");
  CHECK(settings.latency == std::chrono::milliseconds(250));
  CHECK(settings.problems.empty());

  const std::map<std::string, std::string> invalid{
      {"VENTURE_DEV_USER_ID", "0"},
      {"VENTURE_DEV_USER_ALIAS", "bad\nalias"},
      {"VENTURE_DEV_USER_NAME", std::string(65, 'x')},
      {"VENTURE_DEV_LATENCY_MS", "10001"}};
  auto invalid_lookup = [&](const char* name) -> const char* {
    const auto found = invalid.find(name);
    return found == invalid.end() ? nullptr : found->second.c_str();
  };
  const auto defaults = dev_settings(invalid_lookup);
  CHECK(defaults.user_id == 5000000000000001);
  CHECK(defaults.alias == "Developer");
  CHECK(defaults.display_name == "Developer");
  CHECK(defaults.latency == std::chrono::milliseconds(0));
  CHECK(defaults.problems.size() == 4);
}
