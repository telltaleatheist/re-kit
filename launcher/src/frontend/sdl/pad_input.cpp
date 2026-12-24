#include "frontend/sdl/pad_input.h"

#include <algorithm>
#include <cstdlib>

#include "rekit/sdl/controls_input.h"

namespace sdlfe {
namespace {
constexpr int kStickOn = 16000, kStickOff = 8000;  // of 32767: as launcher.cpp
constexpr int kFirstMs = 400, kAgainMs = 120, kScrollMs = 30;

const char* direction(int button) {
  switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "right";
    default: return nullptr;
  }
}

const char* name_of(SDL_JoystickID id, int button) {
  if (button == SDL_GAMEPAD_BUTTON_START) return "press";
  if (button == SDL_GAMEPAD_BUTTON_BACK) return "back";
  if (button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) return "tab_left";
  if (button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) return "tab_right";
  switch (rekit::sdl::pad_press(id, button)) {
    case rekit::sdl::PadPress::kAccept: return "press";
    case rekit::sdl::PadPress::kBack: return "back";
    case rekit::sdl::PadPress::kNone: break;
  }
  switch (SDL_GetGamepadButtonLabel(SDL_GetGamepadFromID(id), static_cast<SDL_GamepadButton>(button))) {
    case SDL_GAMEPAD_BUTTON_LABEL_X: case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "more";
    case SDL_GAMEPAD_BUTTON_LABEL_Y: case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "extra";
    default: return button == SDL_GAMEPAD_BUTTON_WEST ? "more" : button == SDL_GAMEPAD_BUTTON_NORTH ? "extra" : nullptr;
  }
}
}  // namespace

void PadInput::hold(const char* name, bool stick, int again_ms) {
  held_ = name, stick_ = stick, again_ms_ = again_ms, next_ = SDL_GetTicks() + (again_ms == kScrollMs ? kScrollMs : kFirstMs);
  send_(held_, false);
}

void PadInput::listen(bool yes) {
  on_ = yes;
  if (!yes) held_.clear();
}

void PadInput::event(const SDL_Event& e) {
  if (e.type == SDL_EVENT_GAMEPAD_REMOVED) held_.clear();
  if (!on_) return;
  if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
    SDL_Gamepad* const g = SDL_GetGamepadFromID(e.gaxis.which);
    const auto axis = [&](SDL_GamepadAxis a) { return e.gaxis.axis == a ? static_cast<int>(e.gaxis.value) : g ? SDL_GetGamepadAxis(g, a) : 0; };
    const bool right = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHTY;
    if (!right && e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTX && e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
    const int x = right ? 0 : axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(right ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY), most = std::max(std::abs(x), std::abs(y));
    const char* const way = right ? (y < 0 ? "scroll_up" : "scroll_down") : std::abs(y) >= std::abs(x) ? (y < 0 ? "up" : "down") : (x < 0 ? "left" : "right");
    const bool mine = !held_.empty() && stick_ && scrolls_ == right;
    if (most > kStickOn && !(mine && held_ == way)) scrolls_ = right, hold(way, true, right ? kScrollMs : kAgainMs);
    else if (most < kStickOff && mine) held_.clear();
    return;
  }
  if (e.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.type != SDL_EVENT_GAMEPAD_BUTTON_UP) return;
  if (const char* const way = direction(e.gbutton.button)) {
    if (e.gbutton.down) hold(way, false, kAgainMs);
    else if (!stick_ && held_ == way) held_.clear();
  } else if (e.gbutton.down) {
    if (const char* const name = name_of(e.gbutton.which, e.gbutton.button)) send_(name, false);
  }
}

int PadInput::tick(Uint64 now) {
  if (held_.empty()) return -1;
  if (now >= next_) next_ = now + again_ms_, send_(held_, true);
  return static_cast<int>(next_ - now);
}

}  // namespace sdlfe
