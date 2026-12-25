// What the launcher does with SDL for its web-page window: a controller's presses as the page's words, and the system's
// own box when there is no window.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "check.h"
#include "frontend/sdl/pad_input.h"
#include "frontend/sdl/plain_box.h"
#include "frontend/sdl/run_log.h"
#include "virtual_pad.h"

using namespace rekit_test;

TEST(window_controller_words) {
  NoRealPads none;
  std::vector<std::string> said;
  sdlfe::PadInput in([&](const std::string& name, bool again) { said.push_back(name + (again ? " again" : "")); });
  const auto press = [&](SDL_JoystickID id, SDL_GamepadButton b) { in.event(pad_button(id, b, true)), in.event(pad_button(id, b, false)); };
  for (const Printed& p : kPrinted) {
    VirtualPad vp(true, p.name, p.product, p.vendor);
    SDL_Gamepad* const g = SDL_OpenGamepad(vp.id);
    said.clear();
    press(vp.id, p.accept), press(vp.id, p.back);
    EXPECT((said == std::vector<std::string>{"press", "back"}));
    SDL_CloseGamepad(g);
  }
  VirtualPad vp(true, "Switch Pro", 0x2009, 0x057e);
  SDL_Gamepad* const g = SDL_OpenGamepad(vp.id);
  said.clear();
  for (const auto b : {SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST}) press(vp.id, b);
  EXPECT((said == std::vector<std::string>{"press", "back", "tab_left", "tab_right", "more", "extra"}));  // X is at the top there
  // Held: after 400 ms, then each 120; let go, or not listened to: no more.
  said.clear();
  EXPECT(in.tick() == -1);
  in.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_DPAD_DOWN, true));
  const Uint64 t = SDL_GetTicks();
  in.tick(t + 300), in.tick(t + 450);
  EXPECT(in.tick(t + 460) <= 120);
  in.tick(t + 600);
  EXPECT((said == std::vector<std::string>{"down", "down again", "down again"}));
  in.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_DPAD_DOWN, false));
  EXPECT(in.tick(t + 2000) == -1);
  // The sticks: the left one moves, the right one scrolls.
  const auto stick = [&](SDL_GamepadAxis a, Sint16 v) {
    SDL_Event e{};
    e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, e.gaxis.which = vp.id, e.gaxis.axis = static_cast<Uint8>(a), e.gaxis.value = v;
    in.event(e);
  };
  said.clear();
  stick(SDL_GAMEPAD_AXIS_LEFTX, 9000), stick(SDL_GAMEPAD_AXIS_LEFTX, -30000), stick(SDL_GAMEPAD_AXIS_LEFTX, -12000), stick(SDL_GAMEPAD_AXIS_LEFTX, 0), stick(SDL_GAMEPAD_AXIS_RIGHTY, 30000);
  EXPECT((said == std::vector<std::string>{"left", "scroll_down"}));
  in.listen(false);
  EXPECT(in.tick(SDL_GetTicks() + 5000) == -1);
  press(vp.id, SDL_GAMEPAD_BUTTON_START);
  EXPECT(said.size() == 2);
  SDL_CloseGamepad(g);
}

TEST(window_plain_box) {
  int press = 0;
  bool shown = true;
  std::string title, words, buttons;
  const sdlfe::ShowBox show = [&](const SDL_MessageBoxData* d, int* button) {
    title = d->title, words = d->message, buttons.clear();
    for (int i = 0; i < d->numbuttons; ++i)
      buttons += std::string(d->buttons[i].text) + (d->buttons[i].flags & SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT ? "*" : "") + (d->buttons[i].flags & SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT ? "!" : "") + " ";
    return *button = press, shown;
  };
  const sdlfe::state::Question q = sdlfe::window_failed("graphics", "BattleTech launcher");
  EXPECT(sdlfe::ask_plainly(q, show) == "update");
  std::printf("  box: %s | %s | %s\n", title.c_str(), words.c_str(), buttons.c_str());
  EXPECT(title == "The BattleTech launcher's window can't be opened" && buttons == "Update* Try again Quit! " && words.find("graphics driver") != std::string::npos);
  press = 1; EXPECT(sdlfe::ask_plainly(q, show) == "again");
  press = -1; EXPECT(sdlfe::ask_plainly(q, show) == "quit");
  shown = false, press = 0; EXPECT(sdlfe::ask_plainly(q, show) == "quit");  // no box can be shown either
  shown = true, press = 1;
  EXPECT(sdlfe::ask_plainly(sdlfe::window_failed("libraries", "BattleTech launcher", "libX11.so.6 libgbm.so.1"), show) == "again");  // an update puts no library in
  EXPECT(words.find("libX11.so.6 libgbm.so.1") != std::string::npos && buttons == "Update Try again* Quit! ");
  // What can't be undone is never the one Enter gives.
  shown = true;
  sdlfe::state::Question risky;
  risky.id = "x", risky.choices = {{"yes", "Remove", "for good", true}, {"no", "Keep", "", false}}, risky.start_on = "yes", risky.back = "no";
  sdlfe::ask_plainly(risky, show);
  EXPECT(buttons == "Remove Keep*! " && words == "Remove: for good");
}

#if !defined(_WIN32)
// The launcher's log ends when it is told to, with every line in it, though a program started meanwhile still has its
// pipe: Chromium's processes on the Mac. It waited for them, and the launcher never ended.
TEST(window_log_ends_past_a_child) {
  const std::filesystem::path at = REKIT_TEST_TMP;
  double took = 0;
  {
    sdlfe::RunLog log;
    EXPECT(log.open(at.string(), "held"));
    std::printf("the first line\n");
    EXPECT(std::system("sleep 4 &") == 0);
    for (int i = 0; i < 3000; ++i) std::printf("line %d\n", i);
    std::fprintf(stderr, "the last words\n");
    const auto from = std::chrono::steady_clock::now();
    sdlfe::RunLog::hand_over();
    took = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
  }
  EXPECT(took < 2);
  std::ifstream in(at / "held.log");
  const std::string all((std::istreambuf_iterator<char>(in)), {});
  EXPECT(all.find("the first line\n") != std::string::npos && all.find("line 2999\n") != std::string::npos && all.find("the last words\n") != std::string::npos);
}
#endif
