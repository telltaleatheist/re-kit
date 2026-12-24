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
  VirtualPad(bool gamepad, const char* name, Uint16 product, Uint16 vendor = 0x7e57) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = gamepad ? SDL_JOYSTICK_TYPE_GAMEPAD : SDL_JOYSTICK_TYPE_UNKNOWN;
    d.vendor_id = vendor, d.product_id = product;
    d.naxes = 6, d.nbuttons = gamepad ? 15 : 12, d.nhats = gamepad ? 0 : 1;
    d.name = name;
    id = SDL_AttachVirtualJoystick(&d);
  }
  ~VirtualPad() { SDL_DetachVirtualJoystick(id); }
};
inline SDL_Event pad_button(SDL_JoystickID id, SDL_GamepadButton b, bool down) {
  SDL_Event e{};
  e.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
  e.gbutton.type = static_cast<SDL_EventType>(e.type);
  e.gbutton.which = id, e.gbutton.button = static_cast<Uint8>(b), e.gbutton.down = down;
  return e;
}

// Controllers whose print SDL knows by vendor and product (BT-198), the buttons that accept and go back there, and what
// is printed on them. South, east, west and north are the bottom, right, left and top ones.
struct Printed {
  const char* name;
  Uint16 vendor, product;
  SDL_GamepadButton accept, back;
  const char *a, *b;
};
inline constexpr Printed kPrinted[] = {
    {"Xbox", 0x045e, 0x0b13, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, "A", "B"},
    {"PlayStation", 0x054c, 0x0ce6, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, "CROSS", "CIRCLE"},
    {"Switch Pro", 0x057e, 0x2009, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, "A", "B"},
    {"GameCube", 0x057e, 0x0337, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_WEST, "A", "B"},
    {"Unknown", 0x7e57, 0x0042, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, "A", "B"},  // SDL takes one it doesn't know for an Xbox one
    {"Joy-Con (R)", 0x057e, 0x2007, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_WEST, "A", "B"},  // alone, held sideways
    {"Joy-Con (L)", 0x057e, 0x2006, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, "", ""},    // alone, sideways: arrows
    {"Joy-Con pair", 0x057e, 0x2008, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, "A", "B"},
};
inline constexpr SDL_GamepadButton kFace[] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH};

}  // namespace rekit_test
