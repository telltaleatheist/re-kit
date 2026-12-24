// A game's buttons set up on a controller or the keyboard, its program, its settings file and SDL stood in for
// (docs/plan-launcher-core.md, step 13). What Capture takes and how it is saved are the kit's to test (test_controls.cpp).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "check.h"
#include "core/controllers.h"

using namespace sdlfe::core;
namespace own = sdlfe::own;
using rekit::Input;

namespace {
using Said = std::vector<std::string>;
using E = ControllersEvents;
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
struct World {
  Said heard;
  std::map<int, ControllersGame> about{{0, {"g0", "Game", "bin0", true, false}}, {1, {"g1", "Other", "bin1", true, false}}, {2, {"g2", "Old", "bin2", false, false}}};
  Recipe answer;
  std::map<std::string, std::string> files;
  std::vector<Controller> connected{{"aa", "Pad", true}, {"bb", "Stick", false}};
  E::Learnt learnt = E::kKnown;
  bool writes = true;
  std::atomic<bool> held{false};
  std::atomic<int> asked{0}, stopped{0};
  Games games{[](const Question&, const std::atomic<bool>&) { return Answer{}; }};
  Jobs jobs{&games, [](int) {}, [](const Job&, const own::Result&) {}};
  Controllers c{&jobs, work(), events()};

  World() {
    answer.how = Recipe::kRead, answer.file = "settings";
    answer.controls.entries = {{"a", "A", rekit::ControlEntry::kButton, false, {}, true}, {"b", "B", rekit::ControlEntry::kButton, true, {}, true}};
  }
  ControllersWork work() {
    ControllersWork w;
    w.recipe = [this](const std::string& bin, const std::atomic<bool>& stop) {
      ++asked;
      while (held && !stop) nap(1);
      if (stop) ++stopped;
      Recipe r = answer;
      r.file += "-" + bin;
      return r;
    };
    w.read = [this](const std::string& p) { return files[p]; };
    w.write = [this](const std::string& p, const std::string& t) { return writes && (files[p] = t, true); };
    return w;
  }
  E events() {
    E on;
    on.about = [this](int g) { return about[g]; };
    on.opened = [this](int g, const rekit::Toml&) { heard.push_back("opened " + std::to_string(g)), c.set_controllers(connected); };
    on.not_opened = [this](int g, const Refused& r) { heard.push_back("not opened " + std::to_string(g) + " " + r.code + ": " + r.words); };
    on.starts = [this](int d) { heard.push_back("starts " + std::to_string(d) + (c.layout() ? " layout" : "")); };
    on.learn = [this](size_t n, const std::string& m) { return heard.push_back("learn " + std::to_string(n) + " " + m.substr(0, 8)), learnt; };
    on.asks = [this] {
      const rekit::Capture& cap = *c.capture();
      const std::string s = "asks " + (cap.done() ? "nothing" : cap.steps()[cap.at()].label) + (c.said().empty() ? "" : " (" + c.said() + (c.said_bad() ? "!)" : ")"));
      if (heard.empty() || heard.back() != s) heard.push_back(s);
    };
    on.ended = [this](int d, E::End how, const std::string& w) {
      heard.push_back("ended " + std::to_string(d) + (how == E::kSaved ? " saved " : how == E::kNotSaved ? " not saved " : how == E::kNoLayout ? " no layout " : " stopped ") + w);
      if (c.device() != -1 || c.capture()) heard.push_back("still set up");
    };
    return on;
  }
  Said take() { return std::exchange(heard, {}); }
  std::string last() {
    const Said s = take();
    return s.empty() ? "nothing" : s.back();
  }
  bool open(int g = 0) {
    const auto no = c.open(g);
    c.wait();
    return !no;
  }
  void press(Input::Device d, const std::string& name, uint64_t from, uint64_t to) {
    c.input({d, name}, true, from);
    for (uint64_t t = from; t < to; t += 100) c.tick(t);
    c.input({d, name}, false, to);
  }
  void lay_out() {  // every step that may be skipped is; the others get a button each
    for (uint64_t t = 0, n = 0; c.layout() && n < 60; ++n, t += 3000) {
      const bool skip = c.capture()->steps()[c.capture()->at()].skippable;
      press(Input::kJoystick, skip ? "b99" : "b" + std::to_string(n), t, skip ? t + 1500 : t + 50);
    }
  }
};
}  // namespace

