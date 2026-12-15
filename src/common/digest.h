// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <istream>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace venture::digest {
// Provider failures throw; finish consumes the state. Binary input is unmodified.
class Sha256 {
 public:
  Sha256();
  ~Sha256();
  Sha256(const Sha256&) = delete;
  Sha256& operator=(const Sha256&) = delete;
  void update(std::span<const std::uint8_t> bytes);
  std::string finish();
 private:
  struct State;
  std::unique_ptr<State> state_;
};
std::string sha256(std::span<const std::uint8_t> bytes);
// Reads bounded chunks; throws on a read failure, leaving EOF visible to callers.
std::string sha256(std::istream& input);
// MD5 is used only for the legacy vrSrc archive identifier, not integrity checks.
std::string md5(std::string_view input);
// HMAC-SHA256 as lowercase hex (64 characters).
std::string hmac_sha256(std::span<const std::uint8_t> key, std::span<const std::uint8_t> message);
} // namespace venture::digest
