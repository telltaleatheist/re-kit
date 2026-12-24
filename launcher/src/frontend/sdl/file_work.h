// The code that writes and removes a player's files (sdl_games.h, game_setup.h), as the core's actions call it
// (core/installs.h).
#pragma once
#include "core/installs.h"

namespace sdlfe::games {

// How long a game's handed-over update or removal is waited for (G3: 10 minutes); MW3_LAUNCHER_UPDATE_WAIT (checks): shorter.
int update_wait_seconds();
core::FileWork file_work();  // every one set (Installs::missing)

}  // namespace sdlfe::games
