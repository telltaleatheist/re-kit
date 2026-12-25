// A game the player put at an older version from a file (BT-261): updates by themselves leave it there until the player
// presses UPDATE, or a version after the newest one known then comes out. Kept as "<its version> <that newest one>"; its
// version is "unknown" where its program's file holds none.
#pragma once
#include <string>

namespace sdlfe::core {

// What to keep once `installed` is in from a file; `newest`: the newest version known, "" none. "": nothing is held back.
std::string kept_version(const std::string& installed, const std::string& newest);
// The newest one of `kept`, while it holds `installed` back; "" when it doesn't: another version is there by now, or it
// makes no sense, so that a damaged one never leaves a game without updates.
std::string kept_until(const std::string& kept, const std::string& installed);

}  // namespace sdlfe::core