// The keyboard, then a pad: each button in turn, one held skipped, one taken twice said; what was pressed in the game's file.
TEST(launcher_core_controllers_set_two_up) {
  World w;
  w.files["settings-bin0"] = "# mine\n[sound]\nmusic = 0.5\n";
  EXPECT(w.c.missing().empty() && w.open() && w.c.game() == 0 && w.c.file() == "settings-bin0" && (w.take() == Said{"opened 0"}));
  EXPECT(!w.c.start(0) && w.c.device() == 0 && w.c.start(1)->code == "busy");
  w.press(Input::kPad, "south", 0, 100);  // another device's: nothing
  w.press(Input::kKeyboard, "X", 200, 300), w.press(Input::kKeyboard, "X", 400, 500), w.press(Input::kKeyboard, "Escape", 600, 700);
  EXPECT((w.take() == Said{"starts 0", "asks A", "asks B", "asks B (ALREADY TAKEN BY A!)", "asks B", "ended 0 saved The keyboard is set up."}));
  const std::string& saved = w.files["settings-bin0"];
  EXPECT(saved.rfind("# mine\n[sound]\nmusic = 0.5\n", 0) == 0 && saved.find("[keyboard]\na = [\"X\"]\nb = [\"Escape\"]\n") != std::string::npos && w.c.settings().has_table("keyboard"));
  EXPECT(!w.c.start(1) && !w.c.layout());
  w.press(Input::kPad, "east", 0, 100), w.press(Input::kPad, "south", 200, 1500);
  EXPECT(w.last() == "asks HOTKEY (SKIPPED)");
  w.press(Input::kPad, "back", 1600, 1700);
  EXPECT(w.last() == "ended 1 saved Pad is set up." && w.c.settings().has_table("gamepad_device.aa"));
  // The last one held: skipped in time, saved as it is let go. Stopped then instead, the file is as it was.
  const std::string before = w.files["settings-bin0"];
  for (const bool stop : {true, false}) {
    EXPECT(!w.c.start(1));
    w.press(Input::kPad, "east", 0, 100), w.press(Input::kPad, "south", 200, 300), w.take();
    w.c.input({Input::kPad, "back"}, true, 400);
    for (uint64_t t = 400; t < 9000; t += 100) w.c.tick(t);
    EXPECT(w.last() == "asks nothing (SKIPPED)" && w.c.device() == 1 && w.files["settings-bin0"] == before);
    if (stop) w.c.cancel("CANCEL");
    else w.c.input({Input::kPad, "back"}, false, 9000);
    EXPECT(w.last() == (stop ? "ended 1 stopped " : "ended 1 saved Pad is set up.") && (w.files["settings-bin0"] == before) == stop);
  }
  std::vector<std::string> b;
  EXPECT(w.c.settings().strings("gamepad", "b", &b) && w.c.settings().strings("keyboard", "b", &b));
}

// An unknown controller: its layout first, kept before the game's own buttons are asked. One that stays unknown, or
// whose game's file can't be written, is said.
TEST(launcher_core_controllers_learn_an_unknown_one) {
  World w;
  w.open(), w.take();
  EXPECT(!w.c.start(2) && w.c.layout());
  w.lay_out();
  Said s = w.take();
  EXPECT(s.front() == "starts 2 layout" && s.back() == "asks A (LAYOUT SAVED)" && std::count(s.begin(), s.end(), "starts 2") == 1);
  EXPECT(std::count(s.begin(), s.end(), "learn 1 bb,Stick") == 1 && w.files["settings-bin0"].find("[gamepad_mapping]\nbb = ") == 0);
  EXPECT(w.c.controllers()[1].known && w.c.device() == 2);
  w.writes = false;
  w.press(Input::kPad, "east", 0, 100), w.press(Input::kPad, "north", 200, 300), w.press(Input::kPad, "back", 400, 500);
  EXPECT(w.last() == "ended 2 not saved Could not save settings-bin0.");

  for (const E::Learnt l : {E::kRefused, E::kStillUnknown}) {
    World no;
    no.learnt = l, no.open(), no.c.start(2);
    no.lay_out();
    EXPECT(no.last() == "ended 2 no layout This controller could not be set up." && !no.c.controllers()[1].known);
    EXPECT(no.files["settings-bin0"].empty() == (l == E::kRefused));
  }

  // Refused, it isn't kept for the next save either: the keyboard's holds only an earlier layout.
  for (const std::string& kept : {std::string(), std::string("[gamepad_mapping]\nbb = \"earlier\"\n")}) {
    World no;
    no.files["settings-bin0"] = kept, no.learnt = E::kRefused, no.open(), no.c.start(2);
    no.lay_out();
    EXPECT(no.files["settings-bin0"] == kept && no.c.settings().text == kept && !no.c.start(0));
    no.press(Input::kKeyboard, "X", 0, 100), no.press(Input::kKeyboard, "Y", 200, 300);
    const std::string& saved = no.files["settings-bin0"];
    EXPECT(no.last() == "ended 0 saved The keyboard is set up." && saved.rfind(kept, 0) == 0 && saved.find("Stick") == std::string::npos);
    EXPECT((saved.find("[gamepad_mapping]") != std::string::npos) == !kept.empty());
  }
}

