// SPDX-License-Identifier: GPL-3.0-or-later
#include "common/digest.h"
#include <array>
#include <stdexcept>
#include <algorithm>
#include <limits>
#include <vector>
#include <windows.h>
#include <bcrypt.h>

namespace venture::digest {
namespace {
struct Provider {
  BCRYPT_ALG_HANDLE handle = nullptr;
  explicit Provider(LPCWSTR algorithm) {
    if (BCryptOpenAlgorithmProvider(&handle, algorithm, nullptr, 0) < 0)
      throw std::runtime_error("cannot open digest provider");
  }
  ~Provider() { BCryptCloseAlgorithmProvider(handle, 0); }
};
 BCRYPT_ALG_HANDLE sha256_provider() {
  static Provider instance(BCRYPT_SHA256_ALGORITHM);
  return instance.handle;
}
} // namespace
struct Sha256::State {
  BCRYPT_HASH_HANDLE hash = nullptr;
  ~State() { if (hash) BCryptDestroyHash(hash); }
};
Sha256::Sha256() : state_(std::make_unique<State>()) {
  // Share the immutable provider; each digest owns its mutable hash state.
  if (BCryptCreateHash(sha256_provider(), &state_->hash, nullptr, 0,
                       nullptr, 0, 0) < 0)
    throw std::runtime_error("cannot create SHA-256 hash");
}
Sha256::~Sha256() = default;
void Sha256::update(std::span<const std::uint8_t> bytes) {
  if (!state_) throw std::logic_error("SHA-256 already finished");
  while (!bytes.empty()) {
    const auto count = static_cast<ULONG>(std::min<std::size_t>(bytes.size(), std::numeric_limits<ULONG>::max()));
    if (BCryptHashData(state_->hash, const_cast<PUCHAR>(bytes.data()), count, 0) < 0)
      throw std::runtime_error("cannot update SHA-256 hash");
    bytes = bytes.subspan(count);
  }
}
std::string Sha256::finish() {
  if (!state_) throw std::logic_error("SHA-256 already finished");
  std::array<unsigned char, 32> bytes;
  if (BCryptFinishHash(state_->hash, bytes.data(), bytes.size(), 0) < 0)
    throw std::runtime_error("cannot finish SHA-256 hash");
  state_.reset();
  std::string hex;
  hex.reserve(64);
  for (auto byte : bytes) {
    hex += "0123456789abcdef"[byte >> 4];
    hex += "0123456789abcdef"[byte & 15];
  }
  return hex;
}
std::string md5(std::string_view input) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_MD5_ALGORITHM, nullptr, 0) < 0)
    throw std::runtime_error("cannot open MD5 provider");
  struct Close {
    BCRYPT_ALG_HANDLE handle;
    ~Close() { BCryptCloseAlgorithmProvider(handle, 0); }
  } close{algorithm};

  ULONG object_size = 0, result_size = 0;
  if (BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                        reinterpret_cast<PUCHAR>(&object_size), sizeof(object_size),
                        &result_size, 0) < 0)
    throw std::runtime_error("cannot get MD5 provider size");
  std::vector<std::uint8_t> object(object_size);
  BCRYPT_HASH_HANDLE hash = nullptr;
  if (BCryptCreateHash(algorithm, &hash, object.data(), object_size,
                       nullptr, 0, 0) < 0)
    throw std::runtime_error("cannot create MD5 hash");
  struct Destroy {
    BCRYPT_HASH_HANDLE handle;
    ~Destroy() { BCryptDestroyHash(handle); }
  } destroy{hash};
  std::size_t offset = 0;
  while (offset < input.size()) {
    const auto count = static_cast<ULONG>(std::min<std::size_t>(
        input.size() - offset, std::numeric_limits<ULONG>::max()));
    if (BCryptHashData(hash,
                       reinterpret_cast<PUCHAR>(
                           const_cast<char *>(input.data() + offset)),
                       count, 0) < 0)
      throw std::runtime_error("cannot update MD5 hash");
    offset += count;
  }
  std::array<unsigned char, 16> bytes{};
  if (BCryptFinishHash(hash, bytes.data(), bytes.size(), 0) < 0)
    throw std::runtime_error("cannot finish MD5 hash");
  std::string hex;
  hex.reserve(32);
  for (auto byte : bytes) {
    hex += "0123456789abcdef"[byte >> 4];
    hex += "0123456789abcdef"[byte & 15];
  }
  return hex;
}
} // namespace venture::digest
