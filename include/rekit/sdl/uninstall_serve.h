#pragma once
// A game removed at the launcher's asking (BT-99; docs/plan-family-launcher.md, section 3):
//
//   game --uninstall [--remove-saves]
//
// No window. UpdateMessage lines (rekit/status.h) on stdout, `done` on the last; a "cancel" line on stdin before the
// removal starts stops it. What goes is uninstall_plan's (rekit/sdl/update.h): a copy the launcher installed, or a
// Windows Setup copy through its uninstaller. The saves and settings stay unless --remove-saves is given, so running
// it by hand never loses them. On Windows a helper does the removal once this process has ended: the last line says
// `pending` and names it; the launcher waits for it to go, then looks for the program.
//
// Exit: 0 done or handed over, 1 cancelled, 2 refused or failed (the last line's `why`, a player's words).
#include <string>
#include <vector>

#include "rekit/sdl/update.h"

namespace rekit::sdl {

// `args`: the program's arguments after its name. True when they start with --uninstall.
bool serves_uninstall(const std::vector<std::string>& args);

// What the game's --status says in `uninstall`: kServedUninstall.
int served_uninstall();

// Answers it. `args`: what follows --uninstall. `kind`: this copy's install kind; `user_folder`: the game's.
int serve_uninstall(const UpdateSource& src, InstallKind kind, const std::string& user_folder, const std::vector<std::string>& args);

}  // namespace rekit::sdl
