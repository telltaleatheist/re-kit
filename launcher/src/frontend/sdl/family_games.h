#pragma once
// The family's games as its code knows them (BT-94): defined by the family's own source (rekit_add_launcher's
// SOURCES), never by the module, which names no game. docs/plan-family-launcher.md, The BattleTech layer.
#include <string>
#include <vector>

namespace sdlfe {
namespace family {

// A game the code knows by its place: the catalog's first entries, in this order (a catalog that lacks one is not
// taken). The launcher's older path (MechWarrior 3's and Pirate's Moon's, BT-130) finds its own by key (below).
struct KnownGame {
  std::string key;       // the catalog's key
  std::string kit_id;    // its id in its --status (the setup kit's contract), where known; "" none
  std::string bin_var;   // the variable that names its program beside the launcher, without the prefix ("PM_BIN")
  std::string bin_name;  // that program's file name, without .exe ("mw3pm")
};
const std::vector<KnownGame>& known_games();
inline int place_of(const char* key) {  // a known game's place, -1 for one this family doesn't have
  for (size_t i = 0; i < known_games().size(); ++i)
    if (known_games()[i].key == key) return static_cast<int>(i);
  return -1;
}
inline bool knows(const char* key) { return place_of(key) >= 0; }

// Where a game's copies installed without the launcher are found, by the catalog's key (any game): its Setups'
// uninstall keys (the same every version; the newest first), the folder its Setups used before the family folder, its
// Mac app's bundle id.
struct GamePlace {
  std::string key;
  std::vector<std::string> setups;
  std::string older, bundle;
};
const std::vector<GamePlace>& game_places();

}  // namespace family

// The older path's games, by the catalog's key (BT-177; BT-130 takes the path out when b6 ends): -1 in a family
// without them, whose games are all on the setup kit's contract.
inline const int kMw3At = family::place_of("mw3"), kPmAt = family::place_of("pm"), kMw1At = family::place_of("mw1");
}  // namespace sdlfe
