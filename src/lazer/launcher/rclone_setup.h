#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace venture::launcher {
class RcloneSetup {
public:
  ~RcloneSetup();
  void start(bool enabled, std::function<void()> wake);
  void stop();
  void draw();

private:
  enum class State { inactive, installing, complete, failed };
  std::jthread worker_;
  std::atomic<State> state_ = State::inactive;
  std::mutex error_mutex_;
  std::string error_;
  bool dialog_dismissed_ = false;
  bool failure_dismissed_ = false;
};
} // namespace venture::launcher
