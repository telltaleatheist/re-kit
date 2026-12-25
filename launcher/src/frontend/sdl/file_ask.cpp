#include "frontend/sdl/file_ask.h"

#include <cstdio>

#include "app/app.h"
#include "frontend/sdl/launcher_pick_start.h"
#include "frontend/sdl/system_pickers.h"

namespace sdlfe {

using namespace app;

// The pickers' filters: every file shown (2026-11-24: a filter hid the downloads, or every zip from ADD FROM
// MY DISC); what a pick is comes from its content.
// The first shows every file and is the one a picker opens with; the others narrow a full folder.
const SDL_DialogFileFilter kGameFiles[] = {{"All files", "*"},
                                           {"Downloads (.zip .7z .rar)", "zip;7z;rar;tar;gz;tgz;xz"},
                                           {"Disc and disk images (.iso .cue .adf)", "iso;cue;bin;img;adf;ima;dsk"},
                                           {"Programs (.exe)", "exe"}};
const int kGameFilesCount = 4;
// INSTALL FROM A DOWNLOADED FILE's: a game's own download for this computer (sdl_games.h).
const SDL_DialogFileFilter kPackageFiles[] = {{"A game's download (.zip, .dmg, .AppImage)", "*"}};
const SDL_DialogFileFilter kDiscFiles[] = {{"All files", "*"},
                                           {"Downloads (.zip .7z .rar)", "zip;7z;rar;tar;gz;tgz;xz"},
                                           {"Disc images (.cue .iso)", "cue;iso;bin;img"}};
const int kDiscFilesCount = 3;

void FileAsk::ask_file(int what, const SDL_DialogFileFilter* filters, int n) {
  {
    std::lock_guard<std::mutex> g(pick_.m);
    pick_.what = what, pick_.path.clear(), pick_.answered = pick_.cancelled = false;
  }
  asking_ = ask_pending_ = true, ask_shown_ = ask_is_folder_ = false;
  ask_link_ = what == kGameLink || what == kGameLocate;
  ask_filters_ = filters, ask_filter_count_ = n;
}

void FileAsk::ask_folder(int what) {
  {
    std::lock_guard<std::mutex> g(pick_.m);
    pick_.what = what, pick_.path.clear(), pick_.answered = pick_.cancelled = false;
  }
  asking_ = ask_pending_ = ask_is_folder_ = true, ask_shown_ = false;
  ask_link_ = false;
}

// The system's picker, once the frame with its notice is on screen (run).
void FileAsk::open_picker(SDL_Window* win, int game, const std::function<bool()>& check) {
  ask_pending_ = false, ask_at_ = SDL_GetTicksNS();
  std::printf(REKIT_LOG "launcher: the %s picker asked for\n", ask_is_folder_ ? "folder" : "file");
  if (!check()) {
    std::string start;  // only for the system's picker: a check reads nothing of the computer's
    if (ask_link_ && game >= 0) {
      const upgrades::update::Game g = upgrades::update::game_at(game);
      const sdlfe::pick_start::Start s = sdlfe::pick_start::find(g, sdlfe::pick_start::looks());
      std::printf(REKIT_LOG "launcher: games: %s: the picker starts at %s (%s)\n", upgrades::update::game_info(g).key,
                  s.path.empty() ? "its own default" : s.path.c_str(), s.source.c_str());
      start = s.path;
    }
    if (!sdlfe::open_picker({ask_is_folder_ ? sdlfe::PickerKind::kOpenFolder : sdlfe::PickerKind::kOpenFile, Pick::done,
                             &pick_, win, ask_filters_, ask_filter_count_, start.empty() ? nullptr : start.c_str()}))
      std::printf(REKIT_LOG "launcher: no picker in a run no player is at: cancelled\n");
  }
  std::printf(REKIT_LOG "launcher: the picker's call took %.0f ms\n", static_cast<double>(SDL_GetTicksNS() - ask_at_) / 1e6);
}

}  // namespace sdlfe
