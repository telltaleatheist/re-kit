#pragma once
// The family's games as its code knows them (BT-94): defined by the family's own source (rekit_add_launcher's
// SOURCES), never by the module, which names no game. docs/plan-family-launcher.md, The BattleTech layer.
#include <string>
#include <vector>

namespace sdlfe {
// The older path's games by place (the family's first known games; BT-130 takes the path out when b6 ends).
constexpr int kMw3At = 0, kPmAt = 1, kMw1At = 2;
}  // namespace sdlfe

namespace sdlfe::family {

// A game the code knows by its place: the catalog's first entries, in this order (a catalog that lacks one is not
// taken). The launcher's older path (MechWarrior 3's and Pirate's Moon's, BT-130) reads the first ones by place.
struct KnownGame {
  std::string key;       // the catalog's key
  std::string kit_id;    // its id in its --status (the setup kit's contract), where known; "" none
  std::string bin_var;   // the variable that names its program beside the launcher, without the prefix ("PM_BIN")
  std::string bin_name;  // that program's file name, without .exe ("mw3pm")
};
const std::vector<KnownGame>& known_games();
inline bool knows(const char* key) {
  for (const KnownGame& g : known_games())
    if (g.key == key) return true;
  return false;
}

// Where a game's copies installed without the launcher are found, by the catalog's key (any game): its Setups'
// uninstall keys (the same every version; the newest last), the folder its Setups used before the family folder, its
// Mac app's bundle id.
struct GamePlace {
  std::string key;
  std::vector<std::string> setups;
  std::string older, bundle;
};
const std::vector<GamePlace>& game_places();

}  // namespace sdlfe::family
