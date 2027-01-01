// Controller and keyboard setup's logic (rekit/controls.h): the settings file's tables, the capture's steps, holding to
// skip, an input taken twice, the save into the shared and device tables, the hotkey's combinations and the generic
// pass's mapping.
#include <string>
#include <vector>

#include "check.h"
#include "rekit/controls.h"
#include "rekit/status.h"

using rekit::Capture;
using rekit::CaptureStep;
using rekit::ControlEntry;
using rekit::Controls;
using rekit::Hotkey;
using rekit::Input;
using rekit::Toml;

namespace {

// ALBW's list (the ALBW lead, 12-21): 22 actions, the Circle Pad a stick, rstick a keyboard-only stick.
Controls albw() {
  Controls c;
  for (const char* b : {"a", "b", "x", "y", "l", "r"}) c.entries.push_back({b, b, ControlEntry::kButton, false, {}, true});
  c.entries.push_back({"zl", "ZL", ControlEntry::kButton, true, {}, true});
  c.entries.push_back({"zr", "ZR", ControlEntry::kButton, true, {}, true});
  for (const char* b : {"start", "select", "up", "down", "left", "right"})
    c.entries.push_back({b, b, ControlEntry::kButton, false, {}, true});
  c.entries.push_back({"circle_pad", "CIRCLE PAD", ControlEntry::kStick, false,
                       {"cpad_up", "cpad_down", "cpad_left", "cpad_right"}, true});
  c.entries.push_back({"rstick", "RIGHT STICK", ControlEntry::kStick, true,
                       {"rstick_up", "rstick_down", "rstick_left", "rstick_right"}, false});
  c.keyboard_first = false;
  c.hotkey_default = {"guide", "back"};
  return c;
}
Input key(const char* n) { return {Input::kKeyboard, n}; }
Input pad(const char* n) { return {Input::kPad, n}; }
// A press and a quick release.
std::string tap(Capture& c, const Input& in, uint64_t* now) {
  c.press(in, *now);
  *now += 100;
  return c.release(in, *now);
}
// What a step took ("" none): a break that skips or refuses fails a check instead of throwing.
std::string got(const Capture& c, const char* id) {
  const auto t = c.taken().find(id);
  return t == c.taken().end() ? "" : t->second;
}
std::string ids(const std::vector<CaptureStep>& s) {
  std::string out;
  for (const CaptureStep& x : s) out += (out.empty() ? "" : " ") + x.id + (x.stick ? "*" : "");
  return out;
}
std::string outs(const std::vector<Hotkey::Out>& v) {
  std::string s;
  for (const Hotkey::Out& o : v) {
    if (!s.empty()) s += " ";
    if (o.kind == Hotkey::kMenu) s += "MENU";
    else if (o.kind == Hotkey::kQuit) s += "QUIT";
    else s += o.button + (o.down ? "+" : "-");
  }
  return s;
}

const char* kAlbwFile =
    "# ALBW settings\n"
    "[keyboard]\n"
    "a = [\"X\"]\n"
    "b = [\"Z\", \"Return\"]  # two keys\n"
    "\n"
    "[gamepad]\n"
    "a = [\"east\"]\n"
    "deadzone = 0.25\n"
    "circle_pad = \"left\"\n"
    "repeat_delay = 400\n"
    "cpad_up = [\n"
    "  \"dpup\",\n"
    "]\n";

}  // namespace

