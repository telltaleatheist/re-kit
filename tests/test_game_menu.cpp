// The in-game menu (game_menu.h) in a test host: a hidden window on SDL's dummy driver with a software renderer, which
// draws a "game" frame, hands its events to the menu and draws the menu's picture over the frame, as a game does.
// REKIT_MENU_SHOTS=<dir> saves each page drawn over the frame there (menu-*.bmp).
#include <SDL3/SDL.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "virtual_pad.h"
#include "rekit/controls.h"
#include "rekit/family.h"
#include "rekit/manifest.h"
#include "rekit/original.h"
#include "rekit/sdl/theme.h"
#include "rekit/sdl/child.h"
#include "rekit/sdl/configure.h"
#include "rekit/sdl/controls_input.h"
#include "rekit/sdl/game_menu.h"
#include "rekit/settings.h"
#include "rekit/status.h"
#include "virtual_pad.h"

namespace fs = std::filesystem;
using rekit::sdl::DisplaySetting;
using rekit::sdl::GameMenu;
using rekit::sdl::MenuEntry;
using rekit::sdl::MenuHooks;
using rekit::sdl::MenuImage;

namespace {

std::string tmp(const std::string& name) { return (fs::path(REKIT_TEST_TMP) / "game-menu" / name).string(); }

struct Env {  // SDL's copy of the environment (the kit reads it there), put back as it was after
  std::vector<std::pair<std::string, std::string>> was;
  std::vector<std::string> unset;
  void set(const char* name, const char* value) {
    if (const char* v = SDL_getenv(name)) was.push_back({name, v});
    else unset.push_back(name);
    if (value) SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, value, true);
    else SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), name);
  }
  ~Env() {
    for (const auto& [n, v] : was) SDL_SetEnvironmentVariable(SDL_GetEnvironment(), n.c_str(), v.c_str(), true);
    for (const std::string& n : unset) SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), n.c_str());
  }
};

// The game: its window and renderer, what reached it, its clock's pauses, what the menu asked of it.
struct Host {
  SDL_Window* win = nullptr;
  SDL_Renderer* ren = nullptr;
  SDL_Texture* tex = nullptr;
  uint64_t serial = 0, now = 0;
  int draws = 0, uploads = 0;
  std::vector<std::string> said;  // "pause", "resume", "pick", "restart", "open <url>", "copy <text>"
  std::vector<SDL_Event> got;     // the events the game was handed
  std::vector<std::string> log;
  Env splash;  // no start splash unless a check asks for one (game_menu_splash_*)
  Host() {
    splash.set("REKIT_SPLASH_SECONDS", "0");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_InitSubSystem(SDL_INIT_VIDEO);
    win = SDL_CreateWindow("game", 1280, 720, SDL_WINDOW_HIDDEN);
    ren = SDL_CreateRenderer(win, SDL_SOFTWARE_RENDERER);
  }
  ~Host() {
    if (tex) SDL_DestroyTexture(tex);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
  }
  MenuHooks hooks() {
    MenuHooks h;
    h.window = win;
    h.draw = [this](const MenuImage& im) {
      ++draws;
      if (!tex) {
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, im.w, im.h);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
      }
      if (im.serial != serial) SDL_UpdateTexture(tex, nullptr, im.pixels, im.pitch), serial = im.serial, ++uploads;
      SDL_RenderTexture(ren, tex, nullptr, nullptr);
    };
    h.deliver = [this](const SDL_Event& e) { got.push_back(e); };
    h.pause = [this] { said.push_back("pause"); };
    h.resume = [this] { said.push_back("resume"); };
    h.title = "Demo Game";
    h.version = "1.2.3";
    h.user_folder = tmp("user");
    h.log_file = tmp("user") + "/demo.log";
    h.files_in_use = tmp("user") + "/install";
    h.report_url = "https://github.com/example/demo/issues";
    h.install = rekit::InstallKind::kFolder;
    h.restart_for_setup = [this] { said.push_back("restart"); };
    h.log = [this](const std::string& l) { log.push_back(l); };
    h.open_url = [this](const std::string& u) { return said.push_back("open " + u), true; };
    h.copy_text = [this](const std::string& t) { return said.push_back("copy " + t), true; };
    h.now_ms = [this] { return now; };
    return h;
  }
  // The game's picture (a sky and a ground), then the menu over it.
  void game_and_menu(GameMenu& m) {
    SDL_SetRenderDrawColor(ren, 72, 82, 96, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawColor(ren, 107, 102, 86, 255);
    const SDL_FRect ground{0, 280, 1280, 440};
    SDL_RenderFillRect(ren, &ground);
    m.frame();
  }
  void frame(GameMenu& m) {
    game_and_menu(m);
    SDL_RenderPresent(ren);
  }
  SDL_Color pixel(int x, int y) {
    SDL_Color c{};
    if (SDL_Surface* s = SDL_RenderReadPixels(ren, nullptr)) {
      SDL_ReadSurfacePixel(s, x, y, &c.r, &c.g, &c.b, &c.a);
      SDL_DestroySurface(s);
    }
    return c;
  }
  void shot(GameMenu& m, const char* name) {
    const char* dir = SDL_getenv("REKIT_MENU_SHOTS");
    if (!dir || !*dir) return;
    game_and_menu(m);  // the frame read back before it is shown
    if (SDL_Surface* s = SDL_RenderReadPixels(ren, nullptr)) {
      SDL_SaveBMP(s, (fs::path(dir) / (std::string("menu-") + name + ".bmp")).string().c_str());
      SDL_DestroySurface(s);
    }
    SDL_RenderPresent(ren);
  }
  bool has(const std::string& s) const {
    for (const std::string& l : said)
      if (l == s) return true;
    return false;
  }
  bool logged(const std::string& s) const {
    for (const std::string& l : log)
      if (l.find(s) != std::string::npos) return true;
    return false;
  }
};

SDL_Event key(bool down, SDL_Keycode k, SDL_Scancode sc, SDL_Keymod mod) {
  SDL_Event e{};
  e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  e.key.type = static_cast<SDL_EventType>(e.type);
  e.key.key = k, e.key.scancode = sc, e.key.mod = mod, e.key.down = down;
  return e;
}
// The combination's second modifier on this system: Cmd on the Mac, Alt elsewhere.
#if defined(__APPLE__)
constexpr SDL_Keycode kMod2 = SDLK_LGUI;
constexpr SDL_Scancode kMod2Sc = SDL_SCANCODE_LGUI;
constexpr SDL_Keymod kMod2Bit = SDL_KMOD_LGUI;
#else
constexpr SDL_Keycode kMod2 = SDLK_LALT;
constexpr SDL_Scancode kMod2Sc = SDL_SCANCODE_LALT;
constexpr SDL_Keymod kMod2Bit = SDL_KMOD_LALT;
#endif
// The whole combination, down then up, through the menu.
void press_keys(GameMenu& m) {
  m.event(key(true, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT));
  m.event(key(true, kMod2, kMod2Sc, SDL_KMOD_LSHIFT | kMod2Bit));
  m.event(key(true, SDLK_F1, SDL_SCANCODE_F1, SDL_KMOD_LSHIFT | kMod2Bit));
  m.event(key(false, SDLK_F1, SDL_SCANCODE_F1, SDL_KMOD_LSHIFT | kMod2Bit));
  m.event(key(false, kMod2, kMod2Sc, SDL_KMOD_LSHIFT));
  m.event(key(false, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_NONE));
}
// Every key, mouse button and pad button that went down for the game went up for it too (repeats aside).
bool balanced(const std::vector<SDL_Event>& got) {
  std::map<std::pair<Uint32, int>, int> held;
  for (const SDL_Event& e : got) {
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) ++held[{0, e.key.scancode}];
    if (e.type == SDL_EVENT_KEY_UP) --held[{0, e.key.scancode}];
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) ++held[{1, e.button.button}];
    if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) --held[{1, e.button.button}];
  }
  for (const auto& [k, n] : held)
    if (n != 0) return false;
  return true;
}
bool has_key(const std::vector<SDL_Event>& got, Uint32 type, SDL_Scancode sc) {
  for (const SDL_Event& e : got)
    if (e.type == type && e.key.scancode == sc) return true;
  return false;
}
void tap(GameMenu& m, SDL_Keycode k, SDL_Scancode sc) {
  m.event(key(true, k, sc, SDL_KMOD_NONE));
  m.event(key(false, k, sc, SDL_KMOD_NONE));
}
void down(GameMenu& m, int n = 1) {
  for (int i = 0; i < n; ++i) tap(m, SDLK_DOWN, SDL_SCANCODE_DOWN);
}
void up(GameMenu& m) { tap(m, SDLK_UP, SDL_SCANCODE_UP); }
void enter(GameMenu& m) { tap(m, SDLK_RETURN, SDL_SCANCODE_RETURN); }
void right(GameMenu& m) { tap(m, SDLK_RIGHT, SDL_SCANCODE_RIGHT); }

}  // namespace

// The keys open it with the game paused: F1 never reaches the game; Shift and Alt (Cmd) do, at once, and go up for it as
// the menu opens, their real ups then the kit's. Esc closes it back to the game, and its key-up stays the kit's too.
TEST(game_menu_keys_open_it_and_never_reach_the_game) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  GameMenu m(host.hooks(), {});
  EXPECT(!m.event(key(true, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT)) && host.got.size() == 1);  // at once
  m.event(key(true, kMod2, kMod2Sc, SDL_KMOD_LSHIFT | kMod2Bit));
  EXPECT(m.event(key(true, SDLK_F1, SDL_SCANCODE_F1, SDL_KMOD_LSHIFT | kMod2Bit)));
  EXPECT(m.is_open() && host.said == std::vector<std::string>{"pause"});
  EXPECT(host.got.size() == 4 && host.got[2].type == SDL_EVENT_KEY_UP && host.got[3].type == SDL_EVENT_KEY_UP && balanced(host.got));
  m.event(key(false, SDLK_F1, SDL_SCANCODE_F1, SDL_KMOD_LSHIFT | kMod2Bit));
  m.event(key(false, kMod2, kMod2Sc, SDL_KMOD_LSHIFT));
  m.event(key(false, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_NONE));
  EXPECT(host.got.size() == 4 && !has_key(host.got, SDL_EVENT_KEY_DOWN, SDL_SCANCODE_F1));
  host.frame(m);
  EXPECT(host.draws == 1);
  tap(m, SDLK_A, SDL_SCANCODE_A);  // the open menu keeps the game's keys
  EXPECT(host.got.size() == 4);
  tap(m, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
  EXPECT(!m.is_open() && host.got.size() == 4 && host.said == (std::vector<std::string>{"pause", "resume"}));
  host.frame(m);
  EXPECT(host.draws == 1);  // nothing over the game now
  tap(m, SDLK_A, SDL_SCANCODE_A);
  EXPECT(host.got.size() == 6 && host.got[4].key.key == SDLK_A);
  // Opened again, the keys close it too, their ups the kit's; window events still reach the game meanwhile.
  host.got.clear();
  press_keys(m);
  SDL_Event moved{};
  moved.type = SDL_EVENT_WINDOW_MOVED;
  EXPECT(m.is_open() && host.got.size() == 4 && !m.event(moved) && host.got.size() == 5);
  press_keys(m);
  EXPECT(!m.is_open() && host.got.size() == 5 && balanced(host.got) && host.said.back() == "resume");
}

// A Shift or Alt (Cmd) alone is the game's at once, its repeats too. A key and a mouse button the game holds as the
// menu opens go up for it then; their repeats and real ups after are the kit's. A modifier's repeat while the menu is
// open, and after it closes, never reaches the game.
TEST(game_menu_a_lone_modifier_reaches_the_game_at_once) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  GameMenu m(host.hooks(), {});
  SDL_Event rep = key(true, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT);
  EXPECT(!m.event(rep) && host.got.size() == 1);
  rep.key.repeat = true;
  EXPECT(!m.event(rep) && host.got.size() == 2 && host.got[1].key.repeat);
  m.event(key(false, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_NONE));
  EXPECT(host.got.size() == 3 && balanced(host.got));
  // W and the left button held as the game's button opens the menu.
  host.got.clear();
  m.event(key(true, SDLK_W, SDL_SCANCODE_W, SDL_KMOD_NONE));
  SDL_Event click{};
  click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  click.button.type = SDL_EVENT_MOUSE_BUTTON_DOWN, click.button.button = SDL_BUTTON_LEFT, click.button.down = true;
  m.event(click);
  m.show();
  EXPECT(host.got.size() == 4 && balanced(host.got));
  m.hide();
  SDL_Event w = key(true, SDLK_W, SDL_SCANCODE_W, SDL_KMOD_NONE);
  w.key.repeat = true;
  EXPECT(m.event(w));
  EXPECT(m.event(key(false, SDLK_W, SDL_SCANCODE_W, SDL_KMOD_NONE)));
  click.type = SDL_EVENT_MOUSE_BUTTON_UP, click.button.type = SDL_EVENT_MOUSE_BUTTON_UP, click.button.down = false;
  EXPECT(m.event(click) && host.got.size() == 4);
  // A modifier held through the keys: its repeats while open and after closing stay the kit's.
  host.got.clear();
  m.event(key(true, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_LSHIFT));
  m.event(key(true, kMod2, kMod2Sc, SDL_KMOD_LSHIFT | kMod2Bit));
  m.event(key(true, SDLK_F1, SDL_SCANCODE_F1, SDL_KMOD_LSHIFT | kMod2Bit));
  EXPECT(m.is_open() && m.event(rep) && host.got.size() == 4);
  tap(m, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
  EXPECT(!m.is_open() && m.event(rep) && host.got.size() == 4);
  m.event(key(false, SDLK_F1, SDL_SCANCODE_F1, SDL_KMOD_LSHIFT | kMod2Bit));
  m.event(key(false, kMod2, kMod2Sc, SDL_KMOD_LSHIFT));
  m.event(key(false, SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, SDL_KMOD_NONE));
  EXPECT(host.got.size() == 4 && balanced(host.got));
  // Then the keys are the game's again.
  rep.key.repeat = false;
  EXPECT(!m.event(rep) && host.got.size() == 5);
}

