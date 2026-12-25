#pragma once
// A key of the page's window (KeyboardEvent.code, window/window.h's keys()) as SDL names it: what a game's settings hold.
#include <SDL3/SDL.h>

#include <string>

namespace sdlfe {

SDL_Scancode scancode_of(const std::string& code);  // SDL_SCANCODE_UNKNOWN: SDL has no such key
std::string key_name(const std::string& code);      // on the player's own keyboard layout, "" none

}  // namespace sdlfe
