#pragma once
// The system's file window as the launcher opens it: its filters, where it starts, and what was picked. The caller's
// loop sees that it is asked for (ask_pending_), opens it, and looks for the answer.
#include <SDL3/SDL.h>

#include <functional>
#include <mutex>
#include <string>

namespace sdlfe {

extern const SDL_DialogFileFilter kGameFiles[], kPackageFiles[], kDiscFiles[];
extern const int kGameFilesCount, kDiscFilesCount;

// A picked file or folder from SDL's dialogs (their answers come through a
// callback, on another thread on some systems).
struct Pick {
  std::mutex m;
  int what = 0;  // the button that asked
  std::string path;
  bool answered = false, cancelled = false;
  static void SDLCALL done(void* user, const char* const* list, int) {
    auto* p = static_cast<Pick*>(user);
    std::lock_guard<std::mutex> g(p->m);
    p->answered = true;
    if (list && list[0]) p->path = list[0];
    else p->cancelled = true;
  }
};

struct FileAsk {
  void ask_file(int what, const SDL_DialogFileFilter* filters, int n);
  void ask_folder(int what);
  // `check` answers instead of the system's (true: it did); `game`: whose page LINK is on, -1 none.
  void open_picker(SDL_Window* win, int game, const std::function<bool()>& check);

  Pick pick_;
  bool asking_ = false;
  Uint64 ask_at_ = 0;      // when the picker was asked for (its timing in the log)
  bool ask_shown_ = false;  // the panel took the window's focus
  // The ask waits a frame: the system's call blocks (a second on the Mac, 9 s
  // seen on a cold start), so the screen says so first (docs/launcher.md).
  bool ask_pending_ = false, ask_is_folder_ = false;
  bool ask_link_ = false;  // a game page's LINK: the picker starts where its copy likely is (launcher_pick_start.h)
  const SDL_DialogFileFilter* ask_filters_ = nullptr;
  int ask_filter_count_ = 0;
};

}  // namespace sdlfe