// RE_KIT_TEST=1: no keys (F1 with them is the game's), no hint, no count kept; the game's own button still opens it.
TEST(game_menu_keys_off_under_test_mode) {
  Env env;
  env.set("RE_KIT_TEST", "1"), env.set("RE_LAUNCHER", nullptr);
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  Host host;
  GameMenu m(host.hooks(), {});
  press_keys(m);
  EXPECT(!m.is_open() && host.got.size() == 6);
  host.frame(m);
  EXPECT(host.draws == 0 && !fs::exists(tmp("user") + "/setup-hint.txt") && host.logged("keys off"));
  m.show();
  EXPECT(m.is_open());
}

// The hint: at every start, for 10 seconds, the launcher's starts too (2026-11-29: it showed on the first three starts
// only, and never from the launcher). Nothing is counted: the earlier count's setup-hint.txt goes, once.
// The code-page line (rekit/code_page.h): logged once at the menu's making when the code page is not UTF-8, never
// when it is (REKIT_CODE_PAGE stands in for the system's).
TEST(game_menu_says_a_code_page_that_is_not_utf8) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr), env.set("RE_UPDATE_AVAILABLE", nullptr);
  Host host;
  for (const char* cp : {"1252", "65001"}) {
    env.set("REKIT_CODE_PAGE", cp);
    host.log.clear();
    GameMenu m(host.hooks(), {});
    const bool said = host.logged("Windows is not using UTF-8 for this program (code page 1252;");
    EXPECT(said == (std::string(cp) == "1252"));
    EXPECT(!host.logged("code page 65001"));
  }
  env.set("REKIT_CODE_PAGE", nullptr);
}

// The game's start note (MenuHooks::start_note): in the corner first, for the hint's time, then the SETUP hint; logged
// once; with no note the hint alone, as before; under RE_KIT_TEST logged and not shown.
TEST(game_menu_start_note_before_the_hint) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr), env.set("RE_UPDATE_AVAILABLE", nullptr);
  Host host;
  const std::string words = "The earlier Demo folder C:/Old/Demo was cleared; these files in it are yours and stayed: GAME1.SAV, "
                            "mods/, a much longer list of names that wraps over more than one line of the corner's box.";
  {
    host.now = 1000, host.log.clear(), host.draws = 0;
    MenuHooks h = host.hooks();
    h.start_note = words;
    GameMenu m(std::move(h), {});
    host.frame(m);
    EXPECT(!host.logged("menu: the corner: the SETUP hint") && host.draws == 1);
    host.now = 5000, host.frame(m);  // faded in
    host.shot(m, "start-note");
    EXPECT(host.logged("menu: the start note: " + words) && host.logged("menu: the corner: the start note"));
    host.now = 10999, host.frame(m);
    EXPECT(!host.logged("menu: the corner: the SETUP hint"));
    host.now = 11000, host.frame(m);  // the note's time done: the hint, for its own
    EXPECT(host.logged("menu: the corner: the SETUP hint"));
    host.now = 11001, host.frame(m);
    host.now = 20999, host.frame(m);
    const int during = host.draws;
    host.now = 21001, host.frame(m), host.frame(m);
    EXPECT(during >= 3 && host.draws == during);  // nothing after the hint
    int notes = 0;
    for (const std::string& l : host.log) notes += l.find("the corner: the start note") != std::string::npos;
    EXPECT(notes == 1);
  }
  {
    host.now = 1000, host.log.clear();
    GameMenu m(host.hooks(), {});
    host.frame(m);
    EXPECT(host.logged("menu: the corner: the SETUP hint") && !host.logged("start note"));
  }
  env.set("RE_KIT_TEST", "1");
  {
    host.now = 1000, host.log.clear(), host.draws = 0;
    MenuHooks h = host.hooks();
    h.start_note = words;
    GameMenu m(std::move(h), {});
    host.frame(m);
    EXPECT(host.logged("menu: the start note: ") && !host.logged("the corner:") && host.draws == 0);
  }
}

TEST(game_menu_hint_at_every_start) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr), env.set("RE_UPDATE_AVAILABLE", nullptr);
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  fs::create_directories(tmp("user"), ec);
  std::ofstream(tmp("user") + "/setup-hint.txt") << "3\n";  // an earlier kit's count, at its end
  Host host;
  for (int start = 1; start <= 12; ++start) {
    if (start == 7) env.set("RE_LAUNCHER", "2.3.1");  // the launcher's starts show it too
    host.now = 1000, host.log.clear();
    GameMenu m(host.hooks(), {});
    if (start == 1) host.shot(m, "hint");
    host.draws = 0;
    host.frame(m);
    host.now = 10999, host.frame(m);
    const int shown = host.draws;
    host.now = 11000, host.frame(m);
    EXPECT(shown == 2 && host.draws == shown && host.logged("the hint shows"));
    EXPECT(host.logged("setup-hint.txt") == (start == 1));
    EXPECT(!fs::exists(tmp("user") + "/setup-hint.txt"));
  }
  fs::remove_all(tmp("user"), ec);
}

// hint_starts 0 in the settings: no hint at any start (any other value: every start).
TEST(game_menu_hint_starts_zero_is_never) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr), env.set("RE_UPDATE_AVAILABLE", nullptr);
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  const fs::path prog = fs::path(tmp("prog-hint-off"));
  fs::create_directories(prog, ec);
  Host host;
  for (const char* value : {"0", "1", "20"}) {
    std::ofstream(prog / "setup-kit-settings.json") << "{\"hint_starts\": " << value << "}";
    rekit::reset_kit_settings();
    for (int start = 0; start < 3; ++start) {
      host.now = 1000, host.draws = 0;
      MenuHooks h = host.hooks();
      h.program_dir = prog.string();
      GameMenu m(std::move(h), {});
      host.frame(m);
      EXPECT(host.draws == (std::string(value) == "0" ? 0 : 1));
    }
  }
  rekit::reset_kit_settings();
  fs::remove_all(tmp("user"), ec), fs::remove_all(prog, ec);
}

// The game's own entry: shown after the kit's sections; picking it closes the menu, resumes the game, then calls it.
TEST(game_menu_game_entry_shows_picks_and_resumes) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  MenuHooks h = host.hooks();
  h.entries.push_back(MenuEntry{"Upgrades", [&host] { host.said.push_back("pick"); }});
  GameMenu m(std::move(h), {});
  press_keys(m);
  down(m, 6);  // GAME FILES, UPDATES, REPORT A PROBLEM, CHECK MY FILES, RESET SETTINGS, OPEN MY DATA FOLDER, the entry
  host.shot(m, "entry");
  enter(m);
  EXPECT(!m.is_open() && host.said == (std::vector<std::string>{"pause", "resume", "pick"}));
  EXPECT(host.logged("menu: the game's UPGRADES"));
  // Without entries the sections' ring goes on to RETURN TO GAME.
  Host bare;
  GameMenu b(bare.hooks(), {});
  b.show();
  down(b, 6);
  enter(b);
  EXPECT(!b.is_open() && bare.said == (std::vector<std::string>{"pause", "resume"}));
}

// DISPLAY: the game's settings after GAME FILES, each a row of its choices; a pick goes to the game, which says what
// it did. No settings: no DISPLAY (the sections' ring is as before).
TEST(game_menu_display_page_picks_the_games_choices) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  MenuHooks h = host.hooks();
  int shape = 0, window = 0;
  h.display.push_back(DisplaySetting{"Screen shape", {"Fit my screen", "Original 4:3"}, [&shape] { return shape; },
                                     [&](int c) { return host.said.push_back("shape " + std::to_string(c)), shape = c, std::string("Saved."); }});
  h.display.push_back(DisplaySetting{"Window", {"Window", "Fullscreen"}, [&window] { return window; },
                                     [&](int c) { return host.said.push_back("window " + std::to_string(c)), window = c, std::string(); }});
  h.entries.push_back(MenuEntry{"Upgrades", [&host] { host.said.push_back("pick"); }});
  GameMenu m(std::move(h), {});
  m.show();
  down(m), right(m);  // DISPLAY, its first choice: FIT MY SCREEN
  host.shot(m, "display");
  down(m), enter(m);  // ORIGINAL 4:3
  EXPECT(shape == 1 && host.has("shape 1") && host.logged("menu: DISPLAY: SCREEN SHAPE ORIGINAL 4:3"));
  down(m, 2), enter(m);  // FULLSCREEN
  EXPECT(window == 1 && host.has("window 1") && m.is_open());
  host.shot(m, "display-picked");
  // The column: GAME FILES, DISPLAY, the kit's five, then the entry.
  tap(m, SDLK_LEFT, SDL_SCANCODE_LEFT), up(m), down(m, 7), enter(m);
  EXPECT(!m.is_open() && host.has("pick"));
  // No settings: DISPLAY is not there, and six downs reach the entry as before.
  Host bare;
  MenuHooks b = bare.hooks();
  b.entries.push_back(MenuEntry{"Upgrades", [&bare] { bare.said.push_back("pick"); }});
  GameMenu n(std::move(b), {});
  n.show();
  down(n, 6), enter(n);
  EXPECT(!n.is_open() && bare.has("pick"));
}

// Five settings, the most DISPLAY takes (BT-313): the last row's choices end above the line said at the panel's foot, which
// ends at the panel's edge, 650 of the design's 720.
TEST(game_menu_display_page_holds_five) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  MenuHooks h = host.hooks();
  int at[5] = {};
  for (int i = 0; i < 5; ++i)
    h.display.push_back(DisplaySetting{"Setting " + std::to_string(i + 1), {"One", "Two"}, [&at, i] { return at[i]; },
                                       [&at, i](int c) { return at[i] = c, std::string("Takes effect at the next start."); }});
  GameMenu m(std::move(h), {});
  m.show();
  down(m), right(m);
  for (int i = 0; i < 9; ++i) down(m);
  enter(m);  // the fifth's second choice, said at the foot
  EXPECT(at[4] == 1 && at[3] == 0);
  host.shot(m, "display-five");
  // Under the last choices and over the foot's line: the panel's own plain color, from edge to edge of the page.
  host.game_and_menu(m);
  const SDL_Color plain = host.pixel(1080, 400);
  int ys = 0;
  for (int y = 560; y < 640; ++y) {
    bool same = true;
    for (int x = 440; x < 1070 && same; x += 3) {
      const SDL_Color c = host.pixel(x, y);
      same = c.r == plain.r && c.g == plain.g && c.b == plain.b;
    }
    if (same) ++ys;
  }
  EXPECT(ys >= 4);
  for (int x = 440; x < 1070; x += 2) {  // nothing of the page on the panel's lower edge
    const SDL_Color c = host.pixel(x, 647);
    EXPECT(c.r == plain.r && c.g == plain.g && c.b == plain.b);
  }
}

// UPDATES and CHECK MY FILES left out (BT-310): the column is GAME FILES, REPORT A PROBLEM, RESET SETTINGS, GAME DATA, then
// the entry. A game with an update source keeps UPDATES.
TEST(game_menu_leaves_pages_out) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  auto run = [](bool updates, bool check, bool source, int downs) {
    Host host;
    MenuHooks h = host.hooks();
    h.no_updates_page = updates, h.no_check_page = check;
    if (source) h.update.recipe.repo = "example/demo";
    h.entries.push_back(MenuEntry{"Upgrades", [&host] { host.said.push_back("pick"); }});
    GameMenu m(std::move(h), {});
    m.show();
    if (updates && check && !source) host.shot(m, "pages-left-out");
    down(m, downs), enter(m);
    return !m.is_open() && host.has("pick");
  };
  EXPECT(run(true, true, false, 4));
  EXPECT(run(true, false, false, 5) && run(false, true, false, 5));
  EXPECT(run(true, true, true, 5));
  EXPECT(run(false, false, false, 6));
  // REPORT A PROBLEM and RESET SETTINGS (BT-314): each alone, then all four, which leaves GAME FILES and the data folder.
  for (int i = 0; i < 3; ++i) {
    Host host;
    MenuHooks h = host.hooks();
    h.no_report_page = i != 1, h.no_reset_page = i != 0, h.no_updates_page = h.no_check_page = i == 2;
    h.entries.push_back(MenuEntry{"Upgrades", [&host] { host.said.push_back("pick"); }});
    GameMenu m(std::move(h), {});
    m.show();
    if (i == 2) host.shot(m, "four-left-out");
    down(m, i == 2 ? 2 : 5), enter(m);
    EXPECT(!m.is_open() && host.has("pick"));
  }
}

// REPORT A PROBLEM: the log's folder opened (a file:// address, escaped), its path copied, the report page opened (a
// catalog's address in place of the game's built-in one; anything not https:// ignored).
TEST(game_menu_report_page_opens_and_copies) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  MenuHooks h = host.hooks();
  h.log_file = tmp("user") + "/my logs/demo.log";
  GameMenu m(std::move(h), {});
  m.show();
  down(m, 2);
  host.shot(m, "report");
  right(m), enter(m);
  EXPECT(host.said.size() == 2 && host.said[1].rfind("open file://", 0) == 0 &&
         host.said[1].find("game-menu/user/my%20logs") != std::string::npos);
  down(m), enter(m);
  EXPECT(host.has("copy " + tmp("user") + "/my logs/demo.log"));
  down(m), enter(m);
  EXPECT(host.has("open https://github.com/example/demo/issues"));
  m.set_report_url("http://example.org/plain");
  enter(m);
  EXPECT(host.said.back() == "open https://github.com/example/demo/issues");
  m.set_report_url("https://example.org/report");
  enter(m);
  EXPECT(host.said.back() == "open https://example.org/report" && m.is_open());
}

// GAME FILES' CHANGE asks first; KEEP PLAYING goes back; CLOSE AND CHANGE closes the menu and the game's hook restarts it.
TEST(game_menu_change_asks_then_restarts) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  GameMenu m(host.hooks(), {});
  m.show();
  host.shot(m, "files");
  right(m), enter(m);  // CHANGE: the question, KEEP PLAYING lit
  host.shot(m, "files-change");
  enter(m);
  EXPECT(m.is_open() && !host.has("restart"));
  enter(m);      // CHANGE again
  up(m), enter(m);  // CLOSE AND CHANGE
  EXPECT(!m.is_open() && host.said == (std::vector<std::string>{"pause", "resume", "restart"}));
  // A game with no restart hook offers no CHANGE.
  Host bare;
  MenuHooks h = bare.hooks();
  h.restart_for_setup = nullptr;
  GameMenu b(std::move(h), {});
  b.show();
  right(b), enter(b);
  EXPECT(b.is_open() && bare.said == std::vector<std::string>{"pause"});
}