TEST(controls_toml_reads_and_keeps_the_rest) {
  Toml f{kAlbwFile};
  std::vector<std::string> v;
  EXPECT(f.strings("keyboard", "b", &v) && v == std::vector<std::string>({"Z", "Return"}));
  EXPECT(f.strings("gamepad", "circle_pad", &v) && v == std::vector<std::string>({"left"}));
  EXPECT(f.strings("gamepad", "cpad_up", &v) && v == std::vector<std::string>({"dpup"}));  // over three lines
  EXPECT(!f.strings("gamepad", "deadzone", &v));  // a number: not strings
  EXPECT(!f.strings("keyboard", "x", &v));
  f.set("gamepad", "a", "[\"south\"]");
  f.set("gamepad", "cpad_up", "[\"dpleft\"]");
  f.set("gamepad", "b", "[\"west\"]");
  f.set("gamepad_device.0300abcd", "a", "[\"north\"]");
  EXPECT(f.strings("gamepad", "a", &v) && v == std::vector<std::string>({"south"}));
  EXPECT(f.strings("gamepad", "cpad_up", &v) && v == std::vector<std::string>({"dpleft"}));
  EXPECT(f.strings("gamepad", "b", &v) && v == std::vector<std::string>({"west"}));
  std::string raw;
  EXPECT(f.raw("gamepad", "deadzone", &raw) && raw == "0.25");
  EXPECT(f.raw("gamepad", "repeat_delay", &raw) && raw == "400");
  EXPECT(f.text.find("# ALBW settings\n") == 0);
  EXPECT(f.text.find("b = [\"Z\", \"Return\"]  # two keys\n") != std::string::npos);
  EXPECT(f.text.find("  \"dpup\",") == std::string::npos);  // the three lines became one
  EXPECT(f.subtables("gamepad_device") == std::vector<std::string>({"0300abcd"}));
  // The new key is the shared table's own, before the device table.
  EXPECT(f.text.find("b = [\"west\"]") < f.text.find("[gamepad_device.0300abcd]"));
}

TEST(controls_steps_per_device) {
  const Controls c = albw();
  EXPECT(ids(rekit::capture_steps(c, Input::kKeyboard)) ==
         "a b x y l r zl zr start select up down left right cpad_up cpad_down cpad_left cpad_right "
         "rstick_up rstick_down rstick_left rstick_right");
  EXPECT(ids(rekit::capture_steps(c, Input::kPad)) ==
         "a b x y l r zl zr start select up down left right circle_pad* hotkey");
  const auto padsteps = rekit::capture_steps(c, Input::kPad);
  EXPECT(padsteps.back().skippable);
  EXPECT(rekit::capture_steps(c, Input::kKeyboard)[14].label == "CIRCLE PAD UP");
}

TEST(controls_capture_holds_to_skip) {
  Controls c;
  c.entries = {{"a", "A", ControlEntry::kButton, false, {}, true}, {"zl", "ZL", ControlEntry::kButton, true, {}, true},
               {"b", "B", ControlEntry::kButton, false, {}, true}};
  Capture cap(rekit::capture_steps(c, Input::kKeyboard), Input::kKeyboard);
  uint64_t now = 1000;
  // Held on a step that can't be skipped: taken when let go, however long.
  cap.press(key("X"), now);
  EXPECT(cap.tick(now + 1500).empty());
  EXPECT(cap.hold(now + 1500) == 0);
  EXPECT(cap.release(key("X"), now + 1600).empty());
  EXPECT(cap.at() == 1 && got(cap, "a") == "X");
  now += 2000;
  // Held on ZL: half way, then skipped at the hold's time; its release takes nothing.
  cap.press(key("Q"), now);
  EXPECT(cap.hold(now + 500) > 0.49 && cap.hold(now + 500) < 0.51);
  EXPECT(cap.tick(now + 999).empty() && cap.at() == 1);
  EXPECT(cap.tick(now + 1000) == "SKIPPED" && cap.at() == 2);
  EXPECT(cap.release(key("Q"), now + 1200).empty());
  EXPECT(cap.at() == 2 && !cap.taken().count("zl"));
  now += 3000;
  EXPECT(tap(cap, key("Z"), &now).empty());
  EXPECT(cap.done() && got(cap, "b") == "Z");
}

TEST(controls_capture_refuses_an_input_taken) {
  Controls c = albw();
  Capture cap(rekit::capture_steps(c, Input::kPad), Input::kPad);
  uint64_t now = 0;
  EXPECT(tap(cap, pad("east"), &now).empty());
  EXPECT(tap(cap, pad("east"), &now) == "ALREADY TAKEN BY a");
  EXPECT(cap.at() == 1);
  EXPECT(tap(cap, pad("south"), &now).empty());
  for (const char* b : {"north", "west", "leftshoulder", "rightshoulder", "lefttrigger", "righttrigger", "start", "back",
                        "dpup", "dpdown", "dpleft", "dpright"})
    tap(cap, pad(b), &now);
  EXPECT(!cap.done() && cap.steps()[cap.at()].stick);
  EXPECT(tap(cap, pad("leftstick"), &now) == "MOVE A STICK");  // a button doesn't answer a stick
  EXPECT(tap(cap, pad("left"), &now).empty());
  EXPECT(tap(cap, pad("back"), &now).empty());  // the hotkey may share a button
  EXPECT(cap.done() && got(cap, "hotkey") == "back" && got(cap, "circle_pad") == "left");
}

