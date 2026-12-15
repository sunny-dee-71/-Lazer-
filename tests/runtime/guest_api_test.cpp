#include "core/address_space.h"
#include "core/thread.h"
#include "lazer/runtime/core/guest_api.h"
#include "platform/memory.h"

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

using namespace venture;

TEST_CASE("guest mod API validates memory, scans patterns, allocates and calls on the game thread") {
  AddressSpace::get().initialize(GuestIsa::a64);
  lazer::GuestApi api;
  const auto code = api.allocate(kGuestPageSize);
  const auto data = api.allocate(kGuestPageSize);
  const auto scan_region = api.allocate((1u << 20) + kGuestPageSize);
  REQUIRE(code);
  REQUIRE(data);
  REQUIRE(scan_region);
  CHECK(api.allocate(0) == 0);
  CHECK_FALSE(api.free(code + 1));
  CHECK(api.module_base("lib-not-loaded.so") == 0);
  CHECK(api.module_size("lib-not-loaded.so") == 0);
  std::array<std::uint8_t, 8> bytes{};
  CHECK_FALSE(api.read_bytes(0, bytes.data(), bytes.size()));
  CHECK_FALSE(api.read_bytes(UINT64_MAX - 2, bytes.data(), bytes.size()));
  CHECK_FALSE(api.write_bytes(0, bytes.data(), bytes.size()));
  std::uint64_t result = 0;
  CHECK_FALSE(api.call(code + kGuestPageSize, {}, &result));

  constexpr std::array<std::uint32_t, 4> instructions{
      0xb9400001, 0x34ffffe1, 0xd65f03c0, 0x8b010000};
  REQUIRE(platform::write_memory(code, instructions.data(), sizeof(instructions)));
  constexpr std::uint32_t ret = 0xd65f03c0;
  REQUIRE(platform::write_memory(code + sizeof(instructions), &ret, sizeof(ret)));
  constexpr std::array<std::uint32_t, 8> sum_eight{
      0x8b010000, 0x8b020000, 0x8b030000, 0x8b040000,
      0x8b050000, 0x8b060000, 0x8b070000, 0xd65f03c0};
  REQUIRE(platform::write_memory(code + 64, sum_eight.data(),
                                 sizeof(sum_eight)));
  REQUIRE(AddressSpace::get().protect(code, kGuestPageSize,
                                      kProtRead | kProtExec) == 0);

  const std::uint32_t zero = 0;
  REQUIRE(platform::write_memory(data, &zero, sizeof(zero)));
  std::promise<void> started;
  auto ready = started.get_future();
  std::promise<void> finished;
  auto done = finished.get_future();
  std::jthread guest([&] {
    bool signalled = false;
    std::unique_ptr<GuestThread> thread;
    try {
      thread = std::make_unique<GuestThread>(1);
      thread->attach_to_current_host_thread();
      signalled = true;
      started.set_value();
      thread->call(code, {data});
      thread->detach_from_current_host_thread();
      finished.set_value();
    } catch (...) {
      const auto error = std::current_exception();
      if (!signalled) started.set_exception(error);
      if (thread && GuestThread::current() == thread.get()) {
        try {
          thread->detach_from_current_host_thread();
        } catch (const std::exception& cleanup_error) {
          std::cerr << "guest API test cleanup failed: " << cleanup_error.what()
                    << '\n';
        } catch (...) {
          std::cerr << "guest API test cleanup failed with an unknown error\n";
        }
      }
      finished.set_exception(error);
    }
  });
  struct StopGuest {
    GuestAddr flag;
    ~StopGuest() {
      const std::uint32_t one = 1;
      platform::write_memory(flag, &one, sizeof(one));
    }
  } stop_guest{data};
  REQUIRE(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
  ready.get();
  bool guest_running = false;
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::seconds(5);
  while (std::chrono::steady_clock::now() < deadline) {
    try {
      GuestThread::run_on_main_thread([] {});
      guest_running = true;
      break;
    } catch (const std::runtime_error&) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }
  REQUIRE(guest_running);

  REQUIRE(api.read_bytes(code + 12, bytes.data(), bytes.size()));
  CHECK(bytes[0] == 0x00);
  CHECK(bytes[1] == 0x00);
  CHECK(bytes[2] == 0x01);
  CHECK(bytes[3] == 0x8b);
  CHECK(api.pattern_scan(code, kGuestPageSize, "00 00 01 8B C0 03 5F D6") ==
        code + 12);
  CHECK(api.pattern_scan(code, kGuestPageSize, "00 00 ?? 8B C0 ? 5F D6") ==
        code + 12);
  CHECK(api.pattern_scan(code, kGuestPageSize, "DE AD BE EF") == 0);
  constexpr std::array<std::uint8_t, 8> boundary_pattern{
      0xa1, 0xb2, 0xc3, 0xd4, 0xe5, 0xf6, 0x17, 0x28};
  REQUIRE(platform::write_memory(scan_region + (1u << 20) - 4,
                                 boundary_pattern.data(),
                                 boundary_pattern.size()));
  CHECK(api.pattern_scan(scan_region, (1u << 20) + kGuestPageSize,
                         "A1 B2 C3 D4 E5 F6 17 28") ==
        scan_region + (1u << 20) - 4);

  const std::array<std::uint8_t, 8> code_bytes{
      0x00, 0x00, 0x01, 0xcb, 0xc0, 0x03, 0x5f, 0xd6};
  REQUIRE(api.write_bytes(code + 12, code_bytes.data(), code_bytes.size()));
  MemoryRegion region;
  REQUIRE(AddressSpace::get().find(code, &region));
  CHECK(region.prot == (kProtRead | kProtExec));
  REQUIRE(api.read_bytes(code + 12, bytes.data(), bytes.size()));
  CHECK(bytes[3] == 0xcb);

  const std::array<std::uint64_t, 2> args{19, 23};
  REQUIRE(api.call(code + 12, args, &result));
  CHECK(result == UINT64_MAX - 3);
  const std::array<std::uint64_t, 8> eight_args{1, 2, 3, 4, 5, 6, 7, 8};
  REQUIRE(api.call(code + 64, eight_args, &result));
  CHECK(result == 36);
  const std::array<std::uint64_t, 9> too_many_args{};
  CHECK_FALSE(api.call(code + 64, too_many_args, &result));

  const std::uint32_t one = 1;
  REQUIRE(api.write_bytes(data, reinterpret_cast<const std::uint8_t*>(&one),
                         sizeof(one)));
  REQUIRE(done.wait_for(std::chrono::seconds(5)) == std::future_status::ready);
  done.get();
  guest.join();
  CHECK(api.free(data));
  CHECK(api.free(code));
  CHECK(api.free(scan_region));
  CHECK_FALSE(api.free(code));
}