// OPEN MY DATA FOLDER and the mouse: a click on a section shows its page; its buttons answer the keys.
TEST(game_menu_data_folder_and_the_mouse) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  GameMenu m(host.hooks(), {});
  m.show();
  SDL_Event click{};
  click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
  click.button.button = SDL_BUTTON_LEFT, click.button.x = 260, click.button.y = 70 + 86 + 46 * 5 + 20;  // its row
  EXPECT(m.event(click));
  host.shot(m, "data");
  enter(m);  // OPEN THE FOLDER, lit by the click
  EXPECT(host.said.size() == 2 && host.said[1].rfind("open file://", 0) == 0);
  down(m), enter(m);
  EXPECT(host.has("copy " + tmp("user")));
  tap(m, SDLK_LEFT, SDL_SCANCODE_LEFT);
  up(m), up(m), up(m), up(m);  // UPDATES: an empty page for now (step 3)
  host.shot(m, "updates");
  EXPECT(m.is_open());
}

// The sounds: a click on any section plays the click alone (its page lighting its first button plays no hover,
// which once cut the click off on every section but UPDATES); a move with the keys plays the hover.
TEST(game_menu_section_click_is_not_cut_by_a_hover) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  std::vector<std::string> sounds;
  MenuHooks h = host.hooks();
  h.play_sound = [&](bool hover) { sounds.push_back(hover ? "hover" : "click"); };
  GameMenu m(std::move(h), {});
  m.show();
  host.frame(m);
  int clean = 0;
  for (int row = 0; row < 6; ++row) {
    sounds.clear();
    SDL_Event click{};
    click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.button = SDL_BUTTON_LEFT, click.button.x = 260, click.button.y = 70 + 86 + 46 * row + 20;
    m.event(click);
    host.frame(m);
    std::string got;
    for (const std::string& s : sounds) got += s + " ";
    std::printf("  section %d: %s\n", row, got.c_str());
    if (sounds == std::vector<std::string>{"click"}) ++clean;
  }
  sounds.clear();
  tap(m, SDLK_LEFT, SDL_SCANCODE_LEFT);
  up(m);
  const bool moved = sounds == std::vector<std::string>{"hover", "hover"} || sounds == std::vector<std::string>{"hover"};
  sounds.clear();
  enter(m);
  std::printf("  keys: a move %s, a section's Enter %zu sound(s)\n", moved ? "hovers" : "is silent", sounds.size());
  EXPECT(clean == 6 && moved && sounds == std::vector<std::string>{"click"});
}

// The picture: the scrim over the game, the panel, sent again only when it changes.
TEST(game_menu_draws_over_the_game) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  rekit::sdl::Theme theme;
  theme.panel = {0, 90, 90, 255}, theme.accent = {85, 255, 255, 255};  // a game's own colours: not used (one look)
  GameMenu m(host.hooks(), theme);
  theme = rekit::sdl::Theme{};
  m.show();
  host.frame(m);
  host.frame(m);
  EXPECT(host.draws == 2 && host.uploads == 1);
  // The frame read back before it is shown: the game dimmed outside the panel, the panel's colour inside it.
  host.game_and_menu(m);
  const SDL_Color out = host.pixel(40, 40), in = host.pixel(900, 600);
  EXPECT(out.r < 72 / 2 && out.r > 5 && out.b < 96 / 2);
  EXPECT(in.r == theme.panel.r && in.g == theme.panel.g && in.b == theme.panel.b);
  SDL_RenderPresent(host.ren);
  down(m);
  host.frame(m);
  EXPECT(host.uploads == 2);
}

// BT-85: the family's theme file. BattleTech's (assets/battletech-theme.json, built in) is the look the kit had before,
// colour for colour; a made-up family's file draws the menu in its colours; a file with a wrong colour is refused.
namespace {
bool same(const SDL_Color& a, const SDL_Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }
}  // namespace

TEST(theme_battletech_file_is_the_look_before) {
  const rekit::sdl::Theme t = rekit::sdl::family_theme(), was;
  EXPECT(&rekit::family() == &rekit::kBattleTechFamily && rekit::kBattleTechFamily.theme == nullptr);
  const std::pair<const char*, std::pair<SDL_Color, SDL_Color>> all[] = {
      {"bg", {t.bg, was.bg}}, {"band", {t.band_colour, was.band_colour}}, {"rule", {t.rule, was.rule}},
      {"panel", {t.panel, was.panel}}, {"text", {t.text, was.text}}, {"dim", {t.dim, was.dim}},
      {"accent", {t.accent, was.accent}}, {"plate", {t.plate_colour, was.plate_colour}},
      {"plate_off", {t.plate_off, was.plate_off}}, {"plate_edge", {t.plate_edge, was.plate_edge}},
      {"plate_text", {t.plate_text, was.plate_text}}, {"on_accent", {t.on_accent, was.on_accent}},
      {"good", {t.good, was.good}}, {"bad", {t.bad, was.bad}}, {"ready", {t.ready, was.ready}},
      {"scrim", {t.scrim, was.scrim}}, {"nav_on", {t.nav_on, was.nav_on}}, {"well", {t.well, was.well}}};
  int differ = 0;
  for (const auto& [name, c] : all)
    if (!same(c.first, c.second)) ++differ, std::printf("  %s differs\n", name);
  EXPECT(differ == 0);
  EXPECT(t.font.empty() && t.font_body.empty() && t.click_wav.empty() && t.hover_wav.empty());  // the built-in ones
  EXPECT(same(rekit::sdl::Theme{}.rule, SDL_Color{0x3c, 0x45, 0x52, 255}) && same(was.accent, SDL_Color{0xf2, 0xa5, 0x1f, 255}));
}

TEST(theme_file_a_made_up_family_draws_in_its_colours) {
  static constexpr rekit::Family kOther{"Other Works", nullptr, "other-root.txt", "Other launcher", "C:/Games/Other",
                                        R"({"theme": 1, "colours": {"panel": "#123456", "accent": "#00ff80", "scrim": "#00000000"},
                                           "font": "/nowhere/other.ttf"})"};
  rekit::sdl::Theme t;
  std::string why;
  EXPECT(!rekit::sdl::theme_from_json(R"({"theme": 1, "colours": {"panel": "#12345"}})", &t, true, &why) &&
         why.find("panel") != std::string::npos);
  EXPECT(!rekit::sdl::theme_from_json(R"({"colours": {}})", &t, true, &why) && why == "not a theme file");
  struct Back {
    ~Back() { rekit::use_family(rekit::kBattleTechFamily); }
  } back;
  rekit::use_family(kOther);
  t = rekit::sdl::family_theme();
  EXPECT(same(t.panel, SDL_Color{0x12, 0x34, 0x56, 255}) && same(t.accent, SDL_Color{0, 255, 0x80, 255}));
  EXPECT(same(t.rule, rekit::sdl::Theme{}.rule) && t.font == "/nowhere/other.ttf");  // the rest as before
  EXPECT(!rekit::sdl::theme_font(t, false).empty());  // a font that won't read: the built-in one
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  rekit::sdl::Theme game;
  game.panel = {0, 90, 90, 255};  // the game's own: still not used
  GameMenu m(host.hooks(), game);
  m.show();
  host.game_and_menu(m);
  const SDL_Color in = host.pixel(900, 600), out = host.pixel(40, 40);
  std::printf("  panel %d,%d,%d; outside %d,%d,%d\n", in.r, in.g, in.b, out.r, out.g, out.b);
  EXPECT(in.r == 0x12 && in.g == 0x34 && in.b == 0x56);
  EXPECT(out.r == 72 && out.g == 82 && out.b == 96);  // its scrim clear: the game undimmed
  SDL_RenderPresent(host.ren);
}

TEST(catalog_report_reads_the_entrys_page) {
  const std::string cat = R"({"games": [{"key": "demo", "report": "https://example.org/demo/issues"},)"
                          R"({"key": "plain", "report": "http://example.org/x"}, {"key": "none"}]})";
  EXPECT(rekit::catalog_report(cat, "demo") == "https://example.org/demo/issues");
  EXPECT(rekit::catalog_report(cat, "plain").empty() && rekit::catalog_report(cat, "none").empty());
  EXPECT(rekit::catalog_report(cat, "other").empty() && rekit::catalog_report("not json", "demo").empty());
}

namespace {
void put(const std::string& path, const std::string& bytes) {
  fs::create_directories(fs::path(path).parent_path());
  std::ofstream(path, std::ios::binary) << bytes;
}
std::string read(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
// Frames until the check is done (it runs on a thread), at most a few seconds.
void until_checked(Host& host, GameMenu& m) {
  for (int i = 0; i < 500 && !host.logged("menu: check: The game files"); ++i) host.now += 50, host.frame(m), SDL_Delay(5);
}
}  // namespace

// CHECK MY FILES: the program's files and the game files against their records, on a thread; the result in words
// and in the log; a changed or missing file named; no record said as such.
TEST(game_menu_check_my_files) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  std::error_code ec;
  fs::remove_all(tmp("check"), ec);
  const std::string program = tmp("check/program"), files = tmp("check/install");
  put(program + "/demo", "program"), put(program + "/data/ui.pak", "ui");
  put(files + "/demo.dat", "DEMO"), put(files + "/maps/one.map", "map");
  std::string why;
  EXPECT(rekit::write_manifest(program, {}, nullptr, &why) && rekit::write_manifest(files, {}, nullptr, &why));
  Host host;
  MenuHooks h = host.hooks();
  h.program_dir = program, h.files_in_use = files;
  GameMenu m(std::move(h), {});
  m.show();
  down(m, 3), right(m), enter(m);  // CHECK NOW
  until_checked(host, m);
  EXPECT(host.logged("menu: check: The program: 2 as installed, 0 changed, 0 missing") &&
         host.logged("menu: check: The game files: 2 as installed, 0 changed, 0 missing"));
  // A file changed and one gone, then CHECK AGAIN.
  put(files + "/demo.dat", "XXXX");
  fs::remove(files + "/maps/one.map");
  host.log.clear();
  enter(m);
  until_checked(host, m);
  EXPECT(host.logged("menu: check: The game files: 0 as installed, 1 changed, 1 missing") &&
         host.logged("menu: check: changed: demo.dat") && host.logged("menu: check: missing: maps/one.map"));
  host.shot(m, "check");
  // No record for the program: said, not counted as damage.
  fs::remove(program + "/" + rekit::kFilesManifest);
  host.log.clear();
  enter(m);
  until_checked(host, m);
  EXPECT(host.logged("menu: check: The program: no record"));
  // Closing the menu stops a check under way.
  enter(m);
  tap(m, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
  EXPECT(!m.is_open());
}

// RESET SETTINGS asks first; KEEP THEM changes nothing; RESET copies the settings to Backups, then the game resets
// them. A copy that fails resets nothing. No game hook: no button.
TEST(game_menu_reset_settings_asks_and_backs_up) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  put(tmp("user") + "/settings.cfg", "volume=3\n");
  Host host;
  MenuHooks h = host.hooks();
  h.settings = {tmp("user") + "/settings.cfg"};
  h.reset_settings = [&host] {
    put(tmp("user") + "/settings.cfg", "volume=8\n");
    host.said.push_back("reset");
    return true;
  };
  GameMenu m(std::move(h), {});
  m.show();
  down(m, 4), right(m), enter(m);  // RESET SETTINGS: the question, KEEP THEM lit
  host.shot(m, "reset-ask");
  enter(m);
  EXPECT(!host.has("reset") && !fs::exists(tmp("user") + "/Backups"));
  enter(m), up(m), enter(m);  // RESET
  EXPECT(host.has("reset") && read(tmp("user") + "/settings.cfg") == "volume=8\n");
  std::string copy;
  for (const auto& e : fs::directory_iterator(tmp("user") + "/Backups", ec))
    if (e.path().filename().string().find(" settings") != std::string::npos) copy = read((e.path() / "settings.cfg").string());
  EXPECT(copy == "volume=3\n" && host.logged("menu: reset: done"));
  host.shot(m, "reset-done");
  // The copy cannot be made (a file where Backups goes): nothing reset.
  fs::remove_all(tmp("user") + "/Backups", ec);
  put(tmp("user") + "/Backups", "in the way");
  host.said.clear();
  enter(m), up(m), enter(m);
  EXPECT(!host.has("reset") && host.logged("menu: reset: no copy, nothing reset"));
  fs::remove(tmp("user") + "/Backups", ec);
  // No hook: no RESET SETTINGS button.
  Host bare;
  MenuHooks b = bare.hooks();
  GameMenu n(std::move(b), {});
  n.show();
  down(n, 4), right(n), enter(n);
  EXPECT(n.is_open() && bare.said == std::vector<std::string>{"pause"});
}