// BT-303: one held and another pressed, where the entry allows it.
TEST(controls_pad_input_reads_one_or_two) {
  rekit::PadInput in{"x", "y"};
  EXPECT(rekit::read_pad_input("north", &in) && in.held.empty() && in.pressed == "north");
  EXPECT(rekit::read_pad_input("rightstick+dpup", &in) && in.held == "rightstick" && in.pressed == "dpup");
  EXPECT(rekit::pad_input(in) == "rightstick+dpup" && rekit::pad_input({"", "north"}) == "north");
  for (const char* bad : {"", "+", "north+", "+north", "north+north", "a+b", "left", "left+north", "back+north+south", "north + south"})
    EXPECT(!rekit::read_pad_input(bad, &in));
  EXPECT(in.held == "rightstick" && in.pressed == "dpup");  // as it was
}

TEST(controls_capture_takes_a_combination) {
  Controls c;
  c.entries = {{"aim", "AIM", ControlEntry::kButton, false, {}, true, false}};
  for (const char* id : {"up", "left", "zoom", "map", "last"}) c.entries.push_back({id, id, ControlEntry::kButton, true, {}, true, true});
  const auto steps = rekit::capture_steps(c, Input::kPad);
  EXPECT(!steps[0].combo && steps[1].combo && !steps.back().combo);
  for (const rekit::CaptureStep& s : rekit::capture_steps(c, Input::kKeyboard)) EXPECT(!s.combo);
  Capture cap(steps, Input::kPad);
  uint64_t now = 0;
  const auto two = [&](const char* held, const char* pressed, bool held_up_first) {
    cap.press(pad(held), now), cap.press(pad(pressed), now + 50);
    const std::string first = cap.release(pad(held_up_first ? held : pressed), now + 100);
    EXPECT(first.empty());
    const std::string said = cap.release(pad(held_up_first ? pressed : held), now + 200);
    now += 1000;
    return said;
  };
  cap.press(pad("rightstick"), now), cap.press(pad("dpup"), now + 10);  // not allowed here: the first alone
  cap.release(pad("dpup"), now + 20), cap.release(pad("rightstick"), now + 30);
  EXPECT(cap.at() == 1 && got(cap, "aim") == "rightstick");
  // The held one a control of its own, and shared by two.
  EXPECT(two("rightstick", "dpup", false).empty() && got(cap, "up") == "rightstick+dpup");
  EXPECT(two("rightstick", "dpup", false) == "ALREADY TAKEN BY up");
  EXPECT(two("dpup", "rightstick", false) == "ALREADY TAKEN BY up");
  EXPECT(two("rightstick", "dpleft", true).empty() && got(cap, "left") == "rightstick+dpleft");
  // Held long with a second button: no skip.
  cap.press(pad("lefttrigger"), now), cap.press(pad("north"), now + 900);
  EXPECT(cap.hold(now + 950) == 0 && cap.tick(now + 2000).empty() && cap.at() == 3);
  cap.release(pad("north"), now + 2100);
  EXPECT(cap.at() == 3);  // the trigger is still down
  cap.release(pad("lefttrigger"), now + 2200), now += 3000;
  EXPECT(got(cap, "zoom") == "lefttrigger+north");
  // A stick moved meanwhile plays no part; one button, and a skip, as ever.
  cap.press(pad("west"), now), cap.press(pad("left"), now + 10), cap.release(pad("left"), now + 20), cap.release(pad("west"), now + 30), now += 1000;
  EXPECT(got(cap, "map") == "west");
  cap.press(pad("misc1"), now);
  EXPECT(cap.tick(now + 1000) == "SKIPPED");
  cap.release(pad("misc1"), now + 1100), now += 2000;
  // The hotkey: its North is a control's combination already.
  EXPECT(tap(cap, pad("lefttrigger"), &now) == "ALREADY TAKEN BY zoom");
  EXPECT(tap(cap, pad("rightstick"), &now).empty() && cap.done());
  Toml f;
  rekit::save_capture(&f, cap, Input::kPad, "0300abcd", "Pro Controller");
  std::vector<std::string> v;
  for (const char* table : {"gamepad", "gamepad_device.0300abcd"})
    EXPECT(f.strings(table, "up", &v) && v == std::vector<std::string>({"rightstick+dpup"}));
  EXPECT(!f.strings("gamepad", "last", &v));
}

