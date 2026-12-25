#include "frontend/sdl/setup_pads.h"

#include <cstdio>
#include <utility>

#include "app/parts.h"

namespace sdlfe {

void SetupPads::ctl_find_pads(core::Controllers& controllers, bool virtual_only) {
  int n = 0;
  SDL_JoystickID* ids = SDL_GetJoysticks(&n);
  std::vector<CtlPad> pads;
  std::vector<core::Controller> named;
  std::string said;
  for (int k = 0; ids && k < n; ++k) {
    if (virtual_only && !SDL_IsJoystickVirtual(ids[k])) continue;  // a check (LAUNCHER_VPAD) sees its own pad only
    CtlPad c;
    c.id = ids[k];
    const char* name = SDL_GetJoystickNameForID(ids[k]);
    if (SDL_IsGamepad(ids[k])) {
      c.gp = SDL_GetGamepadFromID(ids[k]);
      if (!c.gp) c.gp = SDL_OpenGamepad(ids[k]);  // closed with the subsystem
    }
    c.js = c.gp ? SDL_GetGamepadJoystick(c.gp) : SDL_GetJoystickFromID(ids[k]);
    if (!c.js) c.js = SDL_OpenJoystick(ids[k]);
    pads.push_back(c), named.push_back({rekit::sdl::joystick_guid(ids[k]), name && *name ? name : "Controller", c.gp != nullptr});
    said += (said.empty() ? "" : ", ") + named.back().name + (c.gp ? "" : " (unknown)");
  }
  SDL_free(ids);
  ctl_pads_ = std::move(pads), controllers.set_controllers(std::move(named));
  std::printf(REKIT_LOG "launcher: controls: controllers: %s\n", said.empty() ? "none" : said.c_str());
}

// An input while one is set up: the device's (true: taken); the mouse's never (CANCEL stays clickable). A pad other than
// the one set up: its B or Back stops a keyboard's setup.
bool SetupPads::ctl_event(const SDL_Event& e, core::Controllers& controllers) {
  const int dev = controllers.device();
  if (dev < 0) return false;
  const uint64_t now = SDL_GetTicks();
  const auto in = [&](rekit::Input::Device d, const std::string& name, bool down) { controllers.input({d, name}, down, now); };
  const bool key = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP;
  if (dev == 0) {
    if (key && !(e.type == SDL_EVENT_KEY_DOWN && e.key.repeat)) in(rekit::Input::kKeyboard, SDL_GetKeyName(e.key.key), e.type == SDL_EVENT_KEY_DOWN);
    else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (rekit::sdl::pad_press(e.gbutton.which, e.gbutton.button) == rekit::sdl::PadPress::kBack || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK))
      controllers.cancel("a controller's B");
    return key || (e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type < SDL_EVENT_FINGER_DOWN);
  }
  if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !e.key.repeat) return controllers.cancel("Esc"), true;
  const CtlPad c = ctl_pads_[static_cast<size_t>(dev - 1)];
  ctl_rd_.pad(e, c.id, c.gp, controllers.layout(), in);
  return key || (e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type < SDL_EVENT_FINGER_DOWN);
}

core::ControllersEvents::Learnt SetupPads::learn(size_t n, const std::string& mapping) {
  using E = core::ControllersEvents;
  if (SDL_AddGamepadMapping(mapping.c_str()) < 0) return E::kRefused;
  CtlPad& c = ctl_pads_[n];
  if (SDL_IsGamepad(c.id)) c.gp = SDL_OpenGamepad(c.id), c.js = c.gp ? SDL_GetGamepadJoystick(c.gp) : c.js;
  return c.gp ? E::kKnown : E::kStillUnknown;
}

}  // namespace sdlfe
