#include "frontend/sdl/key_names.h"

#include <cstdlib>

namespace sdlfe {

SDL_Scancode scancode_of(const std::string& code) {
  const auto at = [](SDL_Scancode first, int n) { return static_cast<SDL_Scancode>(first + n); };
  const auto digit = [&](size_t from) { return code.size() == from + 1 && code[from] >= '0' && code[from] <= '9' ? code[from] - '0' : -1; };
  if (code.size() == 4 && code.rfind("Key", 0) == 0 && code[3] >= 'A' && code[3] <= 'Z') return at(SDL_SCANCODE_A, code[3] - 'A');
  if (code.rfind("Digit", 0) == 0 && digit(5) >= 0) return at(SDL_SCANCODE_1, (digit(5) + 9) % 10);
  if (code.rfind("Numpad", 0) == 0 && digit(6) >= 0) return at(SDL_SCANCODE_KP_1, (digit(6) + 9) % 10);
  if (code[0] == 'F' && code.size() <= 3 && code.find_first_not_of("0123456789", 1) == std::string::npos) {
    const int n = std::atoi(code.c_str() + 1);
    if (n >= 1 && n <= 12) return at(SDL_SCANCODE_F1, n - 1);
    if (n >= 13 && n <= 24) return at(SDL_SCANCODE_F13, n - 13);
  }
  static constexpr struct { const char* code; SDL_Scancode is; } kOthers[] = {
      {"Enter", SDL_SCANCODE_RETURN}, {"Escape", SDL_SCANCODE_ESCAPE}, {"Backspace", SDL_SCANCODE_BACKSPACE}, {"Tab", SDL_SCANCODE_TAB}, {"Space", SDL_SCANCODE_SPACE},
      {"Minus", SDL_SCANCODE_MINUS}, {"Equal", SDL_SCANCODE_EQUALS}, {"BracketLeft", SDL_SCANCODE_LEFTBRACKET}, {"BracketRight", SDL_SCANCODE_RIGHTBRACKET},
      {"Backslash", SDL_SCANCODE_BACKSLASH}, {"Semicolon", SDL_SCANCODE_SEMICOLON}, {"Quote", SDL_SCANCODE_APOSTROPHE}, {"Backquote", SDL_SCANCODE_GRAVE},
      {"Comma", SDL_SCANCODE_COMMA}, {"Period", SDL_SCANCODE_PERIOD}, {"Slash", SDL_SCANCODE_SLASH}, {"CapsLock", SDL_SCANCODE_CAPSLOCK},
      {"PrintScreen", SDL_SCANCODE_PRINTSCREEN}, {"ScrollLock", SDL_SCANCODE_SCROLLLOCK}, {"Pause", SDL_SCANCODE_PAUSE},
      {"Insert", SDL_SCANCODE_INSERT}, {"Home", SDL_SCANCODE_HOME}, {"PageUp", SDL_SCANCODE_PAGEUP}, {"Delete", SDL_SCANCODE_DELETE}, {"End", SDL_SCANCODE_END},
      {"PageDown", SDL_SCANCODE_PAGEDOWN}, {"ArrowRight", SDL_SCANCODE_RIGHT}, {"ArrowLeft", SDL_SCANCODE_LEFT}, {"ArrowDown", SDL_SCANCODE_DOWN}, {"ArrowUp", SDL_SCANCODE_UP},
      {"NumLock", SDL_SCANCODE_NUMLOCKCLEAR}, {"NumpadDivide", SDL_SCANCODE_KP_DIVIDE}, {"NumpadMultiply", SDL_SCANCODE_KP_MULTIPLY}, {"NumpadSubtract", SDL_SCANCODE_KP_MINUS},
      {"NumpadAdd", SDL_SCANCODE_KP_PLUS}, {"NumpadEnter", SDL_SCANCODE_KP_ENTER}, {"NumpadDecimal", SDL_SCANCODE_KP_PERIOD}, {"NumpadEqual", SDL_SCANCODE_KP_EQUALS},
      {"NumpadComma", SDL_SCANCODE_KP_COMMA}, {"IntlBackslash", SDL_SCANCODE_NONUSBACKSLASH}, {"IntlRo", SDL_SCANCODE_INTERNATIONAL1}, {"IntlYen", SDL_SCANCODE_INTERNATIONAL3},
      {"KanaMode", SDL_SCANCODE_INTERNATIONAL2}, {"Convert", SDL_SCANCODE_INTERNATIONAL4}, {"NonConvert", SDL_SCANCODE_INTERNATIONAL5}, {"Lang1", SDL_SCANCODE_LANG1}, {"Lang2", SDL_SCANCODE_LANG2},
      {"ContextMenu", SDL_SCANCODE_APPLICATION}, {"ControlLeft", SDL_SCANCODE_LCTRL}, {"ShiftLeft", SDL_SCANCODE_LSHIFT}, {"AltLeft", SDL_SCANCODE_LALT}, {"MetaLeft", SDL_SCANCODE_LGUI},
      {"ControlRight", SDL_SCANCODE_RCTRL}, {"ShiftRight", SDL_SCANCODE_RSHIFT}, {"AltRight", SDL_SCANCODE_RALT}, {"MetaRight", SDL_SCANCODE_RGUI}};
  for (const auto& k : kOthers)
    if (code == k.code) return k.is;
  return SDL_SCANCODE_UNKNOWN;
}

std::string key_name(const std::string& code) {
  const SDL_Scancode s = scancode_of(code);
  return s == SDL_SCANCODE_UNKNOWN ? std::string() : SDL_GetKeyName(SDL_GetKeyFromScancode(s, SDL_KMOD_NONE, true));  // as a key event has it
}

}  // namespace sdlfe