// What RESET SETTINGS leaves alone is named in the family's words (BT-220): BattleTech's as they were, another's its own,
// "saves" when it names none; and the page draws them.
TEST(game_menu_reset_names_what_the_family_keeps) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  static constexpr rekit::Family kPlain{"Other Works", nullptr, "other-root.txt", "Other launcher", "C:/Games/Other"};
  static constexpr rekit::Family kOwn{"Other Works", nullptr, "other-root.txt", "Other launcher", "C:/Games/Other", nullptr, "save slots"};
  struct Back {
    ~Back() { rekit::use_family(rekit::kBattleTechFamily); }
  } back;
  const auto page = [](const rekit::Family& f) {  // its words, and a sum of the page's pixels
    rekit::use_family(f);
    Host host;
    MenuHooks h = host.hooks();
    h.reset_settings = [] { return true; };
    GameMenu m(std::move(h), {});
    m.show();
    down(m, 4);
    host.game_and_menu(m);
    uint64_t sum = 1469598103934665603ull;
    if (SDL_Surface* s = SDL_RenderReadPixels(host.ren, nullptr)) {
      for (int y = 0; y < s->h; ++y)
        for (int x = 0; x < s->pitch; ++x) sum = (sum ^ static_cast<const uint8_t*>(s->pixels)[y * s->pitch + x]) * 1099511628211ull;
      SDL_DestroySurface(s);
    }
    SDL_RenderPresent(host.ren);
    return std::pair<std::string, uint64_t>{GameMenu::reset_words(), sum};
  };
  const auto battletech = page(rekit::kBattleTechFamily), plain = page(kPlain), own = page(kOwn), again = page(rekit::kBattleTechFamily);
  EXPECT(battletech.first == "Puts every setting back to its default: controls, video, sound and the game's options. Your saves and pilots stay as "
                             "they are. A copy of the settings is kept first, in Backups in your data folder.");
  EXPECT(plain.first.find("Your saves stay as they are.") != std::string::npos && own.first.find("Your save slots stay as they are.") != std::string::npos);
  EXPECT(battletech.second == again.second && battletech.second != plain.second && plain.second != own.second);
}

// Game files with no record (a player's own copy, or installed before records): the game's own check says what it finds;
// when it finds nothing, the record is kept in the user folder, nothing in the files' own folder (BT-216), and the next
// check uses it. Its files the game rewrites are never reported.
TEST(game_menu_check_without_a_record_asks_the_game) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  std::error_code ec;
  fs::remove_all(tmp("old"), ec), fs::remove_all(tmp("user") + "/checked files", ec);
  const std::string files = tmp("old/The player's game"), other = tmp("old/other");
  put(files + "/demo.dat", "DEMO"), put(files + "/SCORES.DAT", "1"), put(other + "/demo.dat", "OTHER");
  const auto names = [&ec](const std::string& d) {
    std::set<std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(d, ec)) out.insert(e.path().lexically_relative(d).generic_string());
    return out;
  };
  const std::set<std::string> was = names(files);
  Host host;
  std::vector<std::string> found = {"demo.dat is not the 1.2 one"};
  int asked = 0;
  MenuHooks h = host.hooks();
  h.files_in_use = files, h.rewritten = {{"scores.dat", ""}};
  h.check_game_files = [&found, &asked] { return ++asked, found; };
  GameMenu m(std::move(h), {});
  m.show();
  down(m, 3), right(m), enter(m);
  until_checked(host, m);
  EXPECT(asked == 1 && host.logged("menu: check: The game files: the game's own check, problems: 1") &&
         host.logged("menu: check: demo.dat is not the 1.2 one") && !fs::exists(tmp("user") + "/checked files"));
  host.shot(m, "check-own");
  const auto check = [&] {
    host.log.clear();
    enter(m);
    until_checked(host, m);
  };
  found.clear(), check();
  EXPECT(asked == 2 && host.logged("menu: check: The game files: the game's own check, problems: 0, record written"));
  EXPECT(names(files) == was && names(tmp("user") + "/checked files").size() == 1);
  // From now on the record: the hook is not asked; the score table the game rewrites is not damage.
  put(files + "/SCORES.DAT", "99"), check();
  EXPECT(asked == 2 && host.logged("menu: check: The game files: 1 as installed, 0 changed, 0 missing"));
  put(files + "/demo.dat", "XXXX"), check();
  EXPECT(asked == 2 && host.logged("menu: check: changed: demo.dat") && names(files) == was);
  // The record is that folder's, however it is spelled, and no other's.
  EXPECT(rekit::check_files(files + "/", {}, nullptr, {}, tmp("user")).has_manifest && !rekit::check_files(files, {}, nullptr).has_manifest &&
         !rekit::check_files(other, {}, nullptr, {}, tmp("user")).has_manifest);
  // A list an earlier version wrote into the folder: read before the user folder's, and left there.
  std::string why;
  EXPECT(rekit::write_manifest(files, {}, nullptr, &why));
  put(files + "/" + rekit::kListMadeLater, "made later\n");
  const std::set<std::string> with_list = names(files);
  check();
  EXPECT(asked == 2 && host.logged("menu: check: The game files: 1 as installed, 0 changed, 0 missing") && names(files) == with_list &&
         rekit::list_made_later(files));
}

// A game that runs on under the menu (a network game; hooks.runs_on): the header says THE GAME IS NOT PAUSED while
// the hook says so, asked at each frame, and THE GAME IS PAUSED again when it stops (the longer line: more of the accent).
TEST(game_menu_header_says_when_the_game_runs_on) {
  Env env;
  env.set("RE_KIT_TEST", "1");
  Host host;
  MenuHooks h = host.hooks();
  bool runs = false;
  int asked = 0;
  h.runs_on = [&] { return ++asked, runs; };
  GameMenu m(std::move(h), {});
  m.show();
  auto accent = [&] {
    host.game_and_menu(m);
    int n = 0;
    if (SDL_Surface* s = SDL_RenderReadPixels(host.ren, nullptr)) {
      for (int y = 0; y < s->h; y += 1)
        for (int x = 0; x < s->w; x += 1) {
          Uint8 r, g, b, a;
          SDL_ReadSurfacePixel(s, x, y, &r, &g, &b, &a);
          if (std::abs(r - 242) < 30 && std::abs(g - 165) < 30 && b < 80) ++n;
        }
      SDL_DestroySurface(s);
    }
    SDL_RenderPresent(host.ren);
    return n;
  };
  const int paused = accent();
  runs = true;
  host.now += 1000;
  const int on = accent();
  host.shot(m, "runs-on");
  runs = false;
  host.now += 1000;
  const int back = accent();
  std::printf("  accent pixels: paused %d, running on %d, paused again %d; asked %d\n", paused, on, back, asked);
  EXPECT(asked >= 3 && on > paused + 30 && back == paused);
}

// Under RE_KIT_TEST the menu's hover and click play nothing, even with the game's SDL audio up: a test run's presses
// are silent. SDL numbers the audio devices it opens in turn, so a device opened by a press shows as a gap.
TEST(game_menu_kit_test_presses_open_no_audio) {
  Env env;
  env.set("RE_KIT_TEST", "1");
  SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
  const bool up = SDL_InitSubSystem(SDL_INIT_AUDIO);
  if (!up) std::printf("  no audio: %s\n", SDL_GetError());
  EXPECT(up);
  if (!up) return;
  const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, 22050};
  auto open_one = [&] {
    const SDL_AudioDeviceID d = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (d) SDL_CloseAudioDevice(d);
    return d;
  };
  const SDL_AudioDeviceID a = open_one(), b = open_one();
  {
    Host host;
    GameMenu m(host.hooks(), {});
    m.show();
    host.frame(m);
    for (const auto& [k, sc] : {std::pair{SDLK_DOWN, SDL_SCANCODE_DOWN}, {SDLK_RETURN, SDL_SCANCODE_RETURN}})
      m.event(key(true, k, sc, SDL_KMOD_NONE)), m.event(key(false, k, sc, SDL_KMOD_NONE)), host.frame(m);
    std::printf("  log: %s\n", host.log.empty() ? "" : host.log.back().c_str());
  }
  const SDL_AudioDeviceID c = open_one();
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
  SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
  std::printf("  device ids: %u %u, after the presses %u\n", a, b, c);
  EXPECT(a && b > a && c - b == b - a);
}

// The hint's picture at a frame: its most opaque pixel (-1: nothing drawn), the box of its pixels that are not clear,
// and the picture's serial.
struct HintSeen {
  int alpha = -1, x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
  uint64_t serial = 0;
};
MenuHooks hint_hooks(Host& host, HintSeen& seen) {
  MenuHooks h = host.hooks();
  h.draw = [draw = h.draw, &seen](const MenuImage& im) {
    draw(im);
    seen = HintSeen{}, seen.alpha = 0, seen.serial = im.serial;
    for (int y = 0; y < im.h; ++y)
      for (int x = 0; x < im.w; ++x) {
        const int a = static_cast<const uint8_t*>(im.pixels)[static_cast<size_t>(y) * im.pitch + x * 4 + 3];
        if (!a) continue;
        seen.alpha = std::max(seen.alpha, a);
        seen.x0 = std::min(seen.x0, x), seen.y0 = std::min(seen.y0, y), seen.x1 = std::max(seen.x1, x), seen.y1 = std::max(seen.y1, y);
      }
  };
  return h;
}
void click(GameMenu& m, SDL_Window* win, float x, float y) {
  for (const bool down : {true, false}) {
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.type = static_cast<SDL_EventType>(e.type);
    e.button.windowID = SDL_GetWindowID(win), e.button.button = SDL_BUTTON_LEFT, e.button.down = down, e.button.x = x, e.button.y = y;
    m.event(e);
  }
}

// The hint fades in over 0.4 s, holds (the same picture: no new serial), and fades out over the 0.8 s before its
// 10 s are up, by the clock.
TEST(game_menu_hint_fades_in_holds_and_out) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr);
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  Host host;
  HintSeen seen;
  host.now = 1000;
  GameMenu m(hint_hooks(host, seen), {});
  auto at = [&](uint64_t t) {
    host.now = 1000 + t, seen = HintSeen{};
    host.frame(m);
    return seen.alpha;
  };
  const int a0 = at(0), a200 = at(200), a400 = at(400);
  const uint64_t held = seen.serial;
  const int a5000 = at(5000);
  const uint64_t still = seen.serial;
  const int a9600 = at(9600), a9990 = at(9990), a10000 = at(10000);
  std::printf("  alpha: 0 s %d, 0.2 s %d, 0.4 s %d, 5 s %d, 9.6 s %d, 9.99 s %d, 10 s %d; serial %llu then %llu\n", a0, a200, a400,
              a5000, a9600, a9990, a10000, static_cast<unsigned long long>(held), static_cast<unsigned long long>(still));
  EXPECT(a0 == 0 && a200 > 90 && a200 < 170 && a400 == 255 && a5000 == 255 && held == still);
  EXPECT(a9600 > 90 && a9600 < 170 && a9990 < 10 && a10000 == -1);
  fs::remove_all(tmp("user"), ec);
}

// The hint's time and fades come from the game's shipped settings file (setup-kit-settings.json beside its program).
TEST(game_menu_hint_time_from_the_settings_file) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr);
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  const fs::path prog = fs::path(tmp("prog-settings"));
  fs::create_directories(prog, ec);
  std::ofstream(prog / "setup-kit-settings.json") << R"({"hint_seconds": 4, "hint_fade_in_seconds": 0, "hint_fade_out_seconds": 0})";
  rekit::reset_kit_settings();
  Host host;
  HintSeen seen;
  host.now = 1000;
  MenuHooks h = hint_hooks(host, seen);
  h.program_dir = prog.string();
  GameMenu m(std::move(h), {});
  auto at = [&](uint64_t t) {
    host.now = 1000 + t, seen = HintSeen{};
    host.frame(m);
    return seen.alpha;
  };
  const int a0 = at(0), a50 = at(50), a3900 = at(3900), a4000 = at(4000);
  rekit::reset_kit_settings();
  fs::remove_all(tmp("user"), ec), fs::remove_all(prog, ec);
  std::printf("  alpha: 0 s %d, 0.05 s %d, 3.9 s %d, 4 s %d\n", a0, a50, a3900, a4000);
  EXPECT(a0 == 0 && a50 == 255 && a3900 == 255 && a4000 == -1);  // no fade: whole from the next frame
}

// The hint has no ×: every click on it, its right end included, is the game's, and it stays until it fades on its own
// (2026-11-28: the × could not be clicked in the games, so it was taken out).
TEST(game_menu_hint_clicks_are_the_games) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr);
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  Host host;
  HintSeen seen;
  host.now = 1000;
  GameMenu m(hint_hooks(host, seen), {});
  host.frame(m);
  host.now = 2000, host.frame(m);
  host.shot(m, "hint");
  const float d = SDL_GetWindowPixelDensity(host.win);
  const HintSeen box = seen;
  const float wy = (box.y0 + box.y1) / 2.0f / d;
  click(m, host.win, (box.x0 + 20) / d, wy);  // the words
  click(m, host.win, (box.x1 - 8) / d, (box.y0 + 12) / d);  // the right end, where the × was
  const size_t got = host.got.size();
  host.now = 2800, seen = HintSeen{}, host.frame(m);
  const int still = seen.alpha;
  std::printf("  the hint %d,%d to %d,%d, alpha %d; clicks the game got %zu; alpha 0.8 s later %d\n", box.x0, box.y0, box.x1,
              box.y1, box.alpha, got, still);
  EXPECT(box.alpha == 255 && got == 4 && still == 255);
  fs::remove_all(tmp("user"), ec);
}

// An entry the game says is not available now: dimmed with its note as a sub-line, lit by the keys but not picked by
// Enter (a click takes the same way); once available() says true, it picks as before. available() is asked as the menu
// draws, so the change shows without anything else happening.
TEST(game_menu_entry_unavailable_shows_its_note_and_is_not_picked) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  bool can = false;
  auto picture = [](Host& host, GameMenu& m) {
    host.game_and_menu(m);
    std::vector<uint32_t> px;
    if (SDL_Surface* s = SDL_RenderReadPixels(host.ren, nullptr)) {
      for (int y = 0; y < s->h; ++y)
        for (int x = 0; x < s->w; ++x) {
          Uint8 r, g, b, a;
          SDL_ReadSurfacePixel(s, x, y, &r, &g, &b, &a);
          px.push_back(static_cast<uint32_t>(r) << 16 | static_cast<uint32_t>(g) << 8 | b);
        }
      SDL_DestroySurface(s);
    }
    SDL_RenderPresent(host.ren);
    return px;
  };
  auto differ = [](const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    int n = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) n += a[i] != b[i];
    return n;
  };
  Host host, plain;
  MenuHooks h = host.hooks();
  h.entries.push_back(MenuEntry{"Upgrades", [&host] { host.said.push_back("pick"); }, [&can] { return can; }, "Only in a mission"});
  GameMenu m(std::move(h), {});
  MenuHooks hp = plain.hooks();  // the same with another note: only the note's pixels differ
  hp.entries.push_back(MenuEntry{"Upgrades", [] {}, [] { return false; }, "Later"});
  GameMenu mp(std::move(hp), {});
  press_keys(m), press_keys(mp);
  down(m, 6), down(mp, 6);
  host.shot(m, "entry-unavailable");
  const std::vector<uint32_t> with_note = picture(host, m), without = picture(plain, mp);
  enter(m);
  const bool stayed = m.is_open() && !host.has("pick");
  const bool said = host.logged("menu: the game's UPGRADES is not available: Only in a mission");
  can = true;
  const std::vector<uint32_t> before = picture(host, m);  // available() asked as it draws: no longer dimmed
  enter(m);
  const int note_px = differ(with_note, without), now_px = differ(before, with_note);
  std::printf("  the note's pixels %d; redrawn when available %d; stayed %d, said %d\n", note_px, now_px, stayed, said);
  EXPECT(note_px > 100 && stayed && said);
  EXPECT(now_px > 100 && !m.is_open() && host.has("pick"));
}