TEST(controls_save_shared_and_device_tables) {
  Controls c = albw();
  Toml f{kAlbwFile};
  Capture cap(rekit::capture_steps(c, Input::kPad), Input::kPad);
  uint64_t now = 0;
  for (const char* b : {"south", "east", "north", "west", "leftshoulder", "rightshoulder"}) tap(cap, pad(b), &now);
  cap.press(pad("misc1"), now), cap.tick(now + 1000), cap.release(pad("misc1"), now + 1100), now += 2000;  // ZL skipped
  for (const char* b : {"righttrigger", "start", "back", "dpup", "dpdown", "dpleft", "dpright", "right"}) tap(cap, pad(b), &now);
  cap.press(pad("guide"), now), cap.tick(now + 1000), cap.release(pad("guide"), now + 1100);  // the hotkey skipped
  EXPECT(cap.done() && cap.hotkey_skipped());
  rekit::save_capture(&f, cap, Input::kPad, "0300abcd", "Pro Controller");
  std::vector<std::string> v;
  EXPECT(f.strings("gamepad", "a", &v) && v == std::vector<std::string>({"south"}));
  EXPECT(f.strings("gamepad_device.0300abcd", "a", &v) && v == std::vector<std::string>({"south"}));
  EXPECT(f.strings("gamepad_device.0300abcd", "name", &v) && v == std::vector<std::string>({"Pro Controller"}));
  EXPECT(f.strings("gamepad", "circle_pad", &v) && v == std::vector<std::string>({"right"}));
  EXPECT(!f.strings("gamepad", "zl", &v));  // skipped: the game's default stays
  EXPECT(f.strings("gamepad", "hotkey", &v) && v.empty());  // skipped: none
  std::string raw;
  EXPECT(f.raw("gamepad", "deadzone", &raw) && raw == "0.25");
  EXPECT(f.strings("keyboard", "a", &v) && v == std::vector<std::string>({"X"}));  // the keyboard's untouched
  // The layers: another pad (no device table) reads the shared table; this one its own first.
  f.set("gamepad_device.0300abcd", "b", "[\"north\"]");
  EXPECT(rekit::controls_strings(f, Input::kPad, "0300abcd", "b", &v) && v == std::vector<std::string>({"north"}));
  EXPECT(rekit::controls_strings(f, Input::kPad, "0500ffff", "b", &v) && v == std::vector<std::string>({"east"}));
  // The hotkey's default: the first the pad has.
  Toml empty;
  auto no_guide = [](const std::string& b) { return b != "guide"; };
  for (const bool home_taken : {false, true}) {
    EXPECT(rekit::controls_hotkey(empty, "", c.hotkey_default, no_guide, home_taken) == std::vector<std::string>({"back"}));
    EXPECT(rekit::controls_hotkey(empty, "", {"back", "start"}, nullptr, home_taken) == std::vector<std::string>({"back"}));
    EXPECT(rekit::controls_hotkey(empty, "", {"guide"}, nullptr, home_taken) == std::vector<std::string>({"guide"}));
  }
  EXPECT(rekit::controls_hotkey(empty, "", c.hotkey_default, nullptr, false) == std::vector<std::string>({"guide"}));
  // Where the system takes Home, the next one too (BT-302); what the player set up stays alone.
  EXPECT(rekit::controls_hotkey(empty, "", {"guide", "back", "start"}, nullptr, true) == std::vector<std::string>({"guide", "back"}));
  EXPECT(rekit::controls_hotkey(Toml{"[gamepad]\nhotkey = [\"guide\"]\n"}, "", c.hotkey_default, nullptr, true) == std::vector<std::string>({"guide"}));
  EXPECT(rekit::controls_hotkey(f, "0300abcd", c.hotkey_default, nullptr).empty());
  // The keyboard's save goes to [keyboard] only.
  Capture kb(rekit::capture_steps(c, Input::kKeyboard), Input::kKeyboard);
  now = 0;
  tap(kb, key("K"), &now);
  rekit::save_capture(&f, kb, Input::kKeyboard, "", "");
  EXPECT(f.strings("keyboard", "a", &v) && v == std::vector<std::string>({"K"}));
  EXPECT(f.strings("gamepad", "a", &v) && v == std::vector<std::string>({"south"}));
}

