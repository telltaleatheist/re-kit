#pragma once
// SDL's virtual controllers for the tests, with the system's real pad drivers off, so a controller plugged into the test
// machine plays no part.
#include <SDL3/SDL.h>

namespace rekit_test {

struct NoRealPads {
  NoRealPads() {
    for (const char* hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_IOKIT, SDL_HINT_JOYSTICK_RAWINPUT,
                             SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT,
                             SDL_HINT_JOYSTICK_DIRECTINPUT})
      SDL_SetHint(hint, "0");
    SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  }
  ~NoRealPads() {
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    for (const char* hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_MFI, SDL_HINT_JOYSTICK_IOKIT, SDL_HINT_JOYSTICK_RAWINPUT,
                             SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT,
                             SDL_HINT_JOYSTICK_DIRECTINPUT})
      SDL_ResetHint(hint);
  }
};
struct VirtualPad {
  SDL_JoystickID id = 0;
  VirtualPad(bool gamepad, const char* name, Uint16 product) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = gamepad ? SDL_JOYSTICK_TYPE_GAMEPAD : SDL_JOYSTICK_TYPE_UNKNOWN;
    d.vendor_id = 0x7e57, d.product_id = product;
    d.naxes = 6, d.nbuttons = gamepad ? 15 : 12, d.nhats = gamepad ? 0 : 1;
    d.name = name;
    id = SDL_AttachVirtualJoystick(&d);
  }
  ~VirtualPad() { SDL_DetachVirtualJoystick(id); }
};

}  // namespace rekit_test
