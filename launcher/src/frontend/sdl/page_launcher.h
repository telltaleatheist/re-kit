#pragma once
// The launcher on its web-page window (docs/launcher-window.md): App's logic, the window's page and SDL's controllers and
// file windows, all on the main thread. launcher.cpp is the same over today's screens; the build says which one it is.
#include "frontend/sdl/launcher.h"
#include "frontend/sdl/sdl_catalog.h"

namespace sdlfe {

int check_pages_with(const std::vector<std::string>& args, const std::string& program_dir, const std::string& assets);  // --check-pages
void run_page_launcher(const LauncherOptions& o, const catalog::Here& here, bool check_run);

}  // namespace sdlfe