TEST(controls_hotkey_lone_tap_is_delivered_on_release) {
  Hotkey h;
  h.set({"back"}, true);
  EXPECT(outs(h.button("back", true, 0)).empty());  // held back
  EXPECT(h.holding());
  EXPECT(outs(h.button("back", false, 300)) == "back+ back-");
  EXPECT(!h.holding());
  EXPECT(outs(h.button("south", true, 400)) == "south+");
  // Another button with the hotkey down: the held press first, then the hotkey is the game's.
  h.button("back", true, 500);
  EXPECT(outs(h.button("south", true, 510)) == "back+ south+");
  EXPECT(outs(h.button("back", false, 520)) == "back-");
  EXPECT(outs(h.button("south", false, 530)) == "south-");
}

TEST(controls_hotkey_combo_is_swallowed_whole) {
  Hotkey h;
  h.set({"back"}, true);
  h.button("back", true, 0);
  EXPECT(outs(h.button("north", true, 100)) == "MENU");
  EXPECT(outs(h.button("north", false, 200)).empty());
  EXPECT(outs(h.button("back", false, 300)).empty());
  EXPECT(!h.holding());
  EXPECT(outs(h.button("north", true, 400)) == "north+");  // alone: the game's
  // Quit: Start held for the whole time.
  h.button("back", true, 1000);
  EXPECT(outs(h.button("start", true, 1100)).empty());
  EXPECT(outs(h.tick(1100 + Hotkey::kQuitHoldMs - 1)).empty());
  EXPECT(outs(h.tick(1100 + Hotkey::kQuitHoldMs)) == "QUIT");
  EXPECT(outs(h.button("start", false, 2500)).empty());
  EXPECT(outs(h.button("back", false, 2600)).empty());
}

TEST(controls_hotkey_short_start_does_not_quit) {
  Hotkey h;
  h.set({"back"}, true);
  h.button("back", true, 0);
  h.button("start", true, 100);
  EXPECT(outs(h.tick(600)).empty());
  EXPECT(outs(h.button("start", false, 700)) == "back+ start+ start-");  // the game's Select+Start
  EXPECT(outs(h.tick(5000)).empty());
  EXPECT(outs(h.button("back", false, 800)) == "back-");
  // No quit hook: Start is any other button.
  Hotkey n;
  n.set({"back"}, false);
  n.button("back", true, 0);
  EXPECT(outs(n.button("start", true, 100)) == "back+ start+");
  EXPECT(outs(n.tick(5000)).empty());
  // No hotkey: everything passes.
  Hotkey none;
  EXPECT(outs(none.button("back", true, 0)) == "back+");
}

TEST(controls_generic_mapping) {
  Capture cap(rekit::generic_capture_steps(), Input::kJoystick);
  uint64_t now = 0;
  auto joy = [](const char* n) { return Input{Input::kJoystick, n}; };
  for (const char* b : {"h0.1", "h0.4", "h0.8", "h0.2", "b9", "b8", "b1", "b2", "b0", "b3", "b4", "b5"})
    tap(cap, joy(b), &now);
  tap(cap, joy("a2+"), &now);  // a trigger
  cap.press(joy("b7"), now), cap.tick(now + 1000), cap.release(joy("b7"), now + 1100), now += 2000;  // no right trigger
  tap(cap, joy("b10"), &now), tap(cap, joy("b11"), &now);
  tap(cap, joy("a0-"), &now);  // left stick left: plain
  tap(cap, joy("a1+"), &now);  // left stick up on a flipped axis: inverted
  for (int i = 0; i < 3; ++i) cap.press(joy("b6"), now), cap.tick(now + 1000), cap.release(joy("b6"), now + 1100), now += 2000;
  EXPECT(cap.done());
  EXPECT(rekit::generic_mapping(cap, "03000000aabb", "Pad, Cheap") ==
         "03000000aabb,Pad  Cheap,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,start:b9,back:b8,a:b1,b:b2,x:b0,y:b3,"
         "leftshoulder:b4,rightshoulder:b5,lefttrigger:a2,leftstick:b10,rightstick:b11,leftx:a0,lefty:a1~,");
}

