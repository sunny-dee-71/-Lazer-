#pragma once

namespace venture {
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
