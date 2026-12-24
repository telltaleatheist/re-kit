// The tests' family: its first two games are the older path's (family_games.h, kMw3At and kPmAt), so that its actions are
// asked for too; the rest know the kit's contract alone.
#include "frontend/sdl/family_games.h"

namespace sdlfe::family {
const std::vector<KnownGame>& known_games() {
  static const std::vector<KnownGame> two = {{"mw3", "mw3", "MW3_BIN", "mw3"}, {"pm", "pm", "PM_BIN", "pm"}};
  return two;
}
const std::vector<GamePlace>& game_places() {
  static const std::vector<GamePlace> none;
  return none;
}
}  // namespace sdlfe::family
