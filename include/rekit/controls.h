#pragma once
// Controller and keyboard setup for a game without a button setup of its own (BT-163; docs/controls.md): the recipe's
// list of the game's buttons, the CONTROLLERS page's capture (press each in turn, hold to skip one that may be skipped),
// the game's settings file's tables, a pad's hotkey combinations, and the generic layout pass that makes an unknown
// joystick a gamepad. No SDL here: the page and the events are rekit/sdl/game_menu.h's. The capture's rules follow
// EmulationStation's GuiInputConfig and InputManager (RetroPie's fork, MIT; third_party/emulationstation/LICENSE).
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace rekit {

// One of the game's buttons, as the page asks for it.
struct ControlEntry {
  std::string id;          // its key in the settings file: "a", "zl", "circle_pad"
  std::string label;       // the page's words: "A", "CIRCLE PAD"
  enum Kind { kButton, kStick } kind = kButton;
  bool skippable = false;  // held on the page: skipped (the game's default stays)
  // A stick: a pad assigns it whole ("left" | "right" | "none" under its id), the keyboard its four keys, written
  // under these action ids in up, down, left, right order.
  std::array<std::string, 4> keys;
  bool on_pad = true;      // false: asked on the keyboard only (ALBW's rstick: the game reads the other stick itself)
  bool combo = false;      // a button on a pad: two may be given, one held and another pressed (BT-303; PadInput)
};

// The recipe's controls. Empty entries: the kit's controller setup is off for the game (no page, no hook, no hotkey).
struct Controls {
  std::vector<ControlEntry> entries;  // asked in this order; on a pad the kit's hotkey entry follows the last
  // False (a game that never assumed a keyboard: retro-re, ALBW): the page opens by itself at start when no set-up
  // device is connected, and when an unknown joystick is plugged in. True (a keyboard-first PC game): never by itself.
  bool keyboard_first = true;
  std::string file = "settings.toml";  // the game's settings, under the menu's user_folder
  // The hotkey's default, in order: the first button the pad has (on a Mac, after "guide", the next one too:
  // controls_hotkey). Skipping the hotkey entry saves none.
  std::vector<std::string> hotkey_default = {"back"};
  std::function<void()> reload;        // after a save: the game reads its bindings again
};

// The pad names the kit writes (ALBW's): positional face buttons, SDL's names for the rest.
//   south east west north back guide start leftstick rightstick leftshoulder rightshoulder dpup dpdown dpleft dpright
//   misc1 paddle1..paddle4 touchpad lefttrigger righttrigger; a stick moved: "left" or "right".
// Keyboard: SDL key names ("X", "Return", "Right Shift"). A raw joystick's (the generic pass): b<n>, h<n>.<mask>,
// a<n>+ and a<n>- .
struct Input {
  enum Device { kKeyboard, kPad, kJoystick } device = kKeyboard;
  std::string name;
  bool operator==(const Input& o) const { return device == o.device && name == o.name; }
};

// What a control's list holds for a pad (BT-303): a button's name, or two joined by kComboJoin, the held one first:
// "north", "rightstick+dpup". The game presses the control when `pressed` goes down with `held` down (empty: none).
constexpr char kComboJoin = '+';
struct PadInput {
  std::string held, pressed;
};
bool is_pad_button(const std::string& name);  // one of the button names above, the triggers among them (no stick moved)
// False, nothing taken: a name that isn't one, more than two, or one button twice.
bool read_pad_input(const std::string& s, PadInput* out);
std::string pad_input(const PadInput& in);    // as the file has it

// --- The settings file: a small TOML subset (tables, dotted table names, string, list-of-strings, number and bool
// values, # comments). Edits keep every other line as it was.
struct Toml {
  std::string text;
  // A key's value as written ("[\"east\"]", "\"left\"", "0.25"); false when the table or the key is missing.
  bool raw(const std::string& table, const std::string& key, std::string* value) const;
  // A string or a list of strings; false when missing or another type.
  bool strings(const std::string& table, const std::string& key, std::vector<std::string>* out) const;
  bool has_table(const std::string& table) const;
  // The key set to `value` (already TOML: quote_list or quote), in place when it is there, else added at the end of
  // its table, else the table added at the end of the file.
  void set(const std::string& table, const std::string& key, const std::string& value);
  // Every table whose name starts with `prefix` + "." (the device tables): the rest of each name.
  std::vector<std::string> subtables(const std::string& prefix) const;
};
std::string toml_quote(const std::string& s);
std::string toml_list(const std::vector<std::string>& v);

// The tables. Shared: [keyboard], [gamepad]. On top, per device: [gamepad_device.<SDL GUID>] (name = the SDL name,
// then only what that pad's setup saved). An unknown joystick's mapping: [gamepad_mapping], <GUID> = "<SDL mapping>".
constexpr const char* kKeyboardTable = "keyboard";
constexpr const char* kPadTable = "gamepad";
constexpr const char* kDeviceTable = "gamepad_device";
constexpr const char* kMappingTable = "gamepad_mapping";
constexpr const char* kHotkeyId = "hotkey";

// A key read through the layers: the device's table first (guid non-empty), then the shared one.
bool controls_strings(const Toml& f, Input::Device device, const std::string& guid, const std::string& key,
                      std::vector<std::string>* out);
// The pad's hotkey: the file's (device, then shared), else the first of `defaults` that `has` says the pad has.
// Empty: none (skipped on the page). `home_taken`: the system takes the Home button (macOS 26 opens its games app), so
// where "guide" is the first, the next the pad has is a hotkey as well (BT-302).
#if defined(__APPLE__)
constexpr bool kHomeTaken = true;
#else
constexpr bool kHomeTaken = false;
#endif
std::vector<std::string> controls_hotkey(const Toml& f, const std::string& guid, const std::vector<std::string>& defaults,
                                         const std::function<bool(const std::string&)>& has, bool home_taken = kHomeTaken);

// --- The page's capture: one device, the recipe's entries in order.
struct CaptureStep {
  std::string id;       // the key written (a stick's on the keyboard: one of its four directions)
  std::string label;    // "A", "CIRCLE PAD UP", "HOTKEY"
  bool skippable = false;
  bool stick = false;   // a pad's whole stick: only a stick moved answers it
  bool combo = false;   // on a pad: one button, or one held and another pressed
};
// The steps for a device: on the keyboard a stick's four keys and no hotkey, on a pad (and a mapped joystick) a stick
// whole, the on_pad == false entries left out and the hotkey last (always skippable).
std::vector<CaptureStep> capture_steps(const Controls& c, Input::Device device);

class Capture {
 public:
  static constexpr uint64_t kHoldToSkipMs = 1000;  // GuiInputConfig's HOLD_TO_SKIP_MS
  Capture(std::vector<CaptureStep> steps, Input::Device device);
  // An input pressed or let go (another device's is ignored). A press is taken when it is let go; held for
  // kHoldToSkipMs on a step that may be skipped, the step is skipped instead (tick says so). Each returns what it did,
  // for the page: "" nothing, else words ("ALREADY TAKEN BY A", "SKIPPED"). On a combo step a second button pressed
  // with the first held makes the two one input, taken when both are let go; such a hold never skips.
  std::string press(const Input& in, uint64_t now);
  std::string release(const Input& in, uint64_t now);
  std::string tick(uint64_t now);
  bool done() const { return at_ >= steps_.size(); }
  size_t at() const { return at_; }
  const std::vector<CaptureStep>& steps() const { return steps_; }
  // How far the held input is to a skip, 0 to 1 (0 when none is held or the step may not be skipped).
  double hold(uint64_t now) const;
  // What was taken: step id -> the input's name; a skipped step is absent (a skipped hotkey: hotkey_skipped).
  const std::map<std::string, std::string>& taken() const { return taken_; }
  bool hotkey_skipped() const { return hotkey_skipped_; }

 private:
  std::vector<CaptureStep> steps_;
  Input::Device device_;
  size_t at_ = 0;
  std::map<std::string, std::string> taken_;
  bool hotkey_skipped_ = false;
  bool holding_ = false, skipped_held_ = false;
  Input held_, second_;  // second_: a combo step's other button ("" none)
  bool held_down_ = false, second_down_ = false;
  uint64_t held_from_ = 0;
  std::string take(const Input& in);
};

// A finished capture written into the file: the keyboard's into [keyboard]; a pad's into [gamepad] (so a game that
// reads only that table has it) and into its device table under `guid` (with `name`). Each action is replaced by a
// one-name list; a stick by "left" | "right"; the hotkey by its list (none: []). Every other key stays as it was.
void save_capture(Toml* f, const Capture& c, Input::Device device, const std::string& guid, const std::string& name);

// --- The pad hotkey (as RetroPie's): held, with North (the top face button) it opens the kit's menu; with Start held
// for kQuitHoldMs it quits the game. The hotkey's own press is held back until it is let go, then delivered, down and
// up, when no combination was made; a combination is swallowed whole (the hotkey's press and release, the other
// button's press and release), so the game never sees half of one. Any other button while the hotkey is down lets the
// held press go first, in order, and the hotkey is then the game's until it is let go. Start let go before
// kQuitHoldMs is the game's too: the hotkey's press, Start's press and Start's release, in order.
class Hotkey {
 public:
  static constexpr uint64_t kQuitHoldMs = 1000;
  enum Kind { kDeliver, kMenu, kQuit };
  struct Out {
    Kind kind;
    std::string button;  // kDeliver: the button
    bool down = false;   // kDeliver: its press or its release
  };
  // The hotkey's buttons for this pad (empty: none, everything passes); `quit`: whether Hotkey+Start may quit.
  void set(std::vector<std::string> hotkey, bool quit) { hotkey_ = std::move(hotkey), quit_ = quit; }
  std::vector<Out> button(const std::string& name, bool down, uint64_t now);
  std::vector<Out> tick(uint64_t now);
  bool holding() const { return state_ != kIdle; }
  const std::string& held() const { return down_; }  // the hotkey button down ("" none)
  void reset() { state_ = kIdle, down_.clear(), eat_.clear(); }  // the menu took over: what is held is its

 private:
  enum State { kIdle, kHeld, kStartHeld, kSwallow, kPassing } state_ = kIdle;
  std::vector<std::string> hotkey_;
  bool quit_ = false;
  std::string down_;       // the hotkey button held
  uint64_t start_from_ = 0;
  std::vector<std::string> eat_;  // releases still to swallow
  bool is_hotkey(const std::string& b) const;
};

// --- The generic layout pass for a joystick SDL's database does not know (EmulationStation's own list): each of
// these asked in turn; what was taken becomes an SDL mapping, kept under [gamepad_mapping] and added at every start.
struct GenericStep {
  const char* target;  // SDL's mapping name: "a", "dpup", "leftx-" (a stick's direction), "lefttrigger"
  const char* label;   // "BOTTOM FACE BUTTON"
  bool skippable;
};
const std::vector<GenericStep>& generic_steps();
std::vector<CaptureStep> generic_capture_steps();
// The mapping for SDL_AddGamepadMapping: "<guid>,<name>,a:b0,...". A stick's direction asked as its left or up:
// a<n>- maps plainly, a<n>+ inverted (a<n>~).
std::string generic_mapping(const Capture& c, const std::string& guid, const std::string& name);

// --- The launcher's question (BT-164; DESIGN.md, The launcher contract): `game --controls` prints one JSON line, the
// recipe's controls and the settings file they are saved in, and exits 0; a game whose controls are off answers
// {"kit": 1, "error": ...} and exits 2. A game says it answers in its --status: Status::controls = served_controls(c).
//   {"kit": 1, "controls": {"file": "<absolute>", "keyboard_first": false, "hotkey_default": ["guide", "back"],
//    "entries": [{"id": "a", "label": "A", "kind": "button", "skippable": false, "on_pad": true}, {"id": "circle_pad",
//    ..., "kind": "stick", "keys": ["cpad_up", "cpad_down", "cpad_left", "cpad_right"]}, ...]}}
// `reload` does not travel: a launcher saves only while the game is not running.
bool serves_controls(const std::vector<std::string>& args);  // args after the program's name: first "--controls"
int served_controls(const Controls& c);                      // kServedControls, or 0 when its entries are empty
std::string controls_json(const Controls& c, const std::string& file_path);
bool parse_controls(const std::string& json, Controls* out, std::string* file_path, std::string* error = nullptr);
// The settings file under the game's user folder ("" without one): what the in-game page and --controls both use.
std::string controls_file(const Controls& c, const std::string& user_folder);
// Answers it on stdout: the file is controls_file's. Returns the exit (0, or 2 with no entries or no folder).
int serve_controls(const Controls& c, const std::string& user_folder);

}  // namespace rekit