// A badge keeps its own shape inside its square (2026-11-28: MechWarrior 1 Rebuild's wide wordmark was squeezed).
TEST(game_menu_badge_keeps_its_shape) {
  Host host;
  SDL_Texture* wide = SDL_CreateTexture(host.ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 200, 40);
  SDL_Texture* square = SDL_CreateTexture(host.ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 64, 64);
  const SDL_FRect a = rekit::sdl::badge_fit(wide, {10, 20, 40, 40}), b = rekit::sdl::badge_fit(square, {10, 20, 40, 40});
  std::printf("  wide %.0f,%.0f %.0fx%.0f; square %.0fx%.0f\n", a.x, a.y, a.w, a.h, b.w, b.h);
  EXPECT(a.x == 10 && a.y == 36 && a.w == 40 && a.h == 8);
  EXPECT(b.x == 10 && b.y == 20 && b.w == 40 && b.h == 40);
  SDL_DestroyTexture(wide), SDL_DestroyTexture(square);
}

// The window resized (a game going full screen) while the hint shows: the picture is made again with a new renderer,
// often at the old one's address, and the hint's words are drawn again, not lost with the old renderer's textures
// (2026-11-28: an empty SETUP hint in MW3 and Pirate's Moon; the hint's scale stays, so nothing else drops them).
TEST(game_menu_words_survive_a_new_picture) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", nullptr);
  std::error_code ec;
  fs::remove_all(tmp("user"), ec);
  Host host;
  HintSeen seen;
  host.now = 1000;
  GameMenu m(hint_hooks(host, seen), {});
  host.frame(m);
  host.now = 2000;
  const auto amber = [&] {  // the word SETUP, in the accent, in the window's lower left
    int n = 0, w = 0, hgt = 0;
    host.game_and_menu(m);
    SDL_GetCurrentRenderOutputSize(host.ren, &w, &hgt);
    if (SDL_Surface* s = SDL_RenderReadPixels(host.ren, nullptr)) {
      for (int y = hgt - 90; y < hgt; ++y)
        for (int x = 0; x < 400 && x < w; ++x) {
          Uint8 r, g, b, a;
          SDL_ReadSurfacePixel(s, x, y, &r, &g, &b, &a);
          n += r > 200 && g > 120 && g < 200 && b < 90;
        }
      SDL_DestroySurface(s);
    }
    SDL_RenderPresent(host.ren);
    return n;
  };
  const int before = amber();
  int least = before;
  for (int i = 0; i < 12; ++i) {
    SDL_SetWindowSize(host.win, 1281 + (i % 2) * 320 + i, 721 + (i % 2) * 180);  // never the size before
    SDL_SyncWindow(host.win);
    if (host.tex) SDL_DestroyTexture(host.tex), host.tex = nullptr, host.serial = 0;  // the game's copy, made again
    least = std::min(least, amber());
  }
  std::printf("  SETUP's amber pixels: %d before, at least %d after 12 new pictures\n", before, least);
  EXPECT(before > 100 && least > before / 2);
  fs::remove_all(tmp("user"), ec);
}

// A game with no CHANGE can say where its files are changed (files_note): drawn under the files in use, the page
// otherwise the same (2026-11-28, MechWarrior 1 Remake: its files are chosen in the launcher).
TEST(game_menu_files_note_without_change) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  const auto page = [](const std::string& note, bool change) {
    Host host;
    MenuHooks h = host.hooks();
    if (!change) h.restart_for_setup = nullptr;
    h.files_note = note;
    GameMenu m(std::move(h), {});
    m.show();
    host.frame(m);
    std::vector<uint32_t> px;
    if (SDL_Surface* s = SDL_RenderReadPixels(host.ren, nullptr)) {
      for (int y = 0; y < s->h; ++y)
        for (int x = 0; x < s->w; ++x) {
          Uint8 r, g, b, a;
          SDL_ReadSurfacePixel(s, x, y, &r, &g, &b, &a);
          px.push_back(static_cast<uint32_t>(r) << 16 | g << 8 | b);
        }
      SDL_DestroySurface(s);
    }
    return px;
  };
  const auto differ = [](const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    size_t n = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i) n += a[i] != b[i];
    return n;
  };
  const std::string note = "To use other game files, change them in the launcher.";
  const auto none = page("", false), with = page(note, false), change = page("", true), change_note = page(note, true);
  const size_t noted = differ(none, with), ignored = differ(change, change_note);
  std::printf("  pixels the note changes: %zu without CHANGE, %zu with it\n", noted, ignored);
  EXPECT(noted > 500 && ignored == 0);
}

// A game that hides the cursor (Revenge draws its own) gets it shown while the menu is up and hidden again after;
// a game whose pause already shows it is left alone (2026-11-28: no pointer over Revenge's menu).
TEST(game_menu_shows_the_cursor_the_game_hid) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  Host host;
  GameMenu m(host.hooks(), {});
  SDL_HideCursor();
  const bool before = SDL_CursorVisible();
  m.show();
  const bool open = SDL_CursorVisible();
  m.hide();
  const bool after = SDL_CursorVisible();
  SDL_ShowCursor();
  m.show();
  const bool shown_open = SDL_CursorVisible();
  m.hide();
  const bool shown_after = SDL_CursorVisible();
  std::printf("  hidden by the game: %d, menu up %d, closed %d; shown by the game: up %d, closed %d\n", before, open, after,
              shown_open, shown_after);
  EXPECT(!before && open && !after && shown_open && shown_after);
  EXPECT(std::find(host.log.begin(), host.log.end(), "menu: the mouse let go (absolute, cursor hidden before)") != host.log.end());
}

// CHANGE's setup works in the program's folder, never the game's (Revenge's setup couldn't swap in the files in use on
// Windows while it worked in them, 2026-11-28).
TEST(game_menu_setup_works_in_the_programs_folder) {
  using rekit::sdl::setup_working_folder;
  EXPECT(setup_working_folder("/home/p/Games/CHR-Rebuild-linux-x86_64/chr") == "/home/p/Games/CHR-Rebuild-linux-x86_64");
  EXPECT(setup_working_folder("/home/p/Applications/CHR-Rebuild-x86_64.AppImage") == "/home/p/Applications");
  EXPECT(setup_working_folder("/Applications/Revenge Rebuild.app/Contents/MacOS/chr") ==
         "/Applications/Revenge Rebuild.app/Contents/MacOS");
  EXPECT(setup_working_folder("/chr") == "/");
  EXPECT(setup_working_folder("chr").empty());
  EXPECT(setup_working_folder("").empty());
#if defined(_WIN32)
  EXPECT(setup_working_folder("C:\\Users\\p\\AppData\\Local\\Programs\\Revenge Rebuild\\chr.exe") ==
         "C:\\Users\\p\\AppData\\Local\\Programs\\Revenge Rebuild");
  EXPECT(setup_working_folder("E:/x/chr.exe") == "E:/x");
  EXPECT(setup_working_folder("D:\\chr.exe") == "D:\\");
#endif
}

// CHANGE's setup waits for the game that started it (run_setup, REKIT_SETUP_AFTER): a process still running is waited
// for until the time is up; one that has ended (or never was) is not.
TEST(game_menu_setup_waits_for_the_game_to_end) {
  using rekit::sdl::wait_for_process_end;
  EXPECT(!wait_for_process_end(rekit::sdl::this_process_id(), 50));
#if defined(_WIN32)
  const char* args[] = {"cmd.exe", "/c", "exit", "0", nullptr};
#else
  const char* args[] = {"/bin/sh", "-c", "exit 0", nullptr};
#endif
  SDL_Process* p = SDL_CreateProcess(args, false);
  EXPECT(p != nullptr);
  if (!p) return;
  const unsigned long pid = static_cast<unsigned long>(SDL_GetNumberProperty(SDL_GetProcessProperties(p), SDL_PROP_PROCESS_PID_NUMBER, 0));
  int code = -1;
  EXPECT(SDL_WaitProcess(p, true, &code));
  SDL_DestroyProcess(p);
  EXPECT(pid != 0);
  EXPECT(wait_for_process_end(pid, 2000));
}

// The setup clears the game's id once it has read it: SDL's environment no longer has it, nor does a child it starts
// afterwards with SDL's default environment (mw3 lead, 2026-11-28: a stale id could cost a later setup a 15 s wait on
// a reused id). An ended game is reported closed; this process's own id is not waited for.
TEST(game_menu_setup_wait_clears_the_games_id) {
  using rekit::sdl::kSetupAfterVariable;
  using rekit::sdl::wait_for_starting_game;
  SDL_Environment* env = SDL_GetEnvironment();
  EXPECT(wait_for_starting_game(1000).empty());  // nothing set
  SDL_SetEnvironmentVariable(env, kSetupAfterVariable, std::to_string(rekit::sdl::this_process_id()).c_str(), true);
  EXPECT(SDL_getenv(kSetupAfterVariable) != nullptr);
  EXPECT(wait_for_starting_game(1000).empty());  // its own id: nothing to wait for, still cleared
  EXPECT(SDL_getenv(kSetupAfterVariable) == nullptr);
  EXPECT(SDL_GetEnvironmentVariable(env, kSetupAfterVariable) == nullptr);
#if defined(_WIN32)
  const char* ended_args[] = {"cmd.exe", "/c", "exit", "0", nullptr};
  const char* show_args[] = {"cmd.exe", "/c", "echo", "[%REKIT_SETUP_AFTER%]", nullptr};
  const std::string unset = "[%REKIT_SETUP_AFTER%]";
#else
  const char* ended_args[] = {"/bin/sh", "-c", "exit 0", nullptr};
  const char* show_args[] = {"/bin/sh", "-c", "echo \"[${REKIT_SETUP_AFTER-unset}]\"", nullptr};
  const std::string unset = "[unset]";
#endif
  SDL_Process* ended = SDL_CreateProcess(ended_args, false);
  EXPECT(ended != nullptr);
  if (!ended) return;
  const unsigned long pid = static_cast<unsigned long>(SDL_GetNumberProperty(SDL_GetProcessProperties(ended), SDL_PROP_PROCESS_PID_NUMBER, 0));
  int code = -1;
  SDL_WaitProcess(ended, true, &code);
  SDL_DestroyProcess(ended);
  SDL_SetEnvironmentVariable(env, kSetupAfterVariable, std::to_string(pid).c_str(), true);
  EXPECT(wait_for_starting_game(2000).rfind("the game that started it closed (", 0) == 0);
  SDL_Process* show = SDL_CreateProcess(show_args, true);
  EXPECT(show != nullptr);
  if (!show) return;
  size_t n = 0;
  char* out = static_cast<char*>(SDL_ReadProcess(show, &n, &code));
  std::string seen = out ? std::string(out, n) : std::string();
  SDL_free(out);
  SDL_DestroyProcess(show);
  while (!seen.empty() && (seen.back() == '\n' || seen.back() == '\r')) seen.pop_back();
  EXPECT(seen == unset);
}

// The menu's sounds play on the game's audio, and the game may close its audio before the menu goes (MechCommander
// Gold's does: its sound system quits SDL's audio, then its window closes with the menu). The kit holds SDL's audio
// itself while its streams live, so the game's quit leaves them be and the menu's end frees them once.
TEST(game_menu_sounds_outlive_the_games_audio) {
  Env env;
  env.set("RE_KIT_TEST", nullptr);
  SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
  EXPECT(SDL_InitSubSystem(SDL_INIT_AUDIO));  // the game's
  Host host;
  {
    GameMenu m(host.hooks(), {});
    press_keys(m);
    down(m, 2);
    EXPECT(m.is_open());
    SDL_QuitSubSystem(SDL_INIT_AUDIO);  // the game closes its audio first
    EXPECT(SDL_WasInit(SDL_INIT_AUDIO) != 0);
  }
  EXPECT(SDL_WasInit(SDL_INIT_AUDIO) == 0);
  SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
}

// --- The start splash (docs/plan-in-game-menu.md, the start splash).
namespace {
struct SplashRun {
  Env env;
  Host host;
  HintSeen seen;
  std::unique_ptr<GameMenu> m;
  SplashRun(const char* seconds, const std::string& line = "", const char* kit_test = nullptr, bool pause_hook = true) {
    env.set("RE_KIT_TEST", kit_test), env.set("RE_LAUNCHER", nullptr);
    std::error_code ec;
    fs::remove_all(tmp("user"), ec);
    host.splash.set("REKIT_SPLASH_SECONDS", seconds);  // null: the setting's own, 5 s
    host.now = 1000;
    MenuHooks h = hint_hooks(host, seen);
    h.splash_line = line;
    if (!pause_hook) h.pause = nullptr;
    m = std::make_unique<GameMenu>(std::move(h), rekit::sdl::Theme{});
  }
  ~SplashRun() {
    m.reset();
    std::error_code ec;
    fs::remove_all(tmp("user"), ec);
  }
  // A frame at `t` ms from the start: the picture's highest alpha (-1 none) and its centre pixel.
  int at(uint64_t t) {
    host.now = 1000 + t, seen = HintSeen{};
    host.frame(*m);
    return seen.alpha;
  }
  bool logged(const std::string& s) const { return host.logged(s); }
  int count(const std::string& s) const {
    int n = 0;
    for (const std::string& l : host.said) n += l == s;
    return n;
  }
};
// The brightest pixel inside the box, the picture drawn at `t` (mean: the box's mean brightness instead).
int brightest(SplashRun& r, uint64_t t, float x0, float y0, float x1, float y1, bool mean = false) {
  int best = -1;
  long sum = 0, n = 0;
  r.host.now = 1000 + t;
  r.host.game_and_menu(*r.m);
  SDL_Surface* got = SDL_RenderReadPixels(r.host.ren, nullptr);
  SDL_RenderPresent(r.host.ren);
  if (!got) return best;
  for (int y = static_cast<int>(y0); y < static_cast<int>(y1); ++y)
    for (int x = static_cast<int>(x0); x < static_cast<int>(x1); ++x) {
      Uint8 cr = 0, cg = 0, cb = 0, ca = 0;
      SDL_ReadSurfacePixel(got, x, y, &cr, &cg, &cb, &ca);
      best = std::max(best, (cr + cg + cb) / 3);
      sum += (cr + cg + cb) / 3, ++n;
    }
  SDL_DestroySurface(got);
  return mean ? static_cast<int>(n ? sum / n : -1) : best;
}
}  // namespace

