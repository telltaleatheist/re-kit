#pragma once
// Where a game page's LINK picker starts (2026-11-30): the folder that most likely holds the player's own copy, its
// program preselected where the platform's picker shows a name (Windows, Mac). The player can still go anywhere.
// docs/launcher.md, the game page (LINK A COPY ALREADY INSTALLED).
#include <functional>
#include <string>
#include <vector>

#include "upgrades/update/games.h"

namespace sdlfe::pick_start {

enum class Os { kWindows, kMac, kLinux };

// What the lookups give, as the start reads them: the real ones from looks() (read only), stand-ins in the tests.
struct Looks {
  Os os = Os::kLinux;
  // Windows: a Setup's InstallLocation by its uninstall key name ("{GUID}_is1"), HKCU then HKLM; "" for none.
  std::function<std::string(const std::string& uninstall_key)> setup_location;
  // Mac: the apps LaunchServices knows by a bundle id, best first.
  std::function<std::vector<std::string>(const std::string& bundle_id)> apps_by_id;
  std::string user_programs;  // Windows: %LOCALAPPDATA%\Programs
  std::string program_files;  // Windows: Program Files
  std::string applications;   // Mac: /Applications
  std::string family_root;    // the recorded family folder ("" none); Linux: else the default one
  std::string home;
};
Looks looks();

// A folder ends with its separator (SDL takes the rest as a file name); a program or app is preselected.
struct Start {
  std::string path;    // "" when none of the places exists: the picker's own default
  std::string source;  // which place gave it, for the log
};
// The first of the game's places that exists, in order (the Windows, Mac and Linux lists are in the .cpp).
Start find(upgrades::update::Game g, const Looks& l);

}  // namespace sdlfe::pick_start
