#pragma once
// A game's own Setup on Windows (BT-223, docs/launcher.md, Copies installed without the launcher): which copy is its
// registered install, and its new Setup run into that copy's folder, for UPDATE on a copy that can't update itself.
#include "frontend/sdl/sdl_games.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace sdlfe::games {

// The Setups' uninstall keys of g ("{AppId}_is1"), the newest first (family_games.h's game_places). In checks
// MW3_GAME_APP_IDS ("pm=<AppId>;mw3=<AppId>") names a twin's stand-in, and only that one is looked for.
std::vector<std::string> setup_ids(u::Game g);
bool setup_stand_ins();  // MW3_GAME_APP_IDS is set: a check run may read the registry for them

// A folder Windows lists as an install of a Setup, and for whom.
struct SetupCopy {
  std::string dir;  // as listed, no separator at its end
  bool all_users = false;
  explicit operator bool() const { return !dir.empty(); }
};
using Registered = std::function<std::vector<SetupCopy>(const std::string& id)>;
std::vector<SetupCopy> registered(const std::string& id);  // the registry's, both hives and views; elsewhere none

// The install of g's own newest Setup that `prog` is directly in, by the folders' real paths; none: false. `system`
// false (a check run without stand-ins), or a portable launcher: none.
SetupCopy setup_copy(u::Game g, const std::string& prog, bool system, const Registered& look = registered);
// The new Setup's arguments: no pages, no question, no program closed or Windows restarted by it, for the same users,
// into the same folder.
std::vector<std::string> setup_args(const SetupCopy& copy);

// Its Setup in release r (the catalog's files' windows_setup), null when it names none or r has none.
const u::Asset* setup_asset(u::Game g, const u::Release& r);
// The Setup `file` (fetch_update_file's, checked) run for `copy` and waited for, then `prog` asked its version: ok only
// when that is `tag`'s. `by_itself` is set once it has started: from then on it is never ended, a cancel only stops the
// wait and leaves its file.
Done run_setup(UpdateFile* file, u::Game g, const std::string& tag, const std::string& prog, const SetupCopy& copy,
               const Progress& progress, std::atomic<bool>* by_itself = nullptr);

}  // namespace sdlfe::games
