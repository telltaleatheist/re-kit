// mw3launcher (ours, not original code; docs/launcher.md, The two programs;
// docs/games-layout.md): the rebuild's main icon. It finds the install, runs
// SETUP and starts the game the player picks as its own program, mw3 beside
// it, hiding while the game runs. mw3 itself starts without it.
//
//   mw3launcher [--version] [--write-dir DIR] [--windowed | --window WxH] [--nosound] [--no-import]
//               [--launcher-shot FILE [--launcher-screen main|setup|work|notes|found]]
//               [--launcher-play] [--launcher-mw1] [--own-pages]
//   mw3launcher --check-pages PACKAGE.zip | --names   (docs/plan-launcher-pages.md, 3.7)
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "platform/pointer_hands_off.h"
#include "core/locks.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/family_games.h"
#include "frontend/sdl/crash_report.h"
#include "frontend/sdl/launcher_folder.h"
#include "frontend/sdl/launcher.h"
#include "frontend/sdl/launcher_own.h"
#include "frontend/sdl/launcher_pins.h"
#include "frontend/sdl/one_window.h"
#include "frontend/sdl/run_log.h"
#include "frontend/sdl/sdl_child.h"
#include "frontend/sdl/sdl_update.h"  // clear_update_leftovers
#include "rekit/code_page.h"
#include "rekit/portable.h"

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifndef _WIN32
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;

// This program's own folder (an app bundle's Contents/MacOS, the AppImage's
// usr/bin), where the game is too; SDL_GetBasePath is the bundle's Resources.
fs::path own_dir() {
#if defined(__APPLE__)
  char buf[4096];
  uint32_t n = sizeof buf;
  if (_NSGetExecutablePath(buf, &n) == 0) return fs::weakly_canonical(fs::path(buf)).parent_path();
#elif defined(_WIN32)
  wchar_t buf[4096];
  const DWORD n = GetModuleFileNameW(nullptr, buf, 4096);
  if (n > 0 && n < 4096) return fs::path(std::wstring(buf, n)).parent_path();
#else
  std::error_code ec;
  const fs::path self = fs::read_symlink("/proc/self/exe", ec);
  if (!ec) return self.parent_path();
#endif
  const char* base = SDL_GetBasePath();
  return base ? fs::path(base) : fs::path(".");
}

// A program beside us; the variable names another (checks: a stand-in).
std::string beside(const char* env, const char* name) {
  if (const char* e = std::getenv(env)) return e;
#if defined(_WIN32)
  const fs::path p = own_dir() / (std::string(name) + ".exe");
#else
  const fs::path p = own_dir() / name;
#endif
  std::error_code ec;
  return fs::is_regular_file(p, ec) ? p.string() : std::string();
}

// The settings file's install= and mw1_game= (BattleTech's mw3.cfg: MechWarrior 3's own, shared).
void read_config(const std::string& write_dir, sdlfe::LauncherOptions& o) {
  std::ifstream f(fs::path(write_dir) / sdlfe::family::get().settings_file);
  std::string line;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("install=", 0) == 0) o.cfg_install = sdlfe::own::path_from_config(line.substr(8));
    if (line.rfind("mw1_game=", 0) == 0) o.cfg_mw1_game = sdlfe::own::path_from_config(line.substr(9));
    if (line.rfind("pm_install=", 0) == 0) o.cfg_pm_install = sdlfe::own::path_from_config(line.substr(11));
    if (line.rfind("pm_notes=", 0) == 0) o.cfg_pm_notes = line.substr(9);
    if (line.rfind("mw3_notes=", 0) == 0) o.cfg_mw3_notes = line.substr(10);
  }
}

}  // namespace

