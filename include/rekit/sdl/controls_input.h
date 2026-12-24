#pragma once
// SDL's events as the controls' inputs (rekit/controls.h, docs/controls.md): one place for the names the settings file
// holds and for how a stick, a trigger, a raw axis or a hat counts as pressed, so the in-game CONTROLLERS page
// (game_menu.cpp, BT-163) and a launcher's (BT-164) capture alike and write the same file.
#include <SDL3/SDL.h>

#include <functional>
#include <map>
#include <string>

#include "rekit/controls.h"

namespace rekit::sdl {

constexpr Sint16 kAxisPress = 16000, kAxisLetGo = 8000;  // a stick or trigger pressed, and let go

const char* pad_button_name(int button);  // "south", "dpup", ... ("" one the file has no name for)
int pad_button(const std::string& name);  // SDL_GAMEPAD_BUTTON_INVALID when none
std::string joystick_guid(SDL_JoystickID id);

// A and B in our own screens (BT-198, docs/controls.md): the button printed A or Cross accepts, the one printed B or
// Circle goes back, on the controller that was pressed. No such print: by place, south and east. Never for a capture
// or a game's own buttons.
enum class PadPress { kNone, kAccept, kBack };
PadPress pad_press(SDL_JoystickID id, int button);
std::string pad_print(SDL_JoystickID id, PadPress which);  // what is printed on it: "A", "B", "CROSS", "CIRCLE"; "" none known
std::string pad_back_words();  // what the open controllers print on it, for a hint: "B", "Circle", "B or Circle"

// One device's capture: the events of pad `id` (or the keyboard) as presses and releases of named inputs.
struct InputReader {
  bool stick_out[2] = {}, trigger_out[2] = {};
  std::map<int, Sint16> rest;   // a raw axis's resting value (rest_from)
  std::map<int, int> axis_dir;  // a raw axis pressed: +1 or -1
  std::map<int, std::string> hat_down;
  using In = std::function<void(rekit::Input::Device, const std::string&, bool)>;
  void reset();                      // a new capture: nothing held
  void rest_from(SDL_Joystick* js);  // a raw joystick's axes at rest, before its generic pass
  // A known pad's buttons, its sticks whole ("left", "right") and its triggers; with `raw`, the joystick's own buttons
  // (b<n>), hats (h<n>.<mask>) and axes (a<n>+, a<n>-) for the generic pass. Keys aren't read here.
  void pad(const SDL_Event& e, SDL_JoystickID id, SDL_Gamepad* gp, bool raw, const In& in);
};

// The settings file read whole ("" when it isn't there), and written through a .new file renamed over it.
std::string read_controls_text(const std::string& path);
bool write_controls_text(const std::string& path, const std::string& text);
// Every [gamepad_mapping] line given to SDL (an unknown joystick set up once is a gamepad from then on); `log` gets a
// line each.
void add_gamepad_mappings(const rekit::Toml& f, const std::function<void(const std::string&)>& log);

}  // namespace rekit::sdl
