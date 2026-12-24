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
    k.title = f.box_title, k.configs = {f.settings_file}, k.log_prefix = "mw3: ";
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

namespace {

// Windows before 10 1903: a folder of the program's or the data with letters outside ASCII fails in odd ways, so it
// is said at the start (docs/program.md, Names on Windows).
bool names_usable(const std::string& data, bool ask) {
  if (narrow_paths_utf8()) return true;
  const char* base = SDL_GetBasePath();
  const std::string program = base ? base : "";
  auto plain = [](const std::string& s) {
    for (const char c : s)
      if (static_cast<unsigned char>(c) >= 0x80) return false;
    return true;
  };
  if (plain(program) && plain(data)) return true;
  const std::string text = "This version of Windows cannot use a folder whose name has letters outside plain English "
                           "(it needs Windows 10 version 1903 or later):\n\n" + (plain(program) ? data : program);
  std::fprintf(stderr, "mw3: %s\n", text.c_str());
  if (ask) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, sdlfe::family::get().box_title.c_str(), text.c_str(), nullptr);
  return false;
}

}  // namespace

bool data_folder_at_start(std::string* dir, bool ask, bool* pointer) {
  const std::string usual = usual_folder();
  for (;;) {
    rekit::data_folder::Resolved r;
    if (rekit::portable().on) r.dir = usual;  // a portable copy follows no data-folder pointer (rekit/portable.h)
    else r = rekit::data_folder::resolve(usual, data_game());
    if (pointer) *pointer = r.pointer;
    if (r.error.empty()) {
      *dir = r.dir;
      return names_usable(r.dir, ask);
    }
    std::fprintf(stderr, "mw3: %s\n", r.error.c_str());
    if (!ask) return false;
    const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Try again"},
                                                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}};
    SDL_MessageBoxData box{};
    box.flags = SDL_MESSAGEBOX_ERROR, box.title = sdlfe::family::get().box_title.c_str(), box.message = r.error.c_str();
    box.numbuttons = 2, box.buttons = buttons;
    int chose = 0;
    if (!SDL_ShowMessageBox(&box, &chose) || chose != 1) return false;
  }
}

}  // namespace sdlfe::own
