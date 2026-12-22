#pragma once
// A game's settings without the game (BT-133): `--setup --configure` opens the kit's in-game menu in a window of the
// kit's own, settings only (MenuHooks::settings_only: DISPLAY, CONTROLLERS, RESET SETTINGS), for a launcher's
// CONFIGURE. No game files are read, no mission or renderer of the game's starts: the game fills its MenuHooks as for
// the in-game menu (its settings' current and choose save them for its next start), minus window, draw, deliver and
// its clock, which are the kit's here. Esc, DONE or the window closed ends it. A game that answers it says so in its
// --status: Status::configure = kServedConfigure. A game checks serves_configure before serves_setup, which counts
// --configure among the verbs it answers "not a setup this game answers".
#include <string>
#include <vector>

#include "rekit/sdl/game_menu.h"

namespace rekit::sdl {

// `args`: what follows `--setup`. True when the first is --configure.
bool serves_configure(const std::vector<std::string>& args);

// The window, its loop and the menu in it, until the player is done: kSetupReady (rekit/status.h); kSetupFailed when
// no window could be made. `hooks.window`, draw, deliver, pause, resume and runs_on are set here; its log and the rest
// are the game's. The window's title is "<hooks.title> settings". Under RE_KIT_TEST, REKIT_CONFIGURE_KEYS (checks)
// lists keys by SDL's names ("Down,Right,Return"), each pressed and let go on a frame of its own after the first; after
// the last the loop ends as the window closing would.
int run_configure(MenuHooks hooks, const Theme& theme);

}  // namespace rekit::sdl
