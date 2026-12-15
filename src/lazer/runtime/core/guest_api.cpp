#include "lazer/runtime/core/guest_api.h"

#include "common/log.h"
#include "core/address_space.h"
#include "core/guest_heap.h"
#include "core/linker.h"
#include "core/process.h"
#include "core/thread.h"
#include "platform/memory.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <stdexcept>
#include <utility>

namespace venture::lazer {
namespace {
// Guest memory helpers stay usable when the guest main thread is retired or
// between runs: the work then runs inline on the calling host thread.
void run_guest_memory_work(std::function<void()> work) {
  GuestThread::run_on_main_thread(std::move(work), true);
}

bool valid_range(std::uint64_t address, std::size_t size) {
  return address && size && size <= UINT64_MAX - address;
}

bool in_guest_heap(std::uint64_t address) {
  if (guest_heap::contains(address)) return true;
  const auto [begin, end] = guest_heap::arena64();
  return begin && address >= begin && address < end;
}

bool guest_range_mapped(std::uint64_t address, std::size_t size) {
  if (!valid_range(address, size)) return false;
  const auto end = address + size;
  auto cursor = address;
  while (cursor < end) {
    MemoryRegion region;
    if (AddressSpace::get().find(cursor, &region)) {
      cursor = std::min(end, region.start + region.size);
      continue;
    }
    if (!in_guest_heap(cursor)) return false;
    const auto [heap_begin, heap_end] = guest_heap::arena64();
    const auto stop = heap_begin && cursor >= heap_begin
                          ? std::min(end, heap_end)
                          : std::min(end, align_up(cursor + 1, kGuestPageSize));
    if (stop <= cursor) return false;
    cursor = stop;
  }
  return true;
}

struct WritablePage {
  std::uint64_t address;
  std::uint32_t protection;
};

bool parse_pattern(std::string_view text, std::vector<std::int16_t>& pattern) {
  for (std::size_t offset = 0; offset < text.size();) {
    while (offset < text.size() &&
           std::isspace(static_cast<unsigned char>(text[offset])))
      ++offset;
    if (offset == text.size()) break;
    const auto end = text.find_first_of(" \t\r\n", offset);
    const auto token = text.substr(offset, end == std::string_view::npos
                                              ? text.size() - offset
                                              : end - offset);
    if (token == "?" || token == "??") {
      pattern.push_back(-1);
    } else {
      if (token.size() != 2) return false;
      unsigned int value = 0;
      const auto [parsed, error] =
          std::from_chars(token.data(), token.data() + token.size(), value, 16);
      if (error != std::errc{} || parsed != token.data() + token.size())
        return false;
      pattern.push_back(static_cast<std::int16_t>(value));
    }
    offset = end == std::string_view::npos ? text.size() : end;
  }
  return !pattern.empty();
}

std::uint64_t search_chunk(std::span<const std::uint8_t> bytes,
                           std::span<const std::int16_t> pattern,
                           const std::array<std::size_t, 256>& shifts,
                           std::size_t candidate_count) {
  const auto pattern_size = pattern.size();
  for (std::size_t candidate = 0; candidate < candidate_count;) {
    std::size_t i = pattern_size;
    while (i) {
      --i;
      if (pattern[i] >= 0 &&
          bytes[candidate + i] != static_cast<std::uint8_t>(pattern[i]))
        break;
    }
    if (!i && (pattern[0] < 0 ||
               bytes[candidate] == static_cast<std::uint8_t>(pattern[0])))
      return candidate + 1;
    candidate += shifts[bytes[candidate + pattern_size - 1]];
  }
  return 0;
}
}  // namespace

GuestApi::~GuestApi() {
  std::lock_guard lock(allocations_mutex_);
  for (const auto address : allocations_) AddressSpace::get().free(address);
}

bool GuestApi::read_bytes(std::uint64_t address, std::uint8_t* out,
                          std::size_t size) const {
  if (!out || !guest_range_mapped(address, size)) return false;
  bool result = false;
  run_guest_memory_work([&] {
    result = guest_range_mapped(address, size) &&
             (AddressSpace::get().is_guest_accessible(address, size, false) ||
              in_guest_heap(address)) &&
             platform::read_memory(address, out, size);
  });
  return result;
}

bool GuestApi::write_bytes(std::uint64_t address, const std::uint8_t* data,
                           std::size_t size) const {
  if (!data || !guest_range_mapped(address, size)) return false;
  bool result = false;
  run_guest_memory_work([&] {
    if (!guest_range_mapped(address, size)) return;
    const auto end = address + size;
    const auto first_page = align_down(address, kGuestPageSize);
    if (end > UINT64_MAX - (kGuestPageSize - 1)) return;
    const auto end_page = align_up(end, kGuestPageSize);
    std::vector<WritablePage> writable_pages;
    writable_pages.reserve((end_page - first_page) / kGuestPageSize);
    for (auto page = first_page; page < end_page; page += kGuestPageSize) {
      MemoryRegion region;
      if (!AddressSpace::get().find(page, &region) ||
          (region.prot & kProtWrite))
        continue;
      if (AddressSpace::get().protect(page, kGuestPageSize,
                                      region.prot | kProtWrite) < 0) {
        bool restored = true;
        for (auto it = writable_pages.rbegin(); it != writable_pages.rend(); ++it)
          if (AddressSpace::get().protect(it->address, kGuestPageSize,
                                          it->protection) < 0)
            restored = false;
        if (!restored)
          log::error("mod", "Could not restore guest page permissions after a failed write at {:#x}.",
                     address);
        return;
      }
      writable_pages.push_back({page, region.prot});
    }

    const bool written = platform::write_memory(address, data, size);
    bool restored = true;
    for (auto it = writable_pages.rbegin(); it != writable_pages.rend(); ++it) {
      if (AddressSpace::get().protect(it->address, kGuestPageSize,
                                      it->protection) < 0)
        restored = false;
    }
    if (!restored)
      log::error("mod", "Could not restore guest page permissions after a mod write at {:#x}.",
                 address);
    result = written && restored;
  });
  return result;
}

std::uint64_t GuestApi::pattern_scan(std::uint64_t start, std::size_t size,
                                     std::string_view ida_pattern) const {
  std::vector<std::int16_t> pattern;
  if (!parse_pattern(ida_pattern, pattern) || !valid_range(start, size) ||
      pattern.size() > size || !guest_range_mapped(start, size))
    return 0;
  std::uint64_t result = 0;
  run_guest_memory_work([&] {
    std::array<std::size_t, 256> shifts;
    shifts.fill(pattern.size());
    for (std::size_t i = 0; i + 1 < pattern.size(); ++i) {
      const auto shift = pattern.size() - 1 - i;
      if (pattern[i] < 0) {
        for (auto& value : shifts) value = std::min(value, shift);
      } else {
        auto& value = shifts[static_cast<std::uint8_t>(pattern[i])];
        value = std::min(value, shift);
      }
    }
    for (auto& shift : shifts) shift = std::max<std::size_t>(shift, 1);

    constexpr std::size_t chunk_size = 1 << 20;
    std::vector<std::uint8_t> bytes;
    std::size_t offset = 0;
    while (offset < size) {
      const auto step = std::min(chunk_size, size - offset);
      const auto overlap = std::min(pattern.size() - 1, size - offset - step);
      const auto available = step + overlap;
      bytes.resize(available);
      if (!platform::read_memory(start + offset, bytes.data(), available))
        return;
      const auto candidates = available >= pattern.size()
                                  ? std::min(step, available - pattern.size() + 1)
                                  : 0;
      if (const auto found = search_chunk(bytes, pattern, shifts, candidates)) {
        result = start + offset + found - 1;
        return;
      }
      offset += step;
    }
  });
  return result;
}

std::uint64_t GuestApi::module_base(std::string_view name) const {
  if (name.empty()) return 0;
  std::uint64_t result = 0;
  Linker::get().for_each_image([&](const Library& library) {
    const auto& path = library.path();
    const auto slash = path.find_last_of("/\\");
    const std::string_view filename =
        slash == std::string::npos ? std::string_view(path)
                                   : std::string_view(path).substr(slash + 1);
    if (!result && (library.soname() == name || filename == name))
      result = library.map_start;
  });
  return result;
}

std::uint64_t GuestApi::module_size(std::string_view name) const {
  if (name.empty()) return 0;
  std::uint64_t result = 0;
  Linker::get().for_each_image([&](const Library& library) {
    const auto& path = library.path();
    const auto slash = path.find_last_of("/\\");
    const std::string_view filename =
        slash == std::string::npos ? std::string_view(path)
                                   : std::string_view(path).substr(slash + 1);
    if (!result && (library.soname() == name || filename == name))
      result = library.map_size;
  });
  return result;
}

std::uint64_t GuestApi::allocate(std::size_t size) {
  if (!size) return 0;
  const auto address = AddressSpace::get().allocate(
      size, kProtRead | kProtWrite, "[mod api]");
  if (!address) return 0;
  try {
    std::lock_guard lock(allocations_mutex_);
    allocations_.insert(address);
  } catch (...) {
    AddressSpace::get().free(address);
    throw;
  }
  return address;
}

bool GuestApi::free(std::uint64_t address) {
  std::lock_guard lock(allocations_mutex_);
  const auto found = allocations_.find(address);
  if (found == allocations_.end()) return false;
  AddressSpace::get().free(address);
  allocations_.erase(found);
  return true;
}

bool GuestApi::call(std::uint64_t function,
                    std::span<const std::uint64_t> args,
                    std::uint64_t* result) const {
  if (!result || !function || args.size() > 8 ||
      process_config().isa() != GuestIsa::a64 ||
      !AddressSpace::get().is_guest_executable(function))
    return false;
  std::vector<std::uint64_t> arguments(args.begin(), args.end());
  std::uint64_t value = 0;
  bool called = false;
  GuestThread::run_on_main_thread([&] {
    if (!AddressSpace::get().is_guest_executable(function)) return;
    auto* thread = GuestThread::current();
    if (!thread) throw std::runtime_error("guest main thread context is missing");
    value = thread->call(function, GuestCallArgs{arguments, {}}).x0;
    called = true;
  });
  *result = value;
  return called;
}
}  // namespace venture::lazer
