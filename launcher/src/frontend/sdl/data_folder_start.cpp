// The data folder at the start (launcher_folder.h): the questions about one that can't be used, in the system's own box,
// before there is any screen.
#include "frontend/sdl/launcher_folder.h"
#include "frontend/sdl/family.h"

#include <SDL3/SDL.h>

#include <cstdio>

#include "frontend/sdl/launcher_own.h"
#include "rekit/portable.h"

namespace sdlfe::own {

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
  std::fprintf(stderr, REKIT_LOG "%s\n", text.c_str());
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
    std::fprintf(stderr, REKIT_LOG "%s\n", r.error.c_str());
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
