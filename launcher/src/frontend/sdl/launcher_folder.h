#pragma once
// The launcher's own folders (launcher split b6, 2026-11-26; docs/launcher-split.md): its write dir at the start and
// MY DATA FOLDER, on the setup kit's rekit/data_folder directly, as data_folder_start.h and mech3/data_folder do for
// the games. Pirate's Moon's old nested folder (mech3::data_folder::adopt_nested) is mw3pm's own: it adopts it at its
// every start, its status included, before the launcher reads where its data is.
#include <string>

#include "rekit/data_folder.h"

namespace sdlfe::own {

// The launcher's data folder as it tells the kit (the family's settings file; the launcher's own narrow_paths_utf8 and
// path_from_config). BattleTech's is MechWarrior 3's: the same record mech3::data_folder gives, so a move reads the same.
const rekit::data_folder::Game& data_game();

// A portable launcher's folder (rekit/portable.h: portable.txt beside it on Windows), the family root it installs the
// games into; "" when it isn't portable.
std::string portable_root();

// The usual place, <family>/<game> (none: the launcher's own_folder, family.h), or a portable launcher's <its folder>/<game>/user-data; MW3_USUAL_FOLDER names another (checks). An earlier <old_folder>/<game> is moved
// across once in a package (rekit::data_folder::family_move), never in a development build.
// MW3_PREF_ROOT (checks): SDL's pref path is <it>/<family>/<game> instead.
std::string usual_folder(const char* game = nullptr);

// A check run (BT-201): hidden, a shot, or started with one of the checks' variables. It never reads or writes the
// player's own folders: no game looked for on this computer, no family record, no taskbar pins.
bool check_run(bool hidden, bool shot);
// Why a check run can't start, naming the variable missing; "" when it has a stand-in for the usual folder.
std::string check_run_lacks();

// `dir` set to the folder to use, through the pointer. One that cannot be used is said and asked about again (a
// drive to connect), never replaced by a fresh folder: false when the player quits, or at once when `ask` is false.
bool data_folder_at_start(std::string* dir, bool ask, bool* pointer = nullptr);

}  // namespace sdlfe::own
