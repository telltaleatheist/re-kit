#pragma once
// The launcher and the first-start setup (ours, not original code;
// docs/launcher.md): the first screen of a player's start, before any
// movie. It finds the MechWarrior 3 install quietly and offers the games; a
// game without its files opens the find screen (find it, install from the
// disc, an image or a download), and the notes offer what an install lacks
// (the movies, the music) from the disc, through the game's own --setup
// (the games' find screen until d1: docs/launcher-split.md, b6). Its art and
// sounds are ours (assets/launcher).
#include <memory>
#include <string>
#include <vector>

#include "frontend/sdl/family_games.h"

struct SDL_Window;

namespace sdlfe {

namespace core {
class Locks;
}

struct LauncherOptions {
  std::shared_ptr<core::Locks> locks;     // against another launcher, open in write_dir already; none given: App's own
  std::string write_dir;
  std::string cfg_install;                // mw3.cfg's install=
  std::string cfg_pm_install;             // mw3.cfg's pm_install= (Pirate's Moon's folder)
  std::string cfg_pm_notes;               // mw3.cfg's pm_notes=: the CRC of the PM notes last shown
  std::string cfg_mw3_notes;              // mw3.cfg's mw3_notes=: the same for MechWarrior 3's start check
  std::string pm_write_dir;               // Pirate's Moon's settings folder (MW3_PM_WRITE_DIR; else found at its start)
  std::string cfg_mw1_game;               // mw3.cfg's mw1_game= (MechWarrior 1989's folder)
  std::vector<std::string> more_installs;  // a development build's copy
  bool fullscreen = false;  // windowed (launcher_main.cpp: macOS Game Mode)
  bool sound = true;  // off with --nosound: passed on to the games (the launcher has no sounds since 2.5.0)
  int win_w = 1280, win_h = 720;  // 16:9, as the canvas; the settings' at the start when --window gave none
  bool window_given = false;      // --window WxH
  // The window's size from the program's --window, when one was given: else
  // the 16:9 above (2026-11-10: 16:9 everywhere by default), not the
  // game's own 4:3 default, which letterboxed the canvas.
  void window_from(bool given, int w, int h) {
    if (given && w > 0 && h > 0) win_w = w, win_h = h;
  }
  // For checking (--launcher-shot FILE [--launcher-screen main|setup|pick|work|notes|disc]):
  // the screen drawn once into FILE (a BMP of the 640x480 canvas), no window shown.
  std::string shot, screen = "main";
  bool write_dir_fixed = false;  // --write-dir given: no moving the data folder
  // The counts (docs/launcher.md, Counts): a launcher ran in write_dir before this start (its mw3launcher.log or its
  // version record was there when the program began). False at a new install's first start, which counts it.
  bool launcher_seen = true;
  // mw3launcher (docs/launcher.md, The two programs): MECHWARRIOR 3 starts
  // this program as a child, `game_bin <install> game_args... --ready-file F`,
  // the launcher hidden from the game's first frame until it exits.
  std::string program_dir;  // this program's own folder (a bundle's Contents/MacOS, not its Resources)
  // Each known game's program beside this one (family_games.h, by place; its bin_var for checks), empty when the
  // package has none. The older path's: kMw3At, kPmAt, kMw1At (BT-130).
  std::vector<std::string> bins;
  std::vector<std::string> pm_args;
  std::vector<std::string> game_args;
  bool hidden = false;  // --hidden: the window never shown (checks), passed on to the game
  bool check = false;   // own::check_run: never the player's own folders (BT-201)
  bool own_pages = false;  // --own-pages: the web pages it came with, none that came on their own (docs/plan-launcher-pages.md, 3.5)
  bool no_import = false;  // --no-import: no movie conversion here (passed on to the game)
  bool play = false;  // --launcher-play: MECHWARRIOR 3 pressed once the window is up (checks)
  bool quit_after_game = false;  // with play: quit when the game exits (checks)
  bool play_pm = false;  // --launcher-pm: PIRATE'S MOON pressed once, if it can start, then quit (checks)
  bool play_mw1 = false;  // --launcher-mw1: MECHWARRIOR (1989) pressed once, then quit when it returns (checks)
};

struct LauncherChoice {
  enum Kind { kQuit, kPlay } kind = kQuit;
  std::string install;  // kPlay: MechWarrior 3's folder (saved to mw3.cfg)
  // kPlay: the launcher's window, its renderer gone, for the game to take
  // (SdlWindow::init): one window from the launcher into the game.
  SDL_Window* window = nullptr;
};

LauncherChoice run_launcher(const LauncherOptions& o);
// --check-pages: window/check.h's with this launcher's own window and pages. None of the player's folders is looked up.
int check_launcher_pages(const std::vector<std::string>& args, const std::string& program_dir);

}  // namespace sdlfe