// The splash's timeline, by the clock: shown at once (a short fade in), whole from 0.15 s; it holds the game (pause at
// its first frame) to the 5 s mark, then fades out over 0.8 s with the game going on (resume), and ends; the corner's
// SETUP hint starts after it, not at the program's start.
TEST(game_menu_splash_holds_then_fades_into_the_game) {
  SplashRun r(nullptr);
  EXPECT(r.m->holds_game() && r.logged("menu: the splash: To update or configure the game."));
  const int a0 = r.at(0), a100 = r.at(100), a150 = r.at(150), a4990 = r.at(4990);
  const bool held = r.m->holds_game() && r.count("pause") == 1 && r.count("resume") == 0;
  const int a5000 = r.at(5000);
  const bool going = !r.m->holds_game() && r.count("resume") == 1 && r.logged("menu: the splash fades (done)");
  const int a5400 = r.at(5400), a5800 = r.at(5800);
  const bool ended = r.logged("menu: the splash ends");
  const int h0 = r.at(5900), h300 = r.at(6200), h_end = r.at(5900 + 10000);
  std::printf("  splash alpha 0 s %d, 0.1 s %d, 0.15 s %d, 4.99 s %d, 5 s %d, 5.4 s %d, 5.8 s %d; hint 0 s %d, 0.3 s %d, 10 s %d\n", a0,
              a100, a150, a4990, a5000, a5400, a5800, h0, h300, h_end);
  EXPECT(a0 == 0 && a100 > 120 && a100 < 220 && a150 == 255 && a4990 == 255 && held);
  EXPECT(a5000 == 255 && going && a5400 > 90 && a5400 < 170 && ended);
  EXPECT(h0 > 30 && h0 < 100 && h300 == 255 && h_end == -1);  // its own fade in, from the frame the splash ended (5.8 s)
}

// The light crosses the button: on its left half 1 s in, on its right half 2 s in, gone by 2.9 s (the top strip above the
// words, each half's mean brightness against 2.9 s); the glint blinks at its far corner (bottom right, where the band
// ends) at 3.25 s and is gone by 3.6 s.
TEST(game_menu_splash_light_crosses_the_button_then_glints) {
  SplashRun r(nullptr);
  int w = 0, h = 0;
  SDL_GetWindowSize(r.host.win, &w, &h);
  r.at(0);
  // The button: the keys' words in Saira Bold 40 plus 44 a side, 84 high, centred at 42% of the height.
  const float cy = h * 0.42f, top = cy - 42;
  // Each half's mean against the same half at 2.9 s, the light gone (the words' edges differ between platforms).
  auto half = [&](uint64_t t, bool right) {
    return right ? brightest(r, t, w / 2.0f + 10, top + 4, w / 2.0f + 150, top + 14, true)
                 : brightest(r, t, w / 2.0f - 150, top + 4, w / 2.0f - 10, top + 14, true);
  };
  const int left_1s = half(1000, false), right_1s = half(1000, true), left_2s = half(2000, false), right_2s = half(2000, true);
  const int left_off = half(2900, false), right_off = half(2900, true);
  // The glint's points reach below the button's far corner, the bottom right, where the rest is black; above its top
  // right nothing shows.
  const float bottom = cy + 42;
  const int glint_3250 = brightest(r, 3250, w / 2.0f, bottom + 2, w / 2.0f + 400, bottom + 20);
  const int glint_3600 = brightest(r, 3600, w / 2.0f, bottom + 2, w / 2.0f + 400, bottom + 20);
  const int above_3250 = brightest(r, 3250, w / 2.0f, top - 20, w / 2.0f + 400, top - 2);
  // The light stays on the button: below it, all along, the black stays black until the glint.
  int below = 0;
  for (uint64_t t = 250; t <= 2750; t += 250) below = std::max(below, brightest(r, t, w / 2.0f - 400, bottom + 1, w / 2.0f + 400, bottom + 24));
  EXPECT(below == 0);
  std::printf("  mean 1 s: left %d right %d; 2 s: left %d right %d; 2.9 s: left %d right %d; glint 3.25 s %d, 3.6 s %d; above "
              "3.25 s %d\n", left_1s, right_1s, left_2s, right_2s, left_off, right_off, glint_3250, glint_3600, above_3250);
  EXPECT(left_1s > left_off + 8 && right_1s < right_off + 3 && right_2s > right_off + 8 && left_2s < left_off + 3);
  EXPECT(glint_3250 > 60 && glint_3600 == 0 && above_3250 == 0);
  EXPECT(r.logged("menu: the splash"));
}

// Any key skips it: the key never reaches the game, down or up, and the fade starts at once; a click and a pad button
// the same. Before it, the game had nothing (its input waits behind the splash).
TEST(game_menu_splash_skip_keeps_the_input) {
  for (int kind = 0; kind < 2; ++kind) {
    SplashRun r(nullptr);
    r.at(0), r.at(1000);
    const size_t before = r.host.got.size();
    if (kind == 0) tap(*r.m, SDLK_SPACE, SDL_SCANCODE_SPACE);
    else click(*r.m, r.host.win, 100, 100);
    const bool fading = !r.m->holds_game() && r.logged("menu: the splash fades (skipped)") && r.count("resume") == 1;
    std::printf("  %s: the game got %zu events, fading %d\n", kind == 0 ? "key" : "click", r.host.got.size() - before, fading);
    EXPECT(r.host.got.size() == before && fading);
    r.at(1800);
    EXPECT(r.logged("menu: the splash ends"));
    if (kind == 0) tap(*r.m, SDLK_SPACE, SDL_SCANCODE_SPACE);
    EXPECT(kind != 0 || r.host.got.size() == before + 2);  // after it, keys are the game's again
  }
  SplashRun r(nullptr, "", nullptr, false);  // no pause hook: resume all the same (BT-314)
  r.at(0), r.at(1000);
  tap(*r.m, SDLK_SPACE, SDL_SCANCODE_SPACE);
  r.at(1800);
  EXPECT(r.count("pause") == 0 && r.count("resume") == 1);
}

// The game's line, or the kit's when it gives none; splash_seconds 0 and RE_KIT_TEST=1 show none (no hold, no pause),
// and the hint starts at once as before.
TEST(game_menu_splash_line_and_switches) {
  {
    SplashRun r(nullptr, "For the screen shape, window or fullscreen, updates and your game files.");
    EXPECT(r.logged("menu: the splash: For the screen shape, window or fullscreen, updates and your game files."));
  }
  {
    SplashRun r("0");
    EXPECT(!r.m->holds_game() && !r.logged("menu: the splash"));
    r.at(0);
    const int h300 = r.at(300);
    EXPECT(h300 > 90 && r.count("pause") == 0);
  }
  {
    SplashRun r(nullptr, "", "1");
    EXPECT(!r.m->holds_game() && !r.logged("menu: the splash") && r.at(300) == -1);
  }
  {
    SplashRun r("10");  // twice as long: the fade from 10 s
    r.at(0);
    r.at(9900);
    const bool still = r.m->holds_game();
    r.at(10000);
    EXPECT(still && !r.m->holds_game());
  }
}

// --- CONTROLLERS (BT-163; rekit/controls.h): detection, the start hook, the page's capture and save, the generic pass
// for an unknown joystick, and the pad hotkey. Pads are SDL's virtual ones; the system's real pad drivers are off, so
// a pad plugged into the test machine plays no part.
namespace {

using rekit_test::kFace;
using rekit_test::kPrinted;
using rekit_test::NoRealPads;
using rekit_test::pad_button;
using rekit_test::Printed;
using rekit_test::VirtualPad;
SDL_Event pad_axis(SDL_JoystickID id, SDL_GamepadAxis a, Sint16 v) {
  SDL_Event e{};
  e.type = SDL_EVENT_GAMEPAD_AXIS_MOTION, e.gaxis.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
  e.gaxis.which = id, e.gaxis.axis = static_cast<Uint8>(a), e.gaxis.value = v;
  return e;
}
SDL_Event joy_button(SDL_JoystickID id, int b, bool down) {
  SDL_Event e{};
  e.type = down ? SDL_EVENT_JOYSTICK_BUTTON_DOWN : SDL_EVENT_JOYSTICK_BUTTON_UP;
  e.jbutton.type = static_cast<SDL_EventType>(e.type);
  e.jbutton.which = id, e.jbutton.button = static_cast<Uint8>(b), e.jbutton.down = down;
  return e;
}
SDL_Event joy_hat(SDL_JoystickID id, Uint8 v) {
  SDL_Event e{};
  e.type = SDL_EVENT_JOYSTICK_HAT_MOTION, e.jhat.type = SDL_EVENT_JOYSTICK_HAT_MOTION;
  e.jhat.which = id, e.jhat.hat = 0, e.jhat.value = v;
  return e;
}
SDL_Event joy_axis(SDL_JoystickID id, int a, Sint16 v) {
  SDL_Event e{};
  e.type = SDL_EVENT_JOYSTICK_AXIS_MOTION, e.jaxis.type = SDL_EVENT_JOYSTICK_AXIS_MOTION;
  e.jaxis.which = id, e.jaxis.axis = static_cast<Uint8>(a), e.jaxis.value = v;
  return e;
}
void pad_tap(GameMenu& m, SDL_JoystickID id, SDL_GamepadButton b) {
  m.event(pad_button(id, b, true)), m.event(pad_button(id, b, false));
}
// A button held for the skip's time, with a frame between, then let go.
void hold_skip(Host& host, GameMenu& m, const SDL_Event& down, const SDL_Event& up) {
  m.event(down);
  host.now += rekit::Capture::kHoldToSkipMs;
  host.frame(m);
  m.event(up);
}
// The demo game's controls: A, B (may be skipped) and MOVE, a stick.
rekit::Controls demo_controls(bool keyboard_first, const char* file) {
  rekit::Controls c;
  c.entries.push_back({"a", "A", rekit::ControlEntry::kButton, false, {}, true});
  c.entries.push_back({"b", "B", rekit::ControlEntry::kButton, true, {}, true});
  c.entries.push_back({"move", "MOVE", rekit::ControlEntry::kStick, false, {"move_up", "move_down", "move_left", "move_right"}, true});
  c.keyboard_first = keyboard_first;
  c.file = file;
  return c;
}
std::string read_text(const std::string& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}
void write_text(const std::string& p, const std::string& s) {
  fs::create_directories(fs::path(p).parent_path());
  std::ofstream(p, std::ios::binary) << s;
}
std::vector<std::string> strings(const std::string& text, const std::string& table, const std::string& key) {
  std::vector<std::string> v;
  rekit::Toml{text}.strings(table, key, &v);
  return v;
}
// The pad button events the game was handed, as "south+" / "back-".
std::string pad_got(const Host& host) {
  std::string s;
  for (const SDL_Event& e : host.got)
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP)
      s += std::string(s.empty() ? "" : " ") + SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(e.gbutton.button)) +
           (e.gbutton.down ? "+" : "-");
  return s;
}
// Opens the menu on CONTROLLERS (after GAME FILES: the demo has no DISPLAY) and lights the page's first SET UP.
void to_controllers(GameMenu& m) {
  press_keys(m);
  down(m);
  right(m);
}

}  // namespace

// Off without a recipe: no page, no pads opened. On: a pad SDL knows works at once, an unknown joystick is offered the
// setup.
TEST(game_menu_controls_detects_known_and_unknown) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  VirtualPad known(true, "Test Pad", 1), odd(false, "Odd Stick", 2);
  {
    Host host;
    GameMenu m(host.hooks(), {});
    EXPECT(!host.logged("controls:"));
  }
  Host host;
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-detect.toml");
  GameMenu m(std::move(h), {});
  EXPECT(host.logged("controls: Test Pad connected (known)"));
  EXPECT(host.logged("controls: Odd Stick connected (unknown: it can be set up)"));
  EXPECT(host.logged("controls: on (2 pads)"));
  host.frame(m);
  EXPECT(!m.is_open());  // a keyboard-first game never opens the page by itself
}

// The start hook: a game with no keyboard assumption opens CONTROLLERS when no set-up device is connected.
TEST(game_menu_controls_start_hook) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  auto run = [](const char* file, const std::string& text, bool keyboard_first, bool odd_pad) {
    Host host;
    fs::remove(tmp("user") + "/" + file);
    if (!text.empty()) write_text(tmp("user") + "/" + file, text);
    std::unique_ptr<VirtualPad> odd;
    if (odd_pad) odd = std::make_unique<VirtualPad>(false, "Odd Stick", 3);
    MenuHooks h = host.hooks();
    h.controls = demo_controls(keyboard_first, file);
    GameMenu m(std::move(h), {});
    host.frame(m);
    return m.is_open();
  };
  EXPECT(run("controls-hook1.toml", "", false, false));                       // nothing set up
  EXPECT(!run("controls-hook2.toml", "[keyboard]\na = [\"X\"]\n", false, false));  // the keyboard set up
  EXPECT(run("controls-hook3.toml", "[keyboard]\na = [\"X\"]\n", false, true));    // an unknown pad
  EXPECT(!run("controls-hook4.toml", "", true, false));                       // keyboard-first: never
}

