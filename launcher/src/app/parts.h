// What the parts of App (app.h) and today's screens share.
#pragma once
#include "app/app.h"

namespace sdlfe::app {

inline std::string series_of(const upgrades::update::CatalogGame& e) { return e.series.empty() ? e.section : e.series; }  // BT-110: its section in a catalog before revision 20
inline const upgrades::update::CatalogGame& entry(int i) { return upgrades::update::catalog_game(upgrades::update::game_at(i)); }

// How long the launcher waits for the game's first frame before it says so
// on its status line: the settings' (20 s), MW3_LAUNCHER_READY_MS for the checks.
inline double ready_wait_ms() {
  const char* e = sdlfe::family::sdl_env("LAUNCHER_READY_MS");
  return e ? std::atof(e) : settings::get(settings::kFirstFrameSeconds) * 1000.0;
}

// ADD FROM MY DISC's line under its name: short enough for the plate at its font (it was cut in the middle).
inline constexpr char kOtherFiles[] = "Click to pick other files";  // under a find
inline constexpr char kAddDiscSub[] = "A disc in a drive, its image, a download (.zip) or any file of it";

// The find screen's words (2026-11-02): what the game needs, and that
// nothing of the player's is changed.
inline const char* const kFindWords =
    "MechWarrior 3 needs your own copy of the game. Show us your disc, a disc image or download (.iso, .cue, .zip), "
    "or a folder where it's installed. We copy what the game needs into your user folder; your disc and any "
    "installed copy are left untouched.";
inline const char* const kFindWordsPm =
    "Pirate's Moon needs your own copy of the game. Show us its disc, a disc image or download (.iso, .cue, .zip), "
    "or a folder where it's installed. We copy what the game needs into its own user folder; your disc and any "
    "installed copy are left untouched.";

// Its list of copies: over it, and under PICK A FILE and PICK A FOLDER.
inline constexpr char kCopiesWords[] = "Pick the copy to use: it is copied into the game's folder, with its music and movies.";
inline constexpr char kCopiesFile[] = "An image, a .zip, or Mech3.exe";
inline constexpr char kCopiesFolder[] = "An installed copy's, or the disc's";

inline const char* const kMw3Name = "MechWarrior 3";  // in the older path's words
inline const char* const kFindSub = "A disc image, a download (.zip .iso), or Mech3.exe in an installed copy";

// mw3.cfg's KEY= value, a path as the file keeps it; "" when none.
inline bool is_appimage(const std::string& p) {
  std::string e = fs::path(p).extension().string();
  for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return e == ".appimage";
}
inline std::string cfg_path(const std::string& write_dir, const std::string& key) {
  std::ifstream f(fs::path(write_dir) / sdlfe::family::get().settings_file);
  std::string line;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind(key + "=", 0) == 0) return own::path_from_config(line.substr(key.size() + 1));
  }
  return {};
}

// A file named as one of a catalog game's releases (its "files" or "assets" pattern, the version or tag left open): the
// rebuild row's LOCATE installs it (BT-117) rather than linking it.
inline bool release_file(const std::string& path) {
  using namespace upgrades::update;
  const std::string name = fs::u8path(path).filename().string();
  auto fits = [&](const std::string& pattern) {
    const size_t open = pattern.find('{'), close = pattern.rfind('}');
    if (pattern.empty() || open == std::string::npos || close == std::string::npos) return !pattern.empty() && name == pattern;
    const std::string head = pattern.substr(0, open), tail = pattern.substr(close + 1);
    return name.size() > head.size() + tail.size() && name.compare(0, head.size(), head) == 0 &&
           name.compare(name.size() - tail.size(), tail.size(), tail) == 0;
  };
  for (int g = 0; g < game_count(); ++g) {
    const CatalogGame& e = catalog_game(game_at(g));
    for (int p = 0; p < 3; ++p)
      if (fits(e.file[p]) || fits(e.asset[p])) return true;
    if (fits(e.windows_setup)) return true;
  }
  return false;
}

// How often the catalog is fetched again while open: the settings' (every 4 hours, never under 4; 0 never),
// MW3_CATALOG_EVERY_S for the checks.
inline Uint64 catalog_every_ms() {
  const char* s = sdlfe::family::sdl_env("CATALOG_EVERY_S");
  const long v = s ? std::strtol(s, nullptr, 10) : 0;
  if (v > 0) return static_cast<Uint64>(v) * 1000;
  const double h = settings::get(settings::kCatalogEveryHours);
  return h > 0 ? static_cast<Uint64>(h * 3600 * 1000) : Uint64{1} << 62;
}

// A game's --status (rekit/status.h): a kit game's for its card; MechWarrior 3's and Pirate's Moon's for their panels
// (b2), with the user folder the launcher knows for each. At the start (starting_) only asked, on its own thread:
// status_collect takes the answers.

inline constexpr char kNotOurs[] = "not asked: its program file carries no version of ours";
// An ask's limit: the settings' (10 s where the launcher waits on it, 30 s on its own thread); MW3_STATUS_SECONDS
// (checks) for both.
inline int status_seconds(settings::Id which) {
  const char* env = sdlfe::family::sdl_env("STATUS_SECONDS");
  return env && std::atoi(env) > 0 ? std::atoi(env) : settings::whole(which);
}

inline std::string own_join(const std::vector<std::string>& v) {  // "music, movies"
  std::string out;
  for (const std::string& w : v) out += (out.empty() ? "" : ", ") + w;
  return out;
}

}  // namespace sdlfe::app
