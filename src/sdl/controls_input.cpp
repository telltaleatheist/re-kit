// SDL's events as the controls' inputs (rekit/sdl/controls_input.h). The names and the thresholds were game_menu.cpp's
// (BT-163); the capture's rules follow EmulationStation's InputManager (RetroPie's fork, MIT;
// third_party/emulationstation/LICENSE).
#include "rekit/sdl/controls_input.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

namespace rekit::sdl {

const char* pad_button_name(int b) {
  switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "south";
    case SDL_GAMEPAD_BUTTON_EAST: return "east";
    case SDL_GAMEPAD_BUTTON_WEST: return "west";
    case SDL_GAMEPAD_BUTTON_NORTH: return "north";
    case SDL_GAMEPAD_BUTTON_BACK: return "back";
    case SDL_GAMEPAD_BUTTON_GUIDE: return "guide";
    case SDL_GAMEPAD_BUTTON_START: return "start";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "leftstick";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "rightstick";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "leftshoulder";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "rightshoulder";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "dpup";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "dpdown";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "dpleft";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "dpright";
    case SDL_GAMEPAD_BUTTON_MISC1: return "misc1";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1: return "paddle1";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE1: return "paddle2";
    case SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2: return "paddle3";
    case SDL_GAMEPAD_BUTTON_LEFT_PADDLE2: return "paddle4";
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "touchpad";
    default: return "";
  }
}

int pad_button(const std::string& name) {
  for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
    if (name == pad_button_name(b)) return b;
  return SDL_GAMEPAD_BUTTON_INVALID;
}

std::string joystick_guid(SDL_JoystickID id) {
  char g[64] = {};
  SDL_GUIDToString(SDL_GetJoystickGUIDForID(id), g, sizeof g);
  return g;
}

namespace {
struct Letters {
  int accept = SDL_GAMEPAD_BUTTON_SOUTH, back = SDL_GAMEPAD_BUTTON_EAST;
  bool printed = false, sony = false;  // A and B, or Cross and Circle
};
Letters letters(SDL_JoystickID id) {
  Letters l;
  SDL_Gamepad* gp = SDL_GetGamepadFromID(id);
  if (!gp) return l;
  // One Joy-Con held sideways: SDL labels it as if upright. The right one has A at the bottom and B at the left; the
  // left one has arrows.
  const SDL_GamepadType type = SDL_GetGamepadType(gp);
  if (type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT) return l;
  if (type == SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT && !SDL_GetHintBoolean(SDL_HINT_JOYSTICK_HIDAPI_VERTICAL_JOY_CONS, false))
    return l.back = SDL_GAMEPAD_BUTTON_WEST, l.printed = true, l;
  int accept = -1, back = -1;
  for (const SDL_GamepadButton b : {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH}) {
    const SDL_GamepadButtonLabel p = SDL_GetGamepadButtonLabel(gp, b);
    if (p == SDL_GAMEPAD_BUTTON_LABEL_A || p == SDL_GAMEPAD_BUTTON_LABEL_CROSS) accept = b;
    if (p == SDL_GAMEPAD_BUTTON_LABEL_B || p == SDL_GAMEPAD_BUTTON_LABEL_CIRCLE) back = b, l.sony = p == SDL_GAMEPAD_BUTTON_LABEL_CIRCLE;
  }
  if (accept >= 0 && back >= 0) l.accept = accept, l.back = back, l.printed = true;
  return l;
}
}  // namespace

PadPress pad_press(SDL_JoystickID id, int button) {
  const Letters l = letters(id);
  return button == l.accept ? PadPress::kAccept : button == l.back ? PadPress::kBack : PadPress::kNone;
}

std::string pad_print(SDL_JoystickID id, PadPress which) {
  const Letters l = letters(id);
  if (!l.printed || which == PadPress::kNone) return "";
  return which == PadPress::kAccept ? l.sony ? "CROSS" : "A" : l.sony ? "CIRCLE" : "B";
}

std::string pad_back_words() {
  bool b = false, circle = false;
  int n = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&n);
  for (int i = 0; i < n; ++i)
    if (SDL_GetGamepadFromID(ids[i])) (pad_print(ids[i], PadPress::kBack) == "CIRCLE" ? circle : b) = true;  // open: one we hear
  SDL_free(ids);
  return circle ? b ? "B or Circle" : "Circle" : "B";
}

void InputReader::reset() {
  for (bool& o : stick_out) o = false;
  for (bool& o : trigger_out) o = false;
  axis_dir.clear(), hat_down.clear();
}

void InputReader::rest_from(SDL_Joystick* js) {
  rest.clear();
  for (int a = 0; js && a < SDL_GetNumJoystickAxes(js); ++a) {
    Sint16 r = 0;
    if (!SDL_GetJoystickAxisInitialState(js, a, &r)) r = SDL_GetJoystickAxis(js, a);
    rest[a] = r;
  }
}

