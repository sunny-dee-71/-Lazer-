#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace venture {

class FridaScriptBackend {
 public:
  using Handle = std::uint64_t;
  virtual ~FridaScriptBackend() = default;
  virtual bool load(std::string_view owner, std::string_view name,
                    std::string_view source, Handle& handle,
                    std::string& error) = 0;
  // Calls the script's rpc.exports.enable() or rpc.exports.disable().
  virtual bool set_enabled(std::string_view owner, Handle handle,
                           bool enabled, std::string& error) {
    (void)owner;
    (void)handle;
    (void)enabled;
    error = "Frida backend does not support script lifecycle exports.";
    return false;
  }
  virtual bool unload(std::string_view owner, Handle handle,
                      std::string& error) = 0;
};

// Configure an authorized JavaScript runtime before loading game mods.
// The backend must outlive the runtime's GameModsLifetime.
void configure_frida_script_backend(FridaScriptBackend* backend);

void load_game_mods();
void unload_game_mods();

class GameModsLifetime {
 public:
  GameModsLifetime();
  ~GameModsLifetime();
  GameModsLifetime(const GameModsLifetime&) = delete;
  GameModsLifetime& operator=(const GameModsLifetime&) = delete;
};
}  // namespace venture