// A settings file that is there and can't be read is not written over (BT-311): one without read permission.
#if !defined(_WIN32)
TEST(game_menu_controls_unreadable_file_is_left_alone) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  Host host;
  const std::string file = tmp("user") + "/controls-locked.toml", was = "[keyboard]\nb = [\"Z\"]\n";
  std::error_code ec;
  write_text(file, was);
  MenuHooks h = host.hooks();
  h.controls = demo_controls(false, "controls-locked.toml");
  GameMenu m(std::move(h), {});
  host.frame(m);
  to_controllers(m);
  enter(m);
  fs::permissions(file, fs::perms::owner_write, ec);
  for (const auto& [k, sc] : {std::pair{SDLK_X, SDL_SCANCODE_X}, {SDLK_Q, SDL_SCANCODE_Q}, {SDLK_W, SDL_SCANCODE_W},
                              {SDLK_S, SDL_SCANCODE_S}, {SDLK_A, SDL_SCANCODE_A}, {SDLK_D, SDL_SCANCODE_D}})
    tap(m, k, sc);
  EXPECT(host.logged("controls: not saved"));
  fs::permissions(file, fs::perms::owner_all, ec);
  EXPECT(read_text(file) == was);
}
#endif

// The keyboard's setup: each key in turn, a held key skips B, MOVE's four keys; saved into [keyboard] with the rest of
// the file kept, the game told to read it again, and none of the keys reaching the game.
TEST(game_menu_controls_keyboard_capture_saves) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  Host host;
  const std::string file = tmp("user") + "/controls-kb.toml";
  write_text(file, "# the game's own\n[keyboard]\nb = [\"Z\"]\n\n[gamepad]\ndeadzone = 0.25\n");
  MenuHooks h = host.hooks();
  h.controls = demo_controls(false, "controls-kb.toml");
  int reloads = 0;
  h.controls.reload = [&reloads] { ++reloads; };
  GameMenu m(std::move(h), {});
  host.frame(m);
  EXPECT(!m.is_open());  // [keyboard] is there: set up
  to_controllers(m);
  enter(m);  // the keyboard's SET UP
  EXPECT(host.logged("controls: set up KEYBOARD"));
  host.shot(m, "controls-capture");
  write_text(file, "# the game's own\n[keyboard]\nb = [\"Z\"]\n\n[gamepad]\ndeadzone = 0.5\n\n[display]\nshape = 1\n");  // the game's, since the start (BT-311)
  tap(m, SDLK_X, SDL_SCANCODE_X);
  hold_skip(host, m, key(true, SDLK_Q, SDL_SCANCODE_Q, SDL_KMOD_NONE), key(false, SDLK_Q, SDL_SCANCODE_Q, SDL_KMOD_NONE));
  tap(m, SDLK_W, SDL_SCANCODE_W), tap(m, SDLK_S, SDL_SCANCODE_S), tap(m, SDLK_A, SDL_SCANCODE_A), tap(m, SDLK_D, SDL_SCANCODE_D);
  EXPECT(host.logged("controls: KEYBOARD saved") && reloads == 1);
  const std::string text = read_text(file);
  EXPECT(strings(text, "keyboard", "a") == std::vector<std::string>({"X"}));
  EXPECT(strings(text, "keyboard", "b") == std::vector<std::string>({"Z"}));  // skipped: kept
  EXPECT(strings(text, "keyboard", "move_up") == std::vector<std::string>({"W"}));
  EXPECT(strings(text, "keyboard", "move_right") == std::vector<std::string>({"D"}));
  EXPECT(text.find("# the game's own\n") == 0 && text.find("deadzone = 0.5") != std::string::npos && text.find("[display]\nshape = 1") != std::string::npos);
  EXPECT(!has_key(host.got, SDL_EVENT_KEY_DOWN, SDL_SCANCODE_X) && !has_key(host.got, SDL_EVENT_KEY_DOWN, SDL_SCANCODE_W));
  EXPECT(m.is_open());
  host.shot(m, "controls-page");
}

// A controller plugged in while the keyboard is set up (BT-301): its button ends the setup, nothing saved, and the press
// stays the kit's. The page that opened for want of a controller closes; one the player opened stays and says so.
TEST(game_menu_controls_a_pad_ends_the_keyboards_setup) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  const auto added = [](GameMenu& m, SDL_JoystickID id, bool known) {
    SDL_Event e{};
    e.type = SDL_EVENT_JOYSTICK_ADDED, e.jdevice.which = id;
    m.event(e);
    if (known) e.type = SDL_EVENT_GAMEPAD_ADDED, e.gdevice.which = id, m.event(e);
  };
  const auto hooks = [](Host& host, const char* file, bool keyboard_first) {
    fs::remove(tmp("user") + "/" + file);
    MenuHooks h = host.hooks();
    h.controls = demo_controls(keyboard_first, file);
    return h;
  };
  {  // the start hook's page, with a setup under way
    Host host;
    GameMenu m(hooks(host, "controls-plug1.toml", false), {});
    host.frame(m);
    EXPECT(m.is_open());
    right(m), enter(m);
    EXPECT(host.logged("controls: set up KEYBOARD"));
    tap(m, SDLK_X, SDL_SCANCODE_X);
    VirtualPad vp(true, "Switch Pro", 0x2009, 0x057e);
    added(m, vp.id, true);
    EXPECT(m.is_open());  // the setup isn't cut off by the plug alone
    host.shot(m, "controls-keyboard-pad-connected");
    SDL_Event j = joy_button(vp.id, 0, true);
    m.event(j);  // the same press as a joystick's: not counted
    EXPECT(m.is_open() && !host.logged("stopped (a controller's button)"));
    pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_EAST);
    EXPECT(host.logged("controls: setting up KEYBOARD stopped (a controller's button)"));
    EXPECT(!m.is_open() && pad_got(host).empty());
    EXPECT(read_text(tmp("user") + "/controls-plug1.toml").empty());
    pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_EAST);
    EXPECT(pad_got(host) == "b+ b-");  // the next press is the game's
  }
  {  // the same page with nothing under way: the plug alone closes it
    Host host;
    GameMenu m(hooks(host, "controls-plug2.toml", false), {});
    host.frame(m);
    EXPECT(m.is_open());
    VirtualPad vp(true, "Switch Pro", 0x2009, 0x057e);
    added(m, vp.id, true);
    EXPECT(!m.is_open() && host.logged("controls: Switch Pro is ready: CONTROLLERS closes"));
  }
  {  // a game with its own rule
    Host host;
    GameMenu m(hooks(host, "controls-plug3.toml", true), {});
    m.show_until_controller();
    EXPECT(m.is_open());
    VirtualPad vp(true, "Switch Pro", 0x2009, 0x057e);
    added(m, vp.id, true);
    EXPECT(!m.is_open());
  }
  {  // a game's own CONTROLLERS entry (BT-310): the page stays; GAME FILES for a game without controls
    Host host;
    GameMenu m(hooks(host, "controls-plug5.toml", true), {});
    m.show_controllers();
    EXPECT(m.is_open() && host.logged("menu: open (CONTROLLERS)"));
    VirtualPad vp(true, "Switch Pro", 0x2009, 0x057e);
    added(m, vp.id, true);
    EXPECT(m.is_open());
    Host bare;
    GameMenu n(bare.hooks(), {});
    n.show_controllers();
    EXPECT(n.is_open() && bare.logged("menu: open (GAME FILES)"));
  }
  {  // the player's own page stays, and an unknown controller's button counts too
    Host host;
    GameMenu m(hooks(host, "controls-plug4.toml", true), {});
    to_controllers(m);
    enter(m);
    VirtualPad odd(false, "Odd Stick", 0x0061);
    added(m, odd.id, false);
    EXPECT(m.is_open());
    m.event(joy_button(odd.id, 3, true)), m.event(joy_button(odd.id, 3, false));
    EXPECT(m.is_open() && host.logged("controls: setting up KEYBOARD stopped (a controller's button)"));
    enter(m);  // its SET UP is the one lit
    EXPECT(host.logged("controls: set up ODD STICK (its layout first)"));
  }
}

// A pad's setup: buttons, the stick whole, the hotkey; saved into [gamepad] and the pad's own table.
TEST(game_menu_controls_pad_capture_writes_both_tables) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  VirtualPad vp(true, "Test Pad", 4);
  Host host;
  const std::string file = tmp("user") + "/controls-pad.toml";
  fs::remove(file);
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-pad.toml");
  GameMenu m(std::move(h), {});
  to_controllers(m);
  down(m);  // the pad's SET UP
  enter(m);
  EXPECT(host.logged("controls: set up TEST PAD"));
  pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_SOUTH);
  hold_skip(host, m, pad_button(vp.id, SDL_GAMEPAD_BUTTON_EAST, true), pad_button(vp.id, SDL_GAMEPAD_BUTTON_EAST, false));
  pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_WEST);  // a button doesn't answer MOVE
  m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_RIGHTX, 30000)), m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_RIGHTX, 0));
  pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_GUIDE);
  EXPECT(host.logged("controls: TEST PAD saved"));
  char g[64] = {};
  SDL_GUIDToString(SDL_GetJoystickGUIDForID(vp.id), g, sizeof g);
  const std::string text = read_text(file), dev = std::string("gamepad_device.") + g;
  EXPECT(strings(text, "gamepad", "a") == std::vector<std::string>({"south"}));
  EXPECT(strings(text, "gamepad", "move") == std::vector<std::string>({"right"}));
  EXPECT(strings(text, "gamepad", "hotkey") == std::vector<std::string>({"guide"}));
  EXPECT(strings(text, "gamepad", "b").empty());
  EXPECT(strings(text, dev, "a") == std::vector<std::string>({"south"}));
  EXPECT(strings(text, dev, "name") == std::vector<std::string>({"Test Pad"}));
  // The new hotkey is in use at once: Back is the game's now, Guide is held back.
  press_keys(m);  // closed
  host.got.clear();
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, true));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_GUIDE, true));
  EXPECT(pad_got(host) == "back+");
}

// The names the combinations know are the ones the pads' events have; and one set up on the page, with a trigger held (BT-303).
TEST(game_menu_controls_pad_combination) {
  int named = 0;
  for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
    if (const std::string n = rekit::sdl::pad_button_name(b); !n.empty()) {
      ++named;
      EXPECT(rekit::is_pad_button(n));
    }
  EXPECT(named >= 20 && rekit::is_pad_button("lefttrigger") && rekit::is_pad_button("righttrigger"));
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  VirtualPad vp(true, "Test Pad", 7);
  Host host;
  const std::string file = tmp("user") + "/controls-combo.toml";
  fs::remove(file);
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-combo.toml");
  for (rekit::ControlEntry& e : h.controls.entries) e.combo = true;  // a stick's is ignored
  GameMenu m(std::move(h), {});
  to_controllers(m), down(m), enter(m);
  m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 30000));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_DPAD_UP, true));
  host.now += 2 * rekit::Capture::kHoldToSkipMs;
  host.frame(m);
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_DPAD_UP, false));
  m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0));
  host.shot(m, "controls-combo");
  pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_EAST);
  m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_LEFTX, 30000)), m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_LEFTX, 0));
  pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_BACK);
  EXPECT(host.logged("controls: TEST PAD saved"));
  const std::string text = read_text(file);
  EXPECT(strings(text, "gamepad", "a") == std::vector<std::string>({"lefttrigger+dpup"}));
  EXPECT(strings(text, "gamepad", "b") == std::vector<std::string>({"east"}));
  EXPECT(strings(text, "gamepad", "move") == std::vector<std::string>({"left"}));
}

// An unknown joystick: the generic layout pass first, its mapping kept and added, then the game's buttons on the pad it
// makes.
TEST(game_menu_controls_generic_pass_makes_a_gamepad) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  VirtualPad odd(false, "Odd Stick", 5);
  EXPECT(!SDL_IsGamepad(odd.id));
  Host host;
  const std::string file = tmp("user") + "/controls-generic.toml";
  fs::remove(file);
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-generic.toml");
  GameMenu m(std::move(h), {});
  to_controllers(m);
  down(m);
  enter(m);
  EXPECT(host.logged("controls: set up ODD STICK (its layout first)"));
  write_text(file, "[display]\nshape = 1\n");  // the game's, since the start (BT-311)
  for (const Uint8 v : {SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT}) m.event(joy_hat(odd.id, v)), m.event(joy_hat(odd.id, SDL_HAT_CENTERED));
  for (const int b : {9, 8, 0, 1, 2, 3, 4, 5}) m.event(joy_button(odd.id, b, true)), m.event(joy_button(odd.id, b, false));
  for (int i = 0; i < 2; ++i) hold_skip(host, m, joy_button(odd.id, 6, true), joy_button(odd.id, 6, false));  // no triggers
  for (const int b : {10, 11}) m.event(joy_button(odd.id, b, true)), m.event(joy_button(odd.id, b, false));
  for (const int a : {0, 1}) m.event(joy_axis(odd.id, a, -30000)), m.event(joy_axis(odd.id, a, 0));
  for (int i = 0; i < 3; ++i) hold_skip(host, m, joy_button(odd.id, 6, true), joy_button(odd.id, 6, false));  // no right stick, no Home
  EXPECT(host.logged("controls: Odd Stick's layout: added"));
  EXPECT(SDL_IsGamepad(odd.id));
  char g[64] = {};
  SDL_GUIDToString(SDL_GetJoystickGUIDForID(odd.id), g, sizeof g);
  const std::vector<std::string> mapping = strings(read_text(file), "gamepad_mapping", g);
  EXPECT(mapping.size() == 1 && mapping[0].find(",a:b0,b:b1,") != std::string::npos && mapping[0].find("dpup:h0.1") != std::string::npos);
  EXPECT(read_text(file).find("[display]\nshape = 1\n") == 0);
  EXPECT(host.logged("controls: set up ODD STICK") && host.logged("controls: Odd Stick connected (known)"));
}