void InputReader::pad(const SDL_Event& e, SDL_JoystickID id, SDL_Gamepad* gp, bool raw, const In& in) {
  if (!raw) {
    if ((e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) && e.gbutton.which == id) {
      const std::string n = pad_button_name(e.gbutton.button);
      if (!n.empty()) in(rekit::Input::kPad, n, e.gbutton.down);
    } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.which == id && gp) {
      const int a = e.gaxis.axis;
      if (a == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
        const int t = a == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        if (!trigger_out[t] && e.gaxis.value > kAxisPress) trigger_out[t] = true, in(rekit::Input::kPad, t ? "righttrigger" : "lefttrigger", true);
        else if (trigger_out[t] && e.gaxis.value < kAxisLetGo) trigger_out[t] = false, in(rekit::Input::kPad, t ? "righttrigger" : "lefttrigger", false);
      } else {
        const int s = a == SDL_GAMEPAD_AXIS_RIGHTX || a == SDL_GAMEPAD_AXIS_RIGHTY;
        const SDL_GamepadAxis ax = s ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX;
        const SDL_GamepadAxis ay = s ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY;
        const int x = std::abs(static_cast<int>(a == ax ? e.gaxis.value : SDL_GetGamepadAxis(gp, ax)));
        const int y = std::abs(static_cast<int>(a == ay ? e.gaxis.value : SDL_GetGamepadAxis(gp, ay)));
        const int m = std::max(x, y);
        if (!stick_out[s] && m > kAxisPress) stick_out[s] = true, in(rekit::Input::kPad, s ? "right" : "left", true);
        else if (stick_out[s] && m < kAxisLetGo) stick_out[s] = false, in(rekit::Input::kPad, s ? "right" : "left", false);
      }
    }
    return;
  }
  // The generic pass: the raw joystick's buttons, hats and axes (EmulationStation's InputManager reads them so).
  if ((e.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN || e.type == SDL_EVENT_JOYSTICK_BUTTON_UP) && e.jbutton.which == id) {
    in(rekit::Input::kJoystick, "b" + std::to_string(e.jbutton.button), e.jbutton.down);
  } else if (e.type == SDL_EVENT_JOYSTICK_HAT_MOTION && e.jhat.which == id) {
    std::string& was = hat_down[e.jhat.hat];
    if (!was.empty()) {
      const std::string w = was;
      was.clear();
      in(rekit::Input::kJoystick, w, false);
    }
    if (e.jhat.value != SDL_HAT_CENTERED) {
      hat_down[e.jhat.hat] = "h" + std::to_string(e.jhat.hat) + "." + std::to_string(e.jhat.value);
      in(rekit::Input::kJoystick, hat_down[e.jhat.hat], true);
    }
  } else if (e.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && e.jaxis.which == id) {
    const int a = e.jaxis.axis;
    const int d = static_cast<int>(e.jaxis.value) - rest[a];
    int& dir = axis_dir[a];
    const std::string base = "a" + std::to_string(a);
    if (!dir && std::abs(d) > kAxisPress) dir = d > 0 ? 1 : -1, in(rekit::Input::kJoystick, base + (dir > 0 ? "+" : "-"), true);
    else if (dir && std::abs(d) < kAxisLetGo) {
      const int was = dir;
      dir = 0;
      in(rekit::Input::kJoystick, base + (was > 0 ? "+" : "-"), false);
    }
  }
}

std::string read_controls_text(const std::string& path) {
  std::string text;
  if (path.empty()) return text;
  std::ifstream in(fs::path(path), std::ios::binary);
  if (in) text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return text;
}

bool write_controls_text(const std::string& path, const std::string& text) {
  if (path.empty()) return false;
  std::error_code ec;
  fs::create_directories(fs::path(path).parent_path(), ec);
  const fs::path tmp = fs::path(path + ".new");
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out.good()) return false;
  }
  fs::rename(tmp, fs::path(path), ec);
  if (ec) fs::remove(tmp, ec);
  return !ec;
}

void add_gamepad_mappings(const rekit::Toml& f, const std::function<void(const std::string&)>& log) {
  std::vector<std::string> v;
  const std::string& text = f.text;
  for (size_t at = 0;;) {  // every key of [gamepad_mapping]: <GUID> = "<mapping>"
    const size_t hdr = text.find("[gamepad_mapping]", at);
    if (hdr == std::string::npos) break;
    size_t line = text.find('\n', hdr);
    while (line != std::string::npos && line + 1 < text.size() && text[line + 1] != '[') {
      const size_t next = text.find('\n', line + 1);
      const std::string l = text.substr(line + 1, (next == std::string::npos ? text.size() : next) - line - 1);
      const size_t eq = l.find('=');
      if (eq != std::string::npos) {
        std::string k = l.substr(0, eq);
        k.erase(std::remove_if(k.begin(), k.end(), [](char c) { return c == ' ' || c == '\t' || c == '"'; }), k.end());
        if (f.strings(rekit::kMappingTable, k, &v) && v.size() == 1 && v[0].rfind(k + ",", 0) == 0)
          log(std::string("controls: mapping for ") + k + (SDL_AddGamepadMapping(v[0].c_str()) >= 0 ? " added" : " refused by SDL"));
      }
      line = next;
    }
    at = hdr + 1;
  }
}

}  // namespace rekit::sdl
