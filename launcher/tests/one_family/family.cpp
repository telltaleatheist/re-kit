// The made-up family's hooks: no game known by place, so none on the older path.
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