// The hotkey (Back by default): a lone tap reaches the game on its release; Hotkey + North opens the menu and is
// swallowed whole; Hotkey + Start quits only when held for the whole second; a short one is the game's.
TEST(game_menu_controls_hotkey) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  VirtualPad vp(true, "Test Pad", 6);
  Host host;
  fs::remove(tmp("user") + "/controls-hotkey.toml");
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-hotkey.toml");
  h.quit = [&host] { host.said.push_back("quit"); };
  GameMenu m(std::move(h), {});
  host.frame(m);
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, true));
  EXPECT(pad_got(host).empty());
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, false));
  EXPECT(pad_got(host) == "back+ back-");
  host.got.clear();
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, true));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_NORTH, true));
  EXPECT(m.is_open() && host.logged("controls: Hotkey + North: the menu"));
  tap(m, SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);  // closed with both still held: their releases are the menu's too
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_NORTH, false));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, false));
  EXPECT(!m.is_open() && pad_got(host).empty());
  // A short Start: the game's Select+Start.
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, true));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_START, true));
  host.now += rekit::Hotkey::kQuitHoldMs / 2;
  host.frame(m);
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_START, false));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, false));
  EXPECT(pad_got(host) == "back+ start+ start- back-" && !host.has("quit"));
  host.got.clear();
  // Held: the game quits, and sees none of it.
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, true));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_START, true));
  host.now += rekit::Hotkey::kQuitHoldMs;
  host.frame(m);
  EXPECT(host.has("quit") && host.logged("controls: Hotkey + Start held: the game quits"));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_START, false));
  m.event(pad_button(vp.id, SDL_GAMEPAD_BUTTON_BACK, false));
  EXPECT(pad_got(host).empty());
}

// BT-198: A and B by the letter printed, on the controller pressed. The rule itself (pad_press), a lone Joy-Con held
// sideways (A at the bottom, B at the left; the left one has arrows, so by place) and a hint's word for the back button.
TEST(pad_letters_accept_and_go_back_as_printed) {
  using rekit::sdl::PadPress;
  NoRealPads np;
  EXPECT(rekit::sdl::pad_back_words() == "B" && rekit::sdl::pad_press(0, SDL_GAMEPAD_BUTTON_EAST) == PadPress::kBack);
  for (const Printed& p : kPrinted) {
    VirtualPad vp(true, p.name, p.product, p.vendor);
    EXPECT(rekit::sdl::pad_back_words() == "B");  // not open: not heard
    SDL_Gamepad* gp = SDL_OpenGamepad(vp.id);
    int accept = -1, back = -1;
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) {
      const PadPress a = rekit::sdl::pad_press(vp.id, b);
      if (a == PadPress::kAccept) accept = b;
      if (a == PadPress::kBack) back = b;
    }
    const std::string words = rekit::sdl::pad_back_words();
    std::printf("  %s: type %s, accepts %s, back %s (\"%s\")\n", p.name, SDL_GetGamepadStringForType(SDL_GetGamepadType(gp)), rekit::sdl::pad_button_name(accept),
                rekit::sdl::pad_button_name(back), words.c_str());
    EXPECT(gp && accept == p.accept && back == p.back);
    EXPECT(rekit::sdl::pad_print(vp.id, PadPress::kAccept) == p.a && rekit::sdl::pad_print(vp.id, PadPress::kBack) == p.b);
    EXPECT(words == (std::string(p.name) == "PlayStation" ? "Circle" : "B"));
    SDL_CloseGamepad(gp);
  }
  VirtualPad sony(true, "PlayStation", 0x0ce6, 0x054c), pro(true, "Switch Pro", 0x2009, 0x057e);
  SDL_Gamepad *a = SDL_OpenGamepad(sony.id), *b = SDL_OpenGamepad(pro.id);
  EXPECT(rekit::sdl::pad_back_words() == "B or Circle");
  SDL_CloseGamepad(a), SDL_CloseGamepad(b);
}

// The same in the open menu, every controller plugged in at once: A twice on KEYBOARD's SET UP starts it, B twice goes
// to the sections and closes the menu, any other face button does neither. With the menu closed the game gets each
// button as pressed.
TEST(game_menu_pads_accept_and_go_back_as_printed) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  std::vector<std::unique_ptr<VirtualPad>> pads;
  for (const Printed& p : kPrinted) pads.push_back(std::make_unique<VirtualPad>(true, p.name, p.product, p.vendor));
  Host host;
  const std::string file = tmp("user") + "/controls-letters.toml";
  fs::remove(file);
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-letters.toml");
  GameMenu m(std::move(h), {});
  for (size_t i = 0; i < pads.size(); ++i) {
    std::string said;
    for (const SDL_GamepadButton b : kFace) {
      m.hide();
      host.log.clear(), host.got.clear();
      pad_tap(m, pads[i]->id, b);
      const std::string n = SDL_GetGamepadStringForButton(b);
      EXPECT(pad_got(host) == n + "+ " + n + "-");
      to_controllers(m);
      EXPECT(m.is_open());
      pad_tap(m, pads[i]->id, b), pad_tap(m, pads[i]->id, b);
      const bool accepts = host.logged("controls: set up KEYBOARD"), closes = !m.is_open();
      said += std::string(" ") + rekit::sdl::pad_button_name(b) + (accepts ? " accepts" : closes ? " goes back" : " nothing") + ";";
      EXPECT(accepts == (b == kPrinted[i].accept) && closes == (b == kPrinted[i].back));
    }
    std::printf("  %s:%s\n", kPrinted[i].name, said.c_str());
  }
}

// A controller's setup records places, whatever is printed (BT-198): a Switch Pro's B is "south".
TEST(game_menu_controls_capture_stays_by_place) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  VirtualPad vp(true, "Switch Pro", 0x2009, 0x057e);
  Host host;
  const std::string file = tmp("user") + "/controls-place.toml";
  fs::remove(file);
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-place.toml");
  GameMenu m(std::move(h), {});
  to_controllers(m);
  down(m);  // the pad's SET UP
  enter(m);
  EXPECT(host.logged("controls: set up SWITCH PRO"));
  pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_SOUTH), pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_EAST);
  m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_LEFTX, 30000)), m.event(pad_axis(vp.id, SDL_GAMEPAD_AXIS_LEFTX, 0));
  pad_tap(m, vp.id, SDL_GAMEPAD_BUTTON_GUIDE);
  const std::string text = read_text(file);
  EXPECT(host.logged("controls: SWITCH PRO saved"));
  EXPECT(strings(text, "gamepad", "a") == std::vector<std::string>({"south"}) && strings(text, "gamepad", "b") == std::vector<std::string>({"east"}));
}

// BT-205: a button, a key, a click, a trigger or a stick used in the menu, a setup under way or not, leaves the game
// nothing held and nothing missed: what went down in the menu goes up there, and the next press arrives whole.
TEST(game_menu_a_setup_leaves_no_button_held) {
  Env env;
  env.set("RE_KIT_TEST", nullptr), env.set("RE_LAUNCHER", "2.2.0");
  NoRealPads np;
  VirtualPad one(true, "Pad One", 0x0051), two(true, "Pad Two", 0x0052);
  Host host;
  const std::string file = tmp("user") + "/controls-held.toml";
  fs::remove(file);
  MenuHooks h = host.hooks();
  h.controls = demo_controls(true, "controls-held.toml");
  GameMenu m(std::move(h), {});
  constexpr SDL_GamepadButton A = SDL_GAMEPAD_BUTTON_SOUTH, X = SDL_GAMEPAD_BUTTON_WEST;
  const auto mouse = [](bool d) {
    SDL_Event e{};
    e.type = d ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.type = static_cast<SDL_EventType>(e.type), e.button.button = SDL_BUTTON_RIGHT, e.button.down = d;
    return e;
  };
  const auto got = [&] {  // the presses, releases and axes the game was handed, and none after
    std::string s = pad_got(host);
    for (const SDL_Event& e : host.got) {
      if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) s += e.key.key == SDLK_K ? e.key.down ? " K+" : " K-" : "";
      if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) s += e.button.down ? " mouse+" : " mouse-";
      if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) s += " " + std::to_string(e.gaxis.value);
    }
    host.got.clear();
    return s;
  };
  for (const bool keyboard : {true, false}) {  // what is set up: the keyboard, or Pad One
    for (const SDL_JoystickID id : {one.id, two.id}) {
      const std::string name = std::string(keyboard ? "the keyboard's" : "Pad One's") + " setup, by " + (id == one.id ? "Pad One" : "Pad Two");
      host.log.clear();
      to_controllers(m);
      if (!keyboard) down(m);
      pad_tap(m, id, A);  // SET UP
      EXPECT(host.logged(keyboard ? "controls: set up KEYBOARD" : "controls: set up PAD ONE"));
      m.event(pad_button(id, X, true)), m.event(mouse(true)), m.event(key(true, SDLK_K, SDL_SCANCODE_K, SDL_KMOD_NONE));
      press_keys(m);  // the menu closes with the three held
      EXPECT(!m.is_open());
      got();
      m.event(pad_button(id, X, false)), m.event(mouse(false)), m.event(key(false, SDLK_K, SDL_SCANCODE_K, SDL_KMOD_NONE));
      const std::string held = got();
      pad_tap(m, id, A), pad_tap(m, id, X), m.event(mouse(true)), m.event(mouse(false)), tap(m, SDLK_K, SDL_SCANCODE_K);
      const std::string next = got();
      std::printf("  %s: let go after it closed: \"%s\"; the next presses: \"%s\"\n", name.c_str(), held.c_str(), next.c_str());
      EXPECT(held.empty() && next == "a+ a- x+ x- mouse+ mouse- K+ K-");
    }
  }
  // A release that never comes (let go in another window): the next press is whole all the same.
  press_keys(m), m.event(pad_button(one.id, X, true)), m.event(mouse(true)), press_keys(m), got();
  pad_tap(m, one.id, X), m.event(mouse(true)), m.event(mouse(false));
  const std::string lost = got();
  std::printf("  after a release that never came: \"%s\"\n", lost.c_str());
  EXPECT(lost == "x+ x- mouse+ mouse-");
  // A trigger held as the menu opens and let go in it; a stick pushed in it and held as it closes.
  m.event(pad_axis(one.id, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32000));
  EXPECT(got() == " 32000");
  press_keys(m);
  const std::string opened = got();
  m.event(pad_axis(one.id, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0)), m.event(pad_axis(one.id, SDL_GAMEPAD_AXIS_LEFTY, -20000));
  EXPECT(got().empty());
  press_keys(m);
  const std::string closed = got();
  std::printf("  a trigger held as it opens:%s; a stick held as it closes:%s\n", opened.c_str(), closed.c_str());
  EXPECT(opened == " 0" && closed == " -20000");
}

// CONFIGURE (BT-133): --setup --configure opens the settings alone in the kit's own window. The column is DISPLAY and
// RESET SETTINGS (no GAME FILES, UPDATES or the game's entries), it opens on DISPLAY, a choice is the game's choose,
// DONE (Esc) ends it with kSetupReady. Without display settings it opens on RESET SETTINGS. The status says it.
TEST(configure_shows_the_settings_alone_in_its_own_window) {
  EXPECT(rekit::sdl::serves_configure({"--configure"}) && !rekit::sdl::serves_configure({"--search"}) &&
         !rekit::sdl::serves_configure({}));
  rekit::Status st;
  st.game = "demo", st.configure = rekit::kServedConfigure;
  rekit::Status back;
  EXPECT(rekit::parse_status(rekit::status_json(st), &back) && back.configure == rekit::kServedConfigure);
  st.configure = 0;
  EXPECT(rekit::status_json(st).find("configure") == std::string::npos);
  Env env;
  env.set("RE_KIT_TEST", "1"), env.set("RE_LAUNCHER", nullptr);
  // DISPLAY's first choice, then ORIGINAL 4:3; back to the column, down to RESET SETTINGS, its RESET; then DONE.
  env.set("REKIT_CONFIGURE_KEYS", "Right,Down,Return,Left,Down,Right,Return,Up,Return,Escape");
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  std::error_code ec;
  fs::remove_all(tmp("configure"), ec);
  put(tmp("configure") + "/settings.cfg", "shape=0\n");
  int shape = 0;
  std::vector<std::string> said, log;
  auto hooks = [&] {
    MenuHooks h;
    h.title = "Demo Game";
    h.user_folder = tmp("configure");
    h.settings = {tmp("configure") + "/settings.cfg"};
    h.reset_settings = [&] { return said.push_back("reset"), true; };
    h.entries.push_back(MenuEntry{"Upgrades", [&] { said.push_back("pick"); }});
    h.restart_for_setup = [&] { said.push_back("restart"); };
    h.log = [&](const std::string& l) { log.push_back(l); };
    h.now_ms = [] { return uint64_t{0}; };
    return h;
  };
  MenuHooks h = hooks();
  h.display.push_back(DisplaySetting{"Screen shape", {"Fit my screen", "Original 4:3"}, [&shape] { return shape; },
                                     [&](int c) { return said.push_back("shape " + std::to_string(c)), shape = c, std::string("Takes effect when the game starts."); }});
  EXPECT(rekit::sdl::run_configure(std::move(h), {}) == rekit::kSetupReady);
  auto logged = [&log](const std::string& w) {
    for (const std::string& l : log)
      if (l.find(w) != std::string::npos) return true;
    return false;
  };
  EXPECT(shape == 1 && said == (std::vector<std::string>{"shape 1", "reset"}));
  EXPECT(logged("configure: the settings window opens (Demo Game settings)") && logged("menu: open (DISPLAY)") &&
         logged("menu: reset: done") && logged("menu: closed") && logged("configure: done"));
  EXPECT(!logged("menu: the splash") && !logged("menu: the corner"));
  // No display settings: it opens on RESET SETTINGS; Esc is DONE.
  log.clear(), said.clear();
  env.set("REKIT_CONFIGURE_KEYS", "Escape");
  EXPECT(rekit::sdl::run_configure(hooks(), {}) == rekit::kSetupReady);
  EXPECT(logged("menu: open (RESET SETTINGS)") && logged("configure: done") && said.empty());
  SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
}