int main(int argc, char** argv) {
  sdlfe::live_output();  // before the first line
  sdlfe::family::tell_kit();  // before any folder is looked up
  if (sdlfe::crash_box_main(argc, argv)) return 0;
#ifndef _WIN32
  // MW3 alone's AppImage starts this launcher: asked its status, or started by another launcher that linked it
  // (docs/launcher.md, Copies installed without the launcher), it is the game beside this one that answers.
  for (int i = 1; i < argc && sdlfe::kMw3At >= 0; ++i)
    if (const std::string s = argv[i]; s == "--status" || s == "--setup" || s == "--ready-file") {
      const sdlfe::family::KnownGame& mw3 = sdlfe::family::known_games().at(sdlfe::kMw3At);
      if (const std::string game = beside(sdlfe::family::var(mw3.bin_var.c_str()).c_str(), mw3.bin_name.c_str()); !game.empty()) {
        argv[0] = const_cast<char*>(game.c_str());
        execv(game.c_str(), argv);
        std::perror((sdlfe::family::get().program + ": the game beside it").c_str());
        return 1;
      }
      break;
    }
#endif
  const std::string appimage_kept = sdlfe::keep_appimage_from_children();  // before any program is started
  sdlfe::lower_open_file_limit();  // BT-96: each program started quickly
#if defined(REKIT_WINDOW)
  if (argc > 1 && std::strcmp(argv[1], "--check-pages") == 0)  // before any folder of the player's is found, made or read
    return sdlfe::check_launcher_pages({argv + 2, argv + argc}, own_dir().string());
#endif
  // Every program it starts knows the launcher started it (re-setup-kit's RE_LAUNCHER, read as non-empty: no update
  // check or prompt of the game's own, no setup hint; 2026-11-28, no launcher had set it). SDL's environment, which
  // the programs get; this process reads none of the kit's RE_LAUNCHER checks.
  SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "RE_LAUNCHER", *REKIT_LAUNCHER_VERSION ? REKIT_LAUNCHER_VERSION : "1", true);
  // A game's RE_UPDATE_AVAILABLE is this launcher's find for that game alone, set on its own start (ChildEnv): never one
  // this process was given.
  const bool update_env_given = SDL_getenv(sdlfe::kUpdateAvailableEnv) != nullptr;
  SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), sdlfe::kUpdateAvailableEnv);
  sdlfe::LauncherOptions o;
  bool windowed = false, window_given = false, hidden_log = false, after_update = false;
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
    if (s == "--version") {  // as mw3's: the build (the package's version), nothing opened or written
      std::printf("%s %s\n", sdlfe::family::get().program_words.c_str(), REKIT_LAUNCHER_VERSION);
      return 0;
    }
    if (s == "--write-dir") o.write_dir = next();
    else if (s == "--windowed") windowed = true;
    else if (s == "--window") {
      const std::string v = next();
      if (std::sscanf(v.c_str(), "%dx%d", &o.win_w, &o.win_h) == 2) window_given = true;
    } else if (s == "--nosound") o.sound = false;
    else if (s == "--hidden") o.hidden = true, platform::set_pointer_hands_off(true);  // no picker, no pointer
    else if (s == "--no-import") o.no_import = true;
    else if (s == "--own-pages") o.own_pages = true;
    else if (s == "--launcher-shot") o.shot = next(), hidden_log = true, platform::set_pointer_hands_off(true);
    else if (s == "--launcher-screen") o.screen = next();
    else if (s == "--launcher-play") o.play = true;
    else if (s == "--launcher-mw1") o.play_mw1 = true;
    else if (s == "--launcher-pm") o.play_pm = true;
    else if (s == "--after-update") after_update = true;  // opened again by its own Setup (installer.iss, /RELAUNCH)
    else {
      std::fprintf(stderr,
                   "usage: %s [--version] [--write-dir DIR] [--windowed | --window WxH] [--nosound] [--hidden] [--no-import]\n"
                   "    [--launcher-shot FILE [--launcher-screen main|setup|work|notes|found]] [--launcher-play] [--launcher-mw1]\n"
                   "    [--after-update] [--own-pages]\n"
                   "or: --check-pages PACKAGE.zip | --names\n", sdlfe::family::get().program.c_str());
      return 2;
    }
  }
  if (platform::pointer_hands_off()) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");  // as mw3_main: no focus taken
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "%s: SDL_Init: %s\n", sdlfe::family::get().program.c_str(), SDL_GetError());
    return 1;
  }
  // Portable (rekit/portable.h; Windows): portable.txt beside the launcher keeps its files in its folder. Set before any
  // folder or family lookup: the usual folders, the family record and the catalog cache all follow it.
  const rekit::Portable portable = rekit::portable_mode(own_dir().string());
  rekit::use_portable(portable);
  const bool write_dir_given = !o.write_dir.empty();
  o.check = sdlfe::own::check_run(o.hidden, hidden_log);
  if (const std::string lacks = o.check ? sdlfe::own::check_run_lacks() : std::string(); !lacks.empty()) {
    sdlfe::RunLog refused;
    if (write_dir_given && !hidden_log) {  // its log too: a Windows launcher has no console
      std::error_code made;
      fs::create_directories(o.write_dir, made);
      if (!sdlfe::log_to_file(o.write_dir, sdlfe::family::get().program.c_str())) refused.open(o.write_dir, sdlfe::family::get().program.c_str());
    }
    std::printf("%s: %s\n", sdlfe::family::get().program.c_str(), lacks.c_str());
    std::fflush(nullptr);
    SDL_Quit();
    return 2;
  }
  o.write_dir_fixed = write_dir_given;
  bool pointer = false;  // --write-dir wins; else the usual folder, or the one its pointer names
  if (!write_dir_given && !sdlfe::own::data_folder_at_start(&o.write_dir, !hidden_log && !o.hidden, &pointer)) {
    SDL_Quit();
    return 1;
  }
  while (o.write_dir.size() > 1 && o.write_dir.back() == '/') o.write_dir.pop_back();
  std::error_code ec;
  // A launcher ran here before (the counts, docs/launcher.md): read before this start writes its log.
  o.launcher_seen = o.write_dir.empty() || fs::exists(fs::path(o.write_dir) / (sdlfe::family::get().program + ".log"), ec) ||
                    fs::exists(fs::path(o.write_dir) / sdlfe::kVersionRecord, ec);
  if (!o.write_dir.empty()) fs::create_directories(o.write_dir, ec);
  // Open in the data folder (core/locks.h), before anything is written there: not while another launcher moves it.
  o.locks = std::make_shared<sdlfe::core::Locks>();
  if (!o.write_dir.empty() && !o.locks->open(o.write_dir, 0)) {
    const bool free = o.locks->open(o.write_dir);
    std::string now = o.write_dir;  // its pointer may name the new one by now
    if (free && !write_dir_given) sdlfe::own::data_folder_at_start(&now, false, &pointer);
    while (now.size() > 1 && now.back() == '/') now.pop_back();
    if (!free || (now != o.write_dir && !o.locks->open(o.write_dir = now))) {
      const char* words = "Another launcher is moving your data folder. Open this one again when that has ended.";
      std::printf(REKIT_LOG "launcher: %s\n", words);
      if (!hidden_log && !o.hidden) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, sdlfe::family::get().launcher.c_str(), words, nullptr);
      SDL_Quit();
      return 1;
    }
  }
