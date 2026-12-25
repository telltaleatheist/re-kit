// The two lists the base asks a launcher's own code for. Both are for games older than the base: leave them empty.
#include "frontend/sdl/family_games.h"

namespace sdlfe::family {
const std::vector<KnownGame>& known_games() {
  static const std::vector<KnownGame> none;
  return none;
}
const std::vector<GamePlace>& game_places() {
  static const std::vector<GamePlace> none;
  return none;
}
}  // namespace sdlfe::family
