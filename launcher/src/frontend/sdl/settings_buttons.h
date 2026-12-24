#pragma once
// The settings' switches (settings_list.h) drawn as "switch" buttons (launcher_ui.cpp's markup, launcher.rcss's .switch)
// in whichever screen shows them.
#include <vector>

#include "frontend/sdl/launcher_ui.h"
#include "frontend/sdl/settings_list.h"

namespace sdlfe::settings_list {

// Each row as a button numbered from `first` (kind "switch", with " set" while on), its line or its brief line under
// the name, ON or OFF at its right end.
std::vector<UiButton> buttons(int first, bool brief = false);

}  // namespace sdlfe::settings_list
