#pragma once
// The launcher without its window: the system's own message box. A controller can't work it and it looks foreign, so it is
// only for when nothing else can be shown (docs/launcher-window.md).
#include <SDL3/SDL.h>

#include <functional>
#include <string>

#include "frontend/sdl/launcher_state.h"

namespace sdlfe {

// What the player is asked when the window can't be opened, by failed()'s code and words. Its choices: update, again, quit.
state::Question window_failed(const std::string& code, const std::string& launcher, const std::string& words = {});

// The question's answer: a choice's id; `back` when the box is closed, or there can't even be one.
using ShowBox = std::function<bool(const SDL_MessageBoxData* data, int* button)>;
std::string ask_plainly(const state::Question& q, const ShowBox& show = SDL_ShowMessageBox);

}  // namespace sdlfe