// Refused with a name; stopped, nothing is written, and one plugged in meanwhile changes nothing until then.
TEST(launcher_core_controllers_refuse_and_stop) {
  World w;
  EXPECT(w.c.start(0)->code == "bad_input" && w.c.open(-1)->code == "bad_input" && w.c.open(2)->code == "too_old" && w.asked == 0);
  w.about[0].running = true;  // opened all the same: its devices can be read
  EXPECT(w.open() && w.c.start(0)->code == "running" && w.c.start(3)->code == "bad_input" && w.c.start(-1)->code == "bad_input" && w.c.device() == -1);
  w.about[0].running = false, w.take();
  EXPECT(!w.c.start(1));
  w.c.set_controllers({});
  EXPECT(w.c.controllers().size() == 2);
  w.press(Input::kPad, "east", 0, 100), w.c.cancel("Esc"), w.c.cancel("Esc");
  Said s = w.take();
  EXPECT(s.back() == "ended 1 stopped " && std::count(s.begin(), s.end(), s.back()) == 1 && w.files["settings-bin0"].empty());
  EXPECT(!w.c.start(1) && w.c.device() == 1);  // again at once
  w.c.cancel("CANCEL"), w.take();
  w.c.set_controllers({});
  EXPECT(w.c.controllers().empty() && w.c.start(1)->code == "bad_input");
  EXPECT(!w.c.start(0));
  w.c.close();
  EXPECT(w.c.game() == -1 && w.last() == "ended 0 stopped " && w.c.start(0)->code == "bad_input");
  w.c.input({Input::kKeyboard, "X"}, true, 0), w.c.tick(5);
  EXPECT(w.take().empty());

  w.answer.how = Recipe::kNoAnswer;
  EXPECT(w.open() && (w.take() == Said{"not opened 0 no_answer: This game's controller setup could not be read."}) && w.c.game() == -1);
  w.answer.how = Recipe::kFailed;
  EXPECT(w.open() && (w.take() == Said{"not opened 0 failed: This game's controller setup could not be read."}));
  E half = w.events();
  half.learn = nullptr;
  Controllers no(&w.jobs, w.work(), half);
  EXPECT((no.missing() == Said{"learn"}) && no.open(0)->code == "bad_input");
}

// Left while its program is asked: told to stop, its late answer told to nobody, and no update goes in beside it. The
// other way about, one being put in place, it isn't asked.
TEST(launcher_core_controllers_give_an_ask_up) {
  World w;
  w.held = true;
  EXPECT(!w.c.open(0) && w.c.at_work(0) && !w.c.at_work(1));
  while (!w.asked) nap(1);
  w.c.close();
  for (int k = 0; k < 2000 && w.c.at_work(0); ++k) nap(1);
  w.c.frame();
  EXPECT(!w.c.at_work(0) && w.stopped == 1 && w.take().empty());
  EXPECT(!w.c.open(0) && !w.c.open(1));  // another asked: the first's answer isn't the second's
  while (w.asked < 3) nap(1);
  w.held = false;
  for (int k = 0; k < 2000 && w.c.game() < 0; ++k) w.c.frame(), nap(1);
  EXPECT((w.take() == Said{"opened 1"}) && w.c.file() == "settings-bin1" && w.stopped == 2);
  w.held = true;
  EXPECT(!w.c.open(0));
  w.c.leave(), w.c.end();
  EXPECT(w.stopped == 3 && !w.c.at_work(0));

  World u;
  std::atomic<bool> putting{false}, let{false};
  u.held = true;
  EXPECT(!u.c.open(0));
  Job* b = &u.jobs.begin(Job::kGameInstall, 0, Job::kBackground);
  b->start("Update", [&, b](const own::ProgressFn&) {
    own::Result r;
    if (b->wait_to_put([] { return Job::kClosed; }, [] {}) != Job::kGo) return r;
    putting = true;
    while (!let) nap(1);
    return r.ok = true, r;
  });
  const auto give = [&](int ms) {
    for (int k = 0; k < ms && !putting; ++k) u.jobs.give([](int) { return false; }, [&](int g) { return u.c.at_work(g); }), nap(1);
  };
  give(50);
  EXPECT(!putting);
  u.held = false, u.c.wait(), give(3000);
  EXPECT(putting && u.c.game() == 0 && u.c.open(0)->code == "busy" && u.c.game() == 0 && u.asked == 1);
  let = true;
  while (u.jobs.now(Job::kBackground)) u.jobs.finish(Job::kBackground), nap(1);
}
