#pragma once
// The controllers as SDL has them while CONTROLLERS is open (BT-164): found, named, read while one is set up.
#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "core/controllers.h"
#include "rekit/sdl/controls_input.h"

namespace sdlfe {

struct SetupPads {
  struct CtlPad {
    SDL_JoystickID id = 0;
    SDL_Gamepad* gp = nullptr;   // a pad SDL knows
    SDL_Joystick* js = nullptr;  // one it doesn't: the generic pass first
  };
  std::vector<CtlPad> ctl_pads_;  // each of controllers.controllers(), as SDL has it
  rekit::sdl::InputReader ctl_rd_;
  void ctl_find_pads(core::Controllers& controllers, bool virtual_only);  // virtual_only: a check sees its own pad only
  bool ctl_event(const SDL_Event& e, core::Controllers& controllers);
  core::ControllersEvents::Learnt learn(size_t n, const std::string& mapping);
};

}  // namespace sdlfe