#if defined(REKIT_WINDOW)
  if (!hidden_log && !o.locks->folder().empty()) {  // before the log: it is the first one's
    sdlfe::Came what;
    for (const auto& [wanted, at] : {std::pair{o.play, sdlfe::kMw3At}, {o.play_pm, sdlfe::kPmAt}, {o.play_mw1, sdlfe::kMw1At}})
      if (wanted && at >= 0) what.games.push_back(sdlfe::family::known_games().at(at).key);
    for (;;) {
      const sdlfe::Only is = sdlfe::only_launcher(o.locks.get(), what);
      if (is == sdlfe::Only::kFirst) break;
      if (is == sdlfe::Only::kHanded) {
        std::printf(REKIT_LOG "launcher: one is open already: it comes to the front\n");
        SDL_Quit();
        return 0;
      }
      const std::string words = "The " + sdlfe::family::get().launcher + " is open already, but it doesn't answer. It may be busy: try again in a moment. If that doesn't help, restart the computer.";
      std::printf(REKIT_LOG "launcher: %s\n", words.c_str());
      const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Close"}, {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Try again"}};
      const SDL_MessageBoxData box = {SDL_MESSAGEBOX_INFORMATION, nullptr, sdlfe::family::get().launcher.c_str(), words.c_str(), 2, buttons, nullptr};
      int pressed = 0;
      if (o.hidden || !SDL_ShowMessageBox(&box, &pressed) || pressed != 1) {
        SDL_Quit();
        return 3;
      }
    }
  }
#endif
  // Its own log beside the game's: mw3launcher.log (the game's is mw3.log).
  sdlfe::RunLog run_log;
  if (!hidden_log && !sdlfe::log_to_file(o.write_dir, sdlfe::family::get().program.c_str()) && !o.write_dir.empty())
    run_log.open(o.write_dir, sdlfe::family::get().program.c_str());
  if (sdlfe::kMw3At >= 0) sdlfe::own::repair_old_names(o.write_dir);  // its older builds' names
#if defined(_WIN32)
  // The player's taskbar pins to a launcher copy that is gone, pointed here: only by the Setup's registered install,
  // so a portable or development copy never takes them (launcher_pins.h).
  if ((!o.check || sdlfe::family::env("PINS_DIR")) && sdlfe::registered_scope()) {
    wchar_t self[4096];
    const DWORD len = GetModuleFileNameW(nullptr, self, 4096);
    if (len > 0 && len < 4096) sdlfe::pins::repoint_missing(sdlfe::pins::start_dir(), fs::path(std::wstring(self, len)).u8string());
  }
