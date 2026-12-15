#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <set>
#include <span>
#include <string_view>
#include <vector>

namespace venture::lazer {
class GuestApi {
 public:
  GuestApi() = default;
  ~GuestApi();
  GuestApi(const GuestApi&) = delete;
  GuestApi& operator=(const GuestApi&) = delete;

  bool read_bytes(std::uint64_t address, std::uint8_t* out, std::size_t size) const;
  bool write_bytes(std::uint64_t address, const std::uint8_t* data,
                   std::size_t size) const;
  std::uint64_t pattern_scan(std::uint64_t start, std::size_t size,
                             std::string_view pattern) const;
  std::uint64_t module_base(std::string_view name) const;
  std::uint64_t module_size(std::string_view name) const;
  std::uint64_t allocate(std::size_t size);
  bool free(std::uint64_t address);
  bool call(std::uint64_t function, std::span<const std::uint64_t> args,
            std::uint64_t* result) const;

 private:
  mutable std::mutex allocations_mutex_;
  std::set<std::uint64_t> allocations_;
};
}  // namespace venture::lazer
