// SPDX-License-Identifier: GPL-3.0-or-later
#include "common/digest.h"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

namespace venture::digest {
namespace {
std::array<std::uint8_t, 32> sha256_bytes(std::span<const std::uint8_t> bytes) {
  Sha256 hash;
  hash.update(bytes);
  const std::string hex = hash.finish();
  if (hex.size() != 64) throw std::runtime_error("unexpected SHA-256 length");
  auto nibble = [](char c) -> std::uint8_t {
    if (c >= '0' && c <= '9') return std::uint8_t(c - '0');
    if (c >= 'a' && c <= 'f') return std::uint8_t(c - 'a' + 10);
    throw std::runtime_error("unexpected SHA-256 digit");
  };
  std::array<std::uint8_t, 32> out{};
  for (std::size_t i = 0; i < out.size(); ++i)
    out[i] = std::uint8_t(nibble(hex[2 * i]) << 4 | nibble(hex[2 * i + 1]));
  return out;
}
} // namespace

std::string hmac_sha256(std::span<const std::uint8_t> key, std::span<const std::uint8_t> message) {
  std::array<std::uint8_t, 64> block{};
  if (key.size() > block.size()) {
    const auto hashed = sha256_bytes(key);
    std::copy(hashed.begin(), hashed.end(), block.begin());
  } else {
    std::copy(key.begin(), key.end(), block.begin());
  }
  std::vector<std::uint8_t> inner(block.size() + message.size());
  for (std::size_t i = 0; i < block.size(); ++i) inner[i] = std::uint8_t(block[i] ^ 0x36);
  std::copy(message.begin(), message.end(), inner.begin() + std::ptrdiff_t(block.size()));
  const auto inner_hash = sha256_bytes(inner);
  std::array<std::uint8_t, 64 + 32> outer{};
  for (std::size_t i = 0; i < block.size(); ++i) outer[i] = std::uint8_t(block[i] ^ 0x5c);
  std::copy(inner_hash.begin(), inner_hash.end(), outer.begin() + std::ptrdiff_t(block.size()));
  const auto result = sha256_bytes(outer);
  std::string hex;
  hex.reserve(64);
  for (auto byte : result) {
    hex += "0123456789abcdef"[byte >> 4];
    hex += "0123456789abcdef"[byte & 15];
  }
  return hex;
}

std::string sha256(std::span<const std::uint8_t> bytes) {
  Sha256 hash;
  hash.update(bytes);
  return hash.finish();
}
std::string sha256(std::istream& input) {
  Sha256 hash;
  std::array<std::uint8_t, 65536> bytes;
  while (input.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) || input.gcount())
    hash.update(std::span(bytes).first(static_cast<std::size_t>(input.gcount())));
  if (!input.eof() || input.bad()) throw std::runtime_error("cannot read SHA-256 input");
  return hash.finish();
}
} // namespace venture::digest