// BT-164: the launcher's question. ALBW's recipe written by --controls and read back by a launcher: every entry, its
// kind, skip, on_pad and stick keys, the defaults and the file, a path with a quote and a backslash kept.
TEST(controls_launcher_answer_round_trips) {
  Controls c = albw();
  c.entries[3].combo = true;
  const std::string file = "C:\\Users\\a \"b\"/settings.toml";
  const std::string json = rekit::controls_json(c, file);
  Controls back;
  std::string got_file, error;
  EXPECT(rekit::parse_controls(json, &back, &got_file, &error));
  EXPECT(error.empty());
  EXPECT(got_file == file);
  EXPECT(back.entries.size() == c.entries.size());
  int same = 0;
  for (size_t k = 0; k < back.entries.size() && k < c.entries.size(); ++k) {
    const ControlEntry &a = c.entries[k], &b = back.entries[k];
    same += a.id == b.id && a.label == b.label && a.kind == b.kind && a.skippable == b.skippable && a.on_pad == b.on_pad && a.combo == b.combo &&
            (a.kind != ControlEntry::kStick || a.keys == b.keys);
  }
  EXPECT(same == static_cast<int>(c.entries.size()));
  EXPECT(!back.keyboard_first);
  EXPECT((back.hotkey_default == std::vector<std::string>{"guide", "back"}));
  EXPECT(rekit::capture_steps(back, Input::kPad).size() == rekit::capture_steps(c, Input::kPad).size());
  EXPECT(rekit::capture_steps(back, Input::kKeyboard).size() == rekit::capture_steps(c, Input::kKeyboard).size());
}

// What a launcher refuses (nothing taken), and what a game says in its status and where its file is.
TEST(controls_launcher_answer_refusals_and_status) {
  Controls out;
  out.entries.push_back({"kept", "KEPT"});
  std::string f = "kept", error;
  const std::string good = rekit::controls_json(albw(), "/u/settings.toml");
  std::string newer = good;
  newer.replace(newer.find("\"kit\": 1"), 8, "\"kit\": 99");
  std::string short_stick = good;
  short_stick.replace(short_stick.find("\"cpad_right\""), 12, "");
  short_stick.replace(short_stick.find("\"cpad_left\", "), 13, "\"cpad_left\"");
  for (const std::string& bad : {newer, short_stick, std::string("{\"kit\": 1, \"error\": \"this game has no controller setup\"}"),
                                 std::string("{\"kit\": 1, \"controls\": {\"file\": \"/u/s.toml\", \"entries\": []}}"),
                                 std::string("not json")}) {
    error.clear();
    EXPECT(!rekit::parse_controls(bad, &out, &f, &error));
    EXPECT(!error.empty());
  }
  EXPECT(out.entries.size() == 1 && f == "kept");
  EXPECT(rekit::served_controls(albw()) == rekit::kServedControls && rekit::served_controls(Controls{}) == 0);
  EXPECT(rekit::serves_controls({"--controls"}) && !rekit::serves_controls({"--status"}) && !rekit::serves_controls({}));
  EXPECT(rekit::controls_file(albw(), "") == "");
  EXPECT(rekit::controls_file(albw(), "/u/albw").find("settings.toml") != std::string::npos);
  rekit::Status s;
  s.game = "albw", s.controls = rekit::kServedControls;
  rekit::Status r;
  EXPECT(rekit::parse_status(rekit::status_json(s), &r) && r.controls == rekit::kServedControls);
  s.controls = 0;
  EXPECT(rekit::status_json(s).find("controls") == std::string::npos);
}
