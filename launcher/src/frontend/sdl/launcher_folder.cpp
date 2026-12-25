#include "frontend/sdl/launcher_folder.h"
#include "frontend/sdl/family.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "frontend/sdl/launcher_own.h"
#include "rekit/portable.h"

namespace sdlfe::own {

namespace fs = std::filesystem;

const rekit::data_folder::Game& data_game() {
  static const rekit::data_folder::Game g = [] {
    rekit::data_folder::Game k;
    const sdlfe::family::Family& f = sdlfe::family::get();
    k.title = f.box_title, k.configs = {f.settings_file}, k.log_prefix = REKIT_LOG;
    k.plain_names_only = !narrow_paths_utf8();  // before Windows 10 1903 (docs/program.md, The data folder)
    k.path_from_text = [](const std::string& s) { return path_from_config(s); };
    return k;
  }();
  return g;
}

std::string portable_root() {
  const rekit::Portable& p = rekit::portable();
  return p.on ? fs::path(p.data).parent_path().string() : std::string();
}

std::string usual_folder(const char* game) {
  if (const char* env = sdlfe::family::env("USUAL_FOLDER"); env && *env) return env;
  if (!game) game = sdlfe::family::get().own_folder.c_str();
  // Portable (2026-11-30): the game's own portable folder, as the copy installed beside the launcher finds it
  // (<launcher folder>\<game>\user-data), so the launcher and the game share it as they share the usual one.
  if (const std::string root = portable_root(); !root.empty()) return (fs::path(root) / game / rekit::kPortableData).string();
  std::string dir;
  // MW3_PREF_ROOT (checks, BT-135): SDL's pref path under it, as <root>/<family>/<game>; on Windows SDL's ignores
  // APPDATA, so a check's launcher would otherwise reach the real one.
  if (const char* root = sdlfe::family::env("PREF_ROOT"); root && *root) {
    std::error_code ec;
    const fs::path d = fs::u8path(root) / sdlfe::family::get().name / game;
    fs::create_directories(d, ec);
    dir = d.u8string();
  } else if (char* p = SDL_GetPrefPath(sdlfe::family::get().name.c_str(), game)) {
    dir = p, SDL_free(p);
  }
  while (dir.size() > 1 && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
  if (dir.empty()) return dir;
#if defined(REKIT_LAUNCHER_PACKAGE)
  return rekit::data_folder::family_move(dir, data_game());
#else
  return rekit::data_folder::family_move(dir, data_game(), false);
#endif
}

bool check_run(bool hidden, bool shot) {
  if (hidden || shot) return true;
  for (const char* n : {"PREF_ROOT", "LAUNCHER_FRAMES", "LIVE_CHECK", "LAUNCHER_APP_ID", "USUAL_FOLDER", "GAMES_DIR"})
    if (const char* v = sdlfe::family::env(n); v && *v) return true;
  return false;
}

std::string check_run_lacks() {
  const char *usual = sdlfe::family::env("USUAL_FOLDER"), *root = sdlfe::family::env("PREF_ROOT");
  if ((usual && *usual) || (root && *root) || rekit::portable().on) return {};  // a portable copy has its own folder
  return "a check run never uses the player's own folders: " + sdlfe::family::var("USUAL_FOLDER") + " is missing (a scratch folder in place of the usual " +
         sdlfe::family::get().own_folder + " folder; or " + sdlfe::family::var("PREF_ROOT") + ", in place of the one all the games' are in). Not started.";
}

}  // namespace sdlfe::own