#endif
  std::printf("%s %s, write dir %s\n", sdlfe::family::get().program_words.c_str(), REKIT_LAUNCHER_VERSION, o.write_dir.c_str());
  if (portable.on) std::printf(REKIT_LOG "launcher: portable: its own files in %s, the games in %s\n", portable.data.c_str(), sdlfe::own::portable_root().c_str());
  else if (portable.marked) std::printf(REKIT_LOG "launcher: %s\n", rekit::portable_note(portable, {}, "the launcher", o.write_dir).c_str());
  if (after_update) std::printf(REKIT_LOG "launcher: update: now %s, opened again by its Setup\n", REKIT_LAUNCHER_VERSION);
  if (update_env_given) std::printf(REKIT_LOG "launcher: %s from whatever started it not passed on\n", sdlfe::kUpdateAvailableEnv);
  // Windows before 10 version 1903 ignores the manifest's UTF-8 code page: said once (re-setup-kit's code_page.h).
  if (const std::string note = rekit::code_page_note(); !note.empty()) std::printf(REKIT_LOG "launcher: %s\n", note.c_str());
  if (!hidden_log && !o.write_dir.empty()) sdlfe::crash_report_install(sdlfe::family::get().program.c_str(), o.write_dir + "/" + sdlfe::family::get().program + ".log", true);
  if (!appimage_kept.empty()) std::printf(REKIT_LOG "launcher: kept from the programs it starts (the AppImage's): %s\n", appimage_kept.c_str());
  // Pirate's Moon's folder in place before its saved path is read (family_move; its old nested folder mw3pm's own).
  if (!write_dir_given && !sdlfe::family::env("USUAL_FOLDER") && sdlfe::kPmAt >= 0) sdlfe::own::usual_folder("Pirate's Moon");
  read_config(o.write_dir, o);
  if (const sdlfe::core::LockGot alone = o.locks->own_update(2000); alone.refused) {
    std::printf(REKIT_LOG "launcher: update: another launcher is at it: nothing put in place at this start\n");
  } else {
    if (!o.write_dir.empty() && sdlfe::apply_stage_at_start(o.write_dir, argc, argv)) {  // BT-136: a staged update put in place and started
      SDL_Quit();
      return 0;
    }
    // After the stage (BT-199): a portable copy's is a folder this clears, so it never got its own update by itself.
    sdlfe::clear_update_leftovers(o.write_dir);
  }
  sdlfe::hold_running_mutex();  // BT-136: a Setup a launcher started waits for this process to end
  // Windowed always (2026-11-20): on the Mac a fullscreen launcher is a fullscreen game to macOS (the bundle's
  // games category), so Game Mode slowed the file picker to 7-12 s (docs/launcher.md). The games keep fullscreen.
  o.fullscreen = false;
  o.program_dir = own_dir().string();
  for (const sdlfe::family::KnownGame& g : sdlfe::family::known_games())  // each known game's program beside this one
    o.bins.push_back(beside(sdlfe::family::var(g.bin_var.c_str()).c_str(), g.bin_name.c_str()));
  if (const char* d = sdlfe::family::env("PM_WRITE_DIR")) o.pm_write_dir = d;  // checks
  if (sdlfe::kMw3At >= 0 && o.bins[sdlfe::kMw3At].empty()) std::printf("%s: no mw3 beside this program: MECHWARRIOR 3 cannot start\n", sdlfe::family::get().program.c_str());
  // The games get this start's choices; MW3 a named write dir too (Pirate's Moon has its own).
  if (windowed) o.pm_args.push_back("--windowed");
  if (window_given) o.pm_args.push_back("--window"), o.pm_args.push_back(std::to_string(o.win_w) + "x" + std::to_string(o.win_h));
  if (!o.sound) o.pm_args.push_back("--nosound");
  if (o.hidden) o.pm_args.push_back("--hidden");
  if (o.no_import) o.pm_args.push_back("--no-import");
  if (write_dir_given || pointer) o.game_args.push_back("--write-dir"), o.game_args.push_back(o.write_dir);
  o.game_args.insert(o.game_args.end(), o.pm_args.begin(), o.pm_args.end());
  o.quit_after_game = o.play;
  o.window_given = window_given;
  sdlfe::run_launcher(o);
  if (!o.write_dir.empty() && !o.locks->own_update().refused) sdlfe::apply_stage_at_exit(o.write_dir);  // BT-136: Windows' per-user Setup
  SDL_Quit();
  return 0;
}
