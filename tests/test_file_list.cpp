// The kit's own file list (DESIGN.md, The kit's own file list; BT-191): the list itself (src/sdl/file_list.h), its places
// and the USB search (rekit/places.h), and the setup screen with it, hidden on SDL's dummy driver. Every place is a
// stand-in in the tests' folder (REKIT_PLACES, set by the tests' main too): no real folder or drive is ever listed.
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#if !defined(_WIN32)
#include <unistd.h>
#endif

#include "../src/sdl/file_list.h"
#include "../src/sdl/setup_text.h"
#include "check.h"
#include "rekit/places.h"
#include "rekit/sdl/pickers.h"
#include "rekit/sdl/setup_screen.h"
#include "rekit/search.h"
#include "virtual_pad.h"

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using rekit::Place;
using rekit::sdl::Game;
using rekit::sdl::SetupOptions;
using rekit::sdl::SetupResult;
using rekit::sdl::detail::FileList;
using rekit::sdl::detail::ListFilter;
using rekit::sdl::detail::ListRow;

namespace {

fs::path tmp(const std::string& name) {
  const fs::path p = fs::path(REKIT_TEST_TMP) / "file-list" / name;
  std::error_code ec;
  fs::remove_all(p, ec);
  fs::create_directories(p);
  return p;
}
void put(const fs::path& p, const std::string& bytes) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << bytes;
  fs::last_write_time(p, fs::file_time_type::clock::now() - 1h);  // not one still being copied
}
std::string read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
std::string joined(const FileList& l) {
  std::string s;
  for (const ListRow& r : l.rows()) s += (s.empty() ? "" : ", ") + r.name;
  return s;
}
// The list ticked until `what` holds, at most 10 s.
bool until(FileList& l, const std::function<bool()>& what) {
  for (int i = 0; i < 5000; ++i) {
    l.tick();
    if (what()) return true;
    std::this_thread::sleep_for(2ms);
  }
  std::printf("  the list never got there: %s [%s] %s\n", l.where().c_str(), joined(l).c_str(), l.says().c_str());
  return false;
}
bool open_row(FileList& l, const std::string& name) {
  for (size_t i = 0; i < l.rows().size(); ++i)
    if (l.rows()[i].name == name) {
      fs::path none;
      l.select(static_cast<int>(i));
      return !l.press(&none) && until(l, [&] { return !l.waiting(); });
    }
  return false;
}
FileList::Ask one(const fs::path& p, bool drive = false) {
  return [p, drive](bool) { return std::vector<Place>{{"Place", p, drive, drive}}; };
}

struct ProcessEnv {
  std::string name, was;
  bool had;
  ProcessEnv(const char* n, const std::string& v) : name(n), had(std::getenv(n) != nullptr) {
    if (had) was = std::getenv(n);
    raw(v.c_str());
  }
  void raw(const char* v) {
#if defined(_WIN32)
    _putenv_s(name.c_str(), v ? v : "");
#else
    if (v) setenv(name.c_str(), v, 1);
    else unsetenv(name.c_str());
#endif
  }
  ~ProcessEnv() { raw(had ? was.c_str() : nullptr); }
};
struct SdlEnv {
  std::vector<std::string> names;
  void set(const char* n, const std::string& v) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), n, v.c_str(), true);
    names.push_back(n);
  }
  ~SdlEnv() {
    for (const std::string& n : names) SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), n.c_str());
  }
};

// A setup screen run with a player's hands on another thread: they wait for a line of its log, then press.
struct Hands {
  std::mutex m;
  std::vector<std::string> log;
  size_t seen = 0;
  std::atomic<bool> ok{true}, over{false};
  SDL_Joystick* js = nullptr;
  int installs = 0, pickers = 0;
  std::string out;

  // The next line, after the last one waited for, that begins with `head`.
  bool wait(const std::string& head) {
    for (int i = 0; i < 5000 && ok && !over; ++i) {
      {
        std::lock_guard<std::mutex> g(m);
        for (; seen < log.size(); ++seen)
          if (log[seen].rfind(head, 0) == 0) return ++seen, true;
      }
      std::this_thread::sleep_for(2ms);
    }
    if (ok) std::printf("  never came: %s\n", head.c_str());
    return ok = false;
  }
  void pad(int button) {
    if (!ok) return;
    for (const bool down : {true, false}) {
      SDL_SetJoystickVirtualButton(js, button, down);
      std::this_thread::sleep_for(40ms);
    }
  }
  void stick(Sint16 y, std::chrono::milliseconds held) {
    if (!ok) return;
    SDL_SetJoystickVirtualAxis(js, SDL_GAMEPAD_AXIS_LEFTY, y);
    std::this_thread::sleep_for(held);
    SDL_SetJoystickVirtualAxis(js, SDL_GAMEPAD_AXIS_LEFTY, 0);
    std::this_thread::sleep_for(40ms);
  }
  static void key(SDL_Keycode k) {
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN, e.key.key = k, e.key.down = true;
    SDL_PushEvent(&e);
    std::this_thread::sleep_for(20ms);
  }
  static void quit() {
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
  }
  int count(const std::string& head) const {
    return static_cast<int>(std::count_if(log.begin(), log.end(), [&](const std::string& l) { return l.rfind(head, 0) == 0; }));
  }
  void dump() const {
    for (const std::string& l : log) std::printf("    | %s\n", l.c_str());
  }
};
constexpr int kDown = SDL_GAMEPAD_BUTTON_DPAD_DOWN, kA = SDL_GAMEPAD_BUTTON_SOUTH, kB = SDL_GAMEPAD_BUTTON_EAST;

Game demo(Hands& h, bool list = true) {
  Game g;
  g.id = "demo", g.title = "Demo Game", g.folder_key = "demo", g.folder_name = "Demo Game", g.program = "DEMO.EXE";
  g.rules.clues.push_back({rekit::Clue::kInstall, "demo.dat", 1u << 20, [](const std::vector<uint8_t>& b) {
                             rekit::Identity id;
                             if (std::string(b.begin(), b.end()).rfind("DEMO", 0) == 0) id.game = "demo", id.version = "2", id.rank = 5;
                             else id.why = "not the demo's";
                             return id;
                           }});
  g.rules.programs = {"demo.exe"};
  g.search = [] { return std::string(); };
  g.file_list.on = list;
  g.install = [&h](const rekit::Found& f, const std::string& out, const std::string&, const rekit::sdl::ProgressFn&) {
    ++h.installs, h.out = out;
    rekit::sdl::InstallResult r;
    std::error_code ec;
    fs::create_directories(out, ec);
    if (fs::is_directory(f.path, ec)) fs::copy_file(fs::path(f.path) / "demo.dat", fs::path(out) / "demo.dat", ec);
    else fs::copy_file(f.path, fs::path(out) / "demo.dat", ec);
    r.ok = !ec, r.install_dir = out;
    return r;
  };
  return g;
}

// `hands` runs on its own thread; the run ends with it (or when the setup does). `desktop`: the system's file window can
// be shown; a stand-in counts the times it is asked for, `fails`: answered as one that couldn't open.
SetupResult go(Hands& h, const Game& g, const fs::path& user, const std::function<void()>& hands, bool desktop = false,
               bool fails = false, const std::string& look = "",
               const rekit_test::Printed& kind = {"A test's pad", 0x7e57, 0x0191, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, "A", "B"}) {
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  rekit_test::NoRealPads none;
  rekit_test::VirtualPad pad(true, kind.name, kind.product, kind.vendor);
  h.js = SDL_OpenJoystick(pad.id);
  SdlEnv env;
  env.set("REKIT_SETUP_PADS", "1");
  const auto keep_open = rekit::sdl::picker_opener();
  const auto keep_possible = rekit::sdl::picker_possible();
  rekit::sdl::picker_opener() = [&h, fails](const rekit::sdl::PickerAsk& a) {
    static const char* const kNone[] = {"", nullptr};  // a cancel as zenity's comes through SDL
    ++h.pickers, a.done(a.user, fails ? nullptr : kNone, -1);
  };
  rekit::sdl::picker_possible() = [desktop] { return desktop; };
  SetupOptions o;
  o.user_folder = user.string(), o.default_out = (user / "install").string(), o.hidden = true, o.look_first = look;
  o.program_dir = (user.parent_path() / "program").string();
  o.log = [&h](const std::string& l) {
    std::lock_guard<std::mutex> g2(h.m);
    h.log.push_back(l);
  };
  std::thread t([&] {
    hands();
    if (!h.over) h.quit();
  });
  const SetupResult r = rekit::sdl::run_setup(g, rekit::sdl::Theme{}, o);
  h.over = true;
  t.join();
  SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
  SDL_CloseJoystick(h.js);
  rekit::sdl::picker_opener() = keep_open;
  rekit::sdl::picker_possible() = keep_possible;
  if (const char* v = SDL_getenv("REKIT_SETUP_TEST_LOG"); !h.ok || (v && *v)) h.dump();
  return r;
}

}  // namespace

// Nothing set up, no desktop, and only a controller: PICK A FILE opens the list; the wrong copy is refused with its
// reason and the list stays where it was; the right one is installed.
TEST(file_list_from_nothing_to_ready_with_only_a_controller) {
  const fs::path root = tmp("ready");
  fs::create_directories(root / "places" / "home");
  const fs::path in = root / "places" / "downloads";
  put(in / "Other game" / "DEMO.EXE", "MZ"), put(in / "Other game" / "demo.dat", "JUNK");
  put(in / "The game" / "DEMO.EXE", "MZ"), put(in / "The game" / "demo.dat", "DEMO v2"), put(in / "The game" / "readme.txt", "x");
  put(root / "places" / "drives" / "STICK" / "photo.jpg", "x");
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  Hands h;
  const SetupResult r = go(h, demo(h), root / "user", [&h] {
    h.wait("status No copy of Demo Game was found");
    h.pad(kDown), h.wait("focus PICK A FILE"), h.pad(kA);
    h.wait("screen list: BACK, CLOSE"), h.wait("list places: Home, Downloads, STICK");
    h.stick(32767, 100ms), h.wait("focus Downloads"), h.pad(kA);
    h.wait("list "), h.wait("list "), h.pad(kA);                                // into "Other game"
    h.wait("list "), h.wait("list "), h.pad(kA);                                // its DEMO.EXE
    h.wait("status No copy of Demo Game was found in DEMO.EXE. demo.dat: not the demo's."), h.wait("list ");
    h.pad(kB), h.wait("list "), h.pad(kDown), h.wait("focus The game"), h.pad(kA);
    h.wait("list "), h.wait("list "), h.pad(kA);
    h.wait("screen confirm"), h.pad(kDown), h.pad(kDown), h.wait("focus INSTALL"), h.pad(kA);
    for (int i = 0; i < 2500 && !h.over; ++i) std::this_thread::sleep_for(2ms);
  });
  EXPECT(h.ok && r.exit == rekit::kSetupReady && h.installs == 1 && h.pickers == 0);
  EXPECT(read(root / "user" / "install" / "demo.dat") == "DEMO v2");
  const auto line = [&](const fs::path& at, const std::string& names) { return h.count("list " + at.string() + ": " + names); };
  EXPECT(line(in, "Other game, The game") >= 2);       // before, and again on the way back
  EXPECT(line(in / "Other game", "DEMO.EXE") >= 2);    // before, and again with the reason
  EXPECT(line(in / "The game", "DEMO.EXE") >= 1);      // readme.txt isn't shown
}

// The first start's search still at work: the controller opens the list from the small window, and the search's end is
// shown once the list is closed.
TEST(file_list_opens_while_the_search_goes_on) {
  const fs::path root = tmp("looking");
  put(root / "places" / "downloads" / "The game" / "DEMO.EXE", "MZ");
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  Hands h;
  Game g = demo(h);
  g.search = [] { return std::this_thread::sleep_for(1500ms), std::string(); };
  const SetupResult r = go(h, g, root / "user", [&h] {
    h.wait("screen looking: PICK A FILE, QUIT"), h.wait("search: looking");
    h.pad(kDown), h.wait("focus PICK A FILE"), h.pad(kA);
    h.wait("screen list: BACK, CLOSE");
    std::this_thread::sleep_for(2000ms);
    if (h.count("search: none") != 0) h.ok = false;
    h.pad(kB), h.wait("search: none"), h.wait("status No copy of Demo Game was found on this computer.");
    h.pad(kB);
    for (int i = 0; i < 1000 && !h.over; ++i) std::this_thread::sleep_for(2ms);
  });
  EXPECT(h.ok && r.exit == rekit::kSetupCancelled && h.installs == 0 && h.pickers == 0);
}

// When it opens: never for a game that didn't turn it on; else after a controller, after a window that failed, and with
// no desktop. The keyboard on a desktop gets the system's window.
TEST(file_list_opens_only_where_the_systems_window_is_no_use) {
  const fs::path root = tmp("when");
  fs::create_directories(root / "places" / "home");
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  struct Case {
    const char* name;
    bool on, pad, desktop, fails;
    int pickers, lists;
  };
  for (const Case& c : {Case{"off, a controller, no desktop", false, true, false, false, 1, 0}, Case{"off, the window fails", false, false, true, true, 1, 0},
                        Case{"keys on a desktop", true, false, true, false, 1, 0}, Case{"a controller on a desktop", true, true, true, false, 0, 1},
                        Case{"keys, the window fails", true, false, true, true, 1, 1}, Case{"keys, no desktop", true, false, false, false, 0, 1}}) {
    Hands h;
    go(h, demo(h, c.on), root / "user", [&] {
      h.wait("status No copy");
      if (c.pad) h.pad(kDown), h.pad(kA);
      else h.key(SDLK_DOWN), h.key(SDLK_RETURN);
      if (c.lists > 0) h.wait("list places: Home"), c.pad ? h.pad(kB) : h.key(SDLK_ESCAPE), h.wait("screen files");
      else h.wait("the picker answered"), std::this_thread::sleep_for(60ms);
    }, c.desktop, c.fails);
    const bool right = h.ok && h.pickers == c.pickers && h.count("screen list") == c.lists;
    if (!right) std::printf("  %s: %d pickers, %d lists\n", c.name, h.pickers, h.count("screen list")), h.dump();
    EXPECT(right);
    EXPECT(h.count("status The system's own file window can't open here") == (c.on && c.fails ? 1 : 0));
    EXPECT(h.count("the picker answered (cancelled)") == (c.pickers > 0 && !c.fails ? 1 : 0) && h.count("work: ") == 0);
  }
}

// BT-198: what accepts and goes back in the list is what the controller has printed so, and its hint names those two.
TEST(file_list_goes_by_the_letters_printed) {
  const fs::path root = tmp("letters");
  fs::create_directories(root / "places" / "home" / "Games");
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  for (const rekit_test::Printed& p : rekit_test::kPrinted) {
    Hands h;
    const std::string hint = *p.a ? std::string("hint ") + p.a + ", " + p.b : "hint THE BOTTOM BUTTON, THE RIGHT BUTTON";
    go(h, demo(h), root / "user", [&] {
      h.wait("status No copy"), h.pad(kDown), h.wait("focus PICK A FILE"), h.pad(p.accept);
      h.wait("list places: Home"), h.wait(hint), h.pad(p.accept), h.wait("list " + (root / "places" / "home").string() + ": Games");
      h.pad(p.back), h.wait("list places: Home"), h.pad(p.back), h.wait("screen files");
    }, false, false, "", p);
    std::printf("  %s: %s\n", p.name, h.ok ? hint.c_str() : "failed");
    EXPECT(h.ok && h.count("hint ") == 1 && h.count("work: ") == 0);
  }
}

// BT-197 with any controller: a game file from the list, COPY IT INSTEAD, then INSTALL; and used where it is.
TEST(file_list_a_file_used_where_it_is_or_copied_instead) {
  const fs::path root = tmp("own-file"), at = root / "places" / "home" / "game.dump";
  put(at, "DEMO v2");
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  for (const rekit_test::Printed& p : rekit_test::kPrinted)
    for (const bool copy : {true, false}) {
      Hands h;
      Game g = demo(h);
      g.file_in_place = true, g.file_list.extensions = {".dump"}, g.rules.reader_extensions = {".dump"};
      g.rules.readers.push_back([](const std::string& path, const rekit::SourceRules&, rekit::Found* f, std::string*) {
        if (read(path).rfind("DEMO", 0) != 0) return false;
        return f->kind = rekit::Found::kDisc, f->game = "demo", f->version = "2", f->rank = 3, f->path = path, f->on_disk = true;
      });
      const fs::path user = root / (std::string(p.name) + (copy ? " copy" : " in place"));
      const SetupResult r = go(h, g, user, [&] {
        h.wait("status No copy"), h.pad(kDown), h.wait("focus PICK A FILE"), h.pad(p.accept);
        h.wait("list places: Home"), h.pad(p.accept), h.wait("list " + at.parent_path().string() + ": game.dump"), h.pad(p.accept);
        h.wait("screen confirm: game.dump, USE THIS FILE, COPY IT INSTEAD, BACK");
        h.pad(kDown), h.pad(kDown), h.wait("focus USE THIS FILE");
        if (copy) {
          h.pad(kDown), h.wait("focus COPY IT INSTEAD"), h.pad(p.accept), h.wait("screen confirm: game.dump, INSTALL, CHANGE FOLDER, BACK");
          h.pad(kDown), h.pad(kDown), h.wait("focus INSTALL");
        }
        h.pad(p.accept);
        for (int i = 0; i < 2500 && !h.over; ++i) std::this_thread::sleep_for(2ms);
      }, false, false, "", p);
      EXPECT(h.ok && r.exit == rekit::kSetupReady && h.installs == (copy ? 1 : 0));
      EXPECT(r.install_dir == (copy ? user / "install" : at).string() && read(at) == "DEMO v2");
      if (!h.ok) return std::printf("  stopped at %s\n", p.name), void();  // each one that fails waits 10 s and more
    }
}

// CHANGE FOLDER by the list: a folder picked with USE THIS FOLDER; no files are shown.
TEST(file_list_picks_the_folder_the_game_goes_in) {
  const fs::path root = tmp("folder");
  put(root / "places" / "drives" / "STICK" / "Games" / "someone.zip", "x");
  put(root / "copy" / "demo.dat", "DEMO v2");
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  Hands h;
  const SetupResult r = go(h, demo(h), root / "user", [&h] {
    h.wait("screen confirm: copy, INSTALL, CHANGE FOLDER"), h.pad(kDown), h.pad(kDown), h.pad(kDown), h.wait("focus CHANGE FOLDER"), h.pad(kA);
    h.wait("list places: STICK"), h.pad(kA), h.wait("list "), h.wait("list "), h.pad(kDown), h.wait("focus Games"), h.pad(kA);
    h.wait("list "), h.wait("list "), h.pad(kA), h.wait("Demo Game goes into"), h.wait("screen confirm");
    h.pad(kDown), h.pad(kDown), h.pad(kA);
    for (int i = 0; i < 2500 && !h.over; ++i) std::this_thread::sleep_for(2ms);
  }, false, false, (root / "copy").string());
  const fs::path into = root / "places" / "drives" / "STICK" / "Games" / "Demo Game" / "install";
  EXPECT(h.ok && r.exit == rekit::kSetupReady && fs::path(h.out) == into && fs::exists(into / "demo.dat"));
  EXPECT(h.count("list " + (root / "places" / "drives" / "STICK" / "Games").string() + ": USE THIS FOLDER") >= 1);
  EXPECT(h.count("list ") > 0 && std::none_of(h.log.begin(), h.log.end(), [](const std::string& l) { return l.find("someone.zip") != std::string::npos; }));
}

// A file still being copied when it is picked: waited for, then used; never refused.
TEST(file_list_waits_for_a_file_still_being_copied) {
  const fs::path root = tmp("copying");
  const fs::path file = root / "places" / "downloads" / "game.dmp";
  put(file, "WH");
  fs::last_write_time(file, fs::file_time_type::clock::now());
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  Hands h;
  Game g = demo(h);
  g.file_list.extensions = {"dmp"};
  g.find = [](const std::string& path, rekit::Found* f) {
    if (read(path) != "WHOLE") return false;
    return f->kind = rekit::Found::kInstall, f->game = "demo", f->version = "2", true;
  };
  std::atomic<bool> written{false};
  go(h, g, root / "user", [&] {
    h.wait("status No copy"), h.pad(kDown), h.pad(kA), h.wait("list places: Downloads"), h.pad(kA), h.wait("list "), h.wait("list ");
    h.pad(kA), h.wait("work: LOOKING AT YOUR GAME");
    for (const char* more : {"O", "L", "E"}) {
      std::this_thread::sleep_for(700ms);
      std::ofstream(file, std::ios::binary | std::ios::app) << more;
    }
    written = true;
    h.wait("screen confirm: game.dmp");
  });
  EXPECT(h.ok && written && h.count("status No copy of Demo Game was found in") == 0);
}

// The wait itself: an old file and one that is gone aren't waited for; a growing one until it stands still; a stop.
TEST(file_list_wait_settled) {
  using rekit::sdl::detail::Settle;
  using rekit::sdl::detail::wait_settled;
  const fs::path dir = tmp("settle"), file = dir / "a.iso";
  const auto on = [](uint64_t) { return true; };
  put(file, "x");
  const auto t0 = std::chrono::steady_clock::now();
  EXPECT(wait_settled(file, on) && wait_settled(dir / "gone.iso", on) && wait_settled(dir, on));
  EXPECT(std::chrono::steady_clock::now() - t0 < 1s);
  fs::last_write_time(file, fs::file_time_type::clock::now());
  EXPECT(!wait_settled(file, [](uint64_t) { return false; }));
  std::thread copy([&] {
    for (int i = 0; i < 8; ++i) std::this_thread::sleep_for(100ms), std::ofstream(file, std::ios::binary | std::ios::app) << "x";
  });
  uint64_t size = 0;
  EXPECT(wait_settled(file, [&](uint64_t s) { return size = s, true; }, Settle{400ms, 10s, 30s}) && size == 9);
  copy.join();
#if defined(_WIN32)
  // Its size and time long set (as Explorer's copy does at the end), yet still open for writing.
  std::FILE* f = _wfopen(file.c_str(), L"r+b");
  fs::last_write_time(file, fs::file_time_type::clock::now() - 1h);
  int asked = 0;
  EXPECT(f && !wait_settled(file, [&](uint64_t) { return ++asked < 5; }) && asked == 5);
  if (f) std::fclose(f);
#endif
  put(dir / "disc.cue", "x"), put(dir / "disc.bin", "x");
  EXPECT(rekit::sdl::detail::picked_files(dir / "disc.cue") == (std::vector<fs::path>{dir / "disc.cue", dir / "disc.bin"}));
  EXPECT(rekit::sdl::detail::picked_files(file).size() == 1);
}

// 5,000 files: all there in order, only the kinds asked for; read on another thread.
TEST(file_list_a_folder_with_thousands_of_files) {
  const fs::path dir = tmp("many");
  for (int i = 0; i < 5000; ++i) {
    char name[32];
    std::snprintf(name, sizeof name, "Game %04d.%s", i, i % 10 == 0 ? "txt" : "ISO");
    std::ofstream(dir / name) << "x";
  }
  fs::create_directories(dir / "zz folder");
  put(dir / ".hidden.iso", "x");
  FileList l;
  l.open({false, {".iso"}, {"game 0010.txt"}}, one(dir));
  EXPECT(until(l, [&] { return l.rows().size() == 1; }) && open_row(l, "Place"));
  EXPECT(l.rows().size() == 4502 && l.rows()[0].name == "zz folder" && l.rows()[1].name == "Game 0001.ISO" && l.rows()[10].name == "Game 0010.txt");
  l.move(1000000);
  EXPECT(l.at() == 4501 && l.rows().back().name == "Game 4999.ISO" && l.rows().back().size == 1);
  fs::path got;
  EXPECT(l.press(&got) && got == dir / "Game 4999.ISO");
  EXPECT(l.back() && l.where().empty() && !l.back());
}

// A drive that doesn't answer: every call comes straight back, the list says so, going back works, and another place
// opens. A drive whose name can't be read holds back neither Home nor Downloads.
TEST(file_list_a_drive_that_does_not_answer) {
  const fs::path good = tmp("answers"), dead = tmp("dead");
  put(good / "a.iso", "x"), put(dead / "b.iso", "x");
  struct Gate {
    std::mutex m;
  };
  const auto gate = std::make_shared<Gate>();  // held while the drive is "dead"
  std::unique_lock<std::mutex> closed(gate->m);
  rekit::sdl::detail::before_read() = [gate, dead](const fs::path& p) {
    if (p == dead) std::lock_guard<std::mutex> g(gate->m);
  };
  FileList l;
  l.open({}, [=](bool drives) {
    std::vector<Place> p = {{"Good", good}, {"Dead", dead}};
    if (drives) std::lock_guard<std::mutex> g(gate->m);
    return p;
  });
  EXPECT(until(l, [&] { return l.rows().size() == 2; }));
  const auto t0 = std::chrono::steady_clock::now();
  fs::path none;
  l.select(1);
  EXPECT(!l.press(&none) && l.waiting() && l.rows().empty());
  l.tick();
  EXPECT(l.says().empty());
  l.tick(FileList::Clock::now() + 6s);
  EXPECT(l.says().rfind("Dead isn't answering", 0) == 0 && l.waiting());
  EXPECT(l.back() && l.says().empty() && l.rows().size() == 2 && l.at() == 1);
  EXPECT(std::chrono::steady_clock::now() - t0 < 1s);
  EXPECT(open_row(l, "Good") && joined(l) == "a.iso");
  closed.unlock();
  EXPECT(l.back() && open_row(l, "Dead") && joined(l) == "b.iso");
  rekit::sdl::detail::before_read() = nullptr;
}

// A drive plugged in shows by itself, the row chosen staying chosen; one taken out while it is open leads back to the
// places, saying so. A folder that changes is read again.
TEST(file_list_a_drive_comes_and_goes) {
  const fs::path root = tmp("plug");
  put(root / "home" / "x" / "a.iso", "x");
  fs::create_directories(root / "downloads");
  ProcessEnv places("REKIT_PLACES", root.string());
  FileList l;
  l.open({});
  EXPECT(until(l, [&] { return joined(l) == "Home, Downloads"; }));
  l.select(1);
  put(root / "drives" / "STICK" / "b.iso", "x");
  EXPECT(until(l, [&] { return joined(l) == "Home, Downloads, STICK"; }) && l.at() == 1);
  EXPECT(open_row(l, "STICK") && joined(l) == "b.iso");
  put(root / "drives" / "STICK" / "a.iso", "x");
  EXPECT(until(l, [&] { return joined(l) == "a.iso, b.iso"; }) && l.at() == 1);
  fs::remove_all(root / "drives" / "STICK");
  EXPECT(until(l, [&] { return l.where().empty(); }) && joined(l).rfind("Home, Downloads", 0) == 0);
  EXPECT(l.says() == "STICK was taken out." || l.says() == "STICK can't be read any more. If it was taken out, put it back in.");
}

#if !defined(_WIN32)
// Links: one that leads back to a folder it is in goes back there, one round in a ring isn't shown, one to a file is.
TEST(file_list_links_that_loop) {
  const fs::path dir = tmp("links");
  put(dir / "in" / "a.iso", "x");
  fs::create_directory_symlink(dir, dir / "in" / "up");
  fs::create_symlink(dir / "in" / "ring2", dir / "in" / "ring1");
  fs::create_symlink(dir / "in" / "ring1", dir / "in" / "ring2");
  fs::create_symlink(dir / "in" / "a.iso", dir / "in" / "link.iso");
  FileList l;
  l.open({}, one(dir));
  EXPECT(until(l, [&] { return !l.rows().empty(); }) && open_row(l, "Place") && open_row(l, "in"));
  EXPECT(joined(l) == "up, a.iso, link.iso");
  EXPECT(open_row(l, "up") && l.where() == dir.string() && joined(l) == "in" && l.says() == "up leads back to this folder.");
  EXPECT(l.back() && l.where().empty());
}

TEST(file_list_a_folder_that_can_not_be_read) {
  if (geteuid() == 0) return;  // root reads everything
  const fs::path dir = tmp("locked");
  fs::create_directories(dir / "mine");
  fs::permissions(dir / "mine", fs::perms::none);
  FileList l;
  l.open({}, one(dir));
  EXPECT(until(l, [&] { return !l.rows().empty(); }) && open_row(l, "Place") && open_row(l, "mine"));
  EXPECT(l.where() == dir.string() && joined(l) == "mine" && l.says() == "mine can't be opened: this account isn't allowed to read it.");
  fs::permissions(dir / "mine", fs::perms::owner_all);
}
#endif

// Names in any alphabet: listed as they are, picked, and drawn with this system's fonts where the kit's has no letters.
TEST(file_list_names_in_any_alphabet) {
  const fs::path dir = tmp("names");
  const std::u8string folder = u8"ゲーム", file = u8"Игра 게임 游戏.iso";
  fs::create_directories(dir / fs::path(folder));
  std::ofstream(dir / fs::path(folder) / fs::path(file)) << "x";
  const auto text = [](const std::u8string& s) { return std::string(s.begin(), s.end()); };
  FileList l;
  l.open({false, {".iso"}, {}}, one(dir));
  EXPECT(until(l, [&] { return !l.rows().empty(); }) && open_row(l, "Place") && open_row(l, text(folder)));
  EXPECT(joined(l) == text(file));
  fs::path got;
  EXPECT(l.press(&got) && fs::exists(got));

  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  SDL_Surface* s = SDL_CreateSurface(80, 40, SDL_PIXELFORMAT_ARGB8888);
  SDL_Renderer* r = SDL_CreateSoftwareRenderer(s);
  rekit::sdl::detail::Text t;
  const std::vector<unsigned char> font = rekit::sdl::theme_font(rekit::sdl::Theme{}, true);
  EXPECT(r && t.open_memory(font.data(), font.size()));
  const auto drawn = [&](const std::u8string& letter) {
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255), SDL_RenderClear(r);
    t.draw(r, text(letter), 24, SDL_Color{255, 255, 255, 255}, 10, 20, -1);
    SDL_RenderPresent(r);
    return std::string(static_cast<const char*>(s->pixels), static_cast<size_t>(s->pitch) * 40);
  };
  std::error_code ec;
  const std::vector<std::string> others = rekit::sdl::detail::other_fonts();
  const bool any = std::any_of(others.begin(), others.end(), [&](const std::string& f) { return fs::is_regular_file(f, ec); });
  if (any) EXPECT(drawn(u8"И") != drawn(u8"Ж"));  // two letters the kit's font lacks: not the same empty box
  else std::printf("  none of the other fonts is on this computer: only the names checked\n");
#if defined(__APPLE__) || defined(_WIN32)
  EXPECT(any && drawn(u8"ゲ") != drawn(u8"戏") && drawn(u8"ゲ") != drawn(u8""));
#endif
  t.forget();
  SDL_DestroyRenderer(r), SDL_DestroySurface(s);
}

// The search before anyone is asked also looks on USB drives, top and one folder down, by the same names; on the Mac it
// doesn't, as macOS would ask the player. The drives of a test run are the stand-in's, or none.
TEST(search_looks_on_usb_drives) {
  const fs::path root = tmp("usb");
  put(root / "drives" / "STICK" / "Games" / "demo.iso", "x"), put(root / "drives" / "STICK" / "Games" / "holiday.iso", "x");
  put(root / "drives" / "STICK" / "a" / "b" / "demo.iso", "x");
  ProcessEnv places("REKIT_PLACES", root.string());
  ProcessEnv test("RE_KIT_TEST", "1");
  ProcessEnv home("REKIT_SEARCH_HOME", (root / "nobody").string());
  rekit::SearchHints h;
  h.known_files = {{"demo.iso", 0}};
  EXPECT(rekit::download_candidates(h).empty());  // not asked for: as before
  h.scan_usb = true;
  const std::vector<std::string> got = rekit::download_candidates(h);
#if defined(__APPLE__)
  EXPECT(got.empty() && rekit::usb_places().empty());
#else
  EXPECT(got.size() == 1 && fs::path(got[0]) == root / "drives" / "STICK" / "Games" / "demo.iso");
  EXPECT(rekit::find_download(h, [](const std::string&) { return true; }) == (got.empty() ? "" : got[0]));
#endif
  EXPECT(rekit::download_candidates(h, (root / "nobody").string()).empty());  // a given home: only that
  places.raw(nullptr);
  EXPECT(rekit::list_places().empty() && rekit::usb_places().empty());
}

#if !defined(_WIN32)
TEST(places_from_linuxs_mount_table) {
  const std::vector<Place> p = rekit::mounted_places(
      "22 1 8:2 / / rw,relatime shared:1 - ext4 /dev/sda2 rw\n"
      "90 22 8:17 / /media/me/MY\\040STICK rw,nosuid shared:50 - vfat /dev/sdb1 rw\n"
      "91 22 8:33 / /run/media/me/\\303\\211t\\303\\251 rw - exfat /dev/sdc1 rw\n"
      "92 22 0:50 / /mnt/nas rw - cifs //server/games rw\n"
      "93 22 8:49 / /home rw - ext4 /dev/sdd1 rw\n"
      "94 22 0:51 / /mnt/system rw - tmpfs none rw\n"
      "95 94 8:65 / /mnt/system/disk ro - ext4 /dev/sde1 rw\n"
      "96 92 0:52 / /mnt/nas/more rw - cifs //server/more rw\n"
      "a line that is cut\n");
  EXPECT(p.size() == 3);
  if (p.size() != 3) return;
  EXPECT(p[0].name == "MY STICK" && p[0].path == fs::path("/media/me/MY STICK") && p[0].drive && p[0].usb);
  EXPECT(p[1].name == "\xC3\x89t\xC3\xA9" && p[1].usb);
  EXPECT(p[2].name == "nas" && p[2].drive && !p[2].usb);
}
#endif

// Review pictures: with REKIT_SETUP_TEST_SHOTS=<folder> the list's screens are saved there.
TEST(file_list_review_shots) {
  const char* to = SDL_getenv("REKIT_SETUP_TEST_SHOTS");
  if (!to || !*to) return;
  const fs::path root = tmp("Demo");
  const fs::path in = root / "places" / "downloads";
  fs::create_directories(root / "places" / "home");
  put(root / "places" / "drives" / "USB STICK" / "readme.txt", "x");
  for (const char* n : {"Mods", "Old games", "Photos", "Work"}) fs::create_directories(in / n);
  put(in / "Another game" / "DEMO.EXE", "MZ"), put(in / "Another game" / "demo.dat", "JUNK");
  for (const char* n : {"Demo Game (disc 1).zip", "Demo Game (disc 2).zip", "a very long name of a download that somebody once made, with every detail in it, and then one more detail (Europe).zip"})
    put(in / n, std::string(1400000, 'x'));
  for (const std::u8string& n : {std::u8string(u8"ゲーム ディスク.zip"), std::u8string(u8"Игра и диск.zip"), std::u8string(u8"게임 디스크.zip"), std::u8string(u8"游戏光盘.zip")})
    std::ofstream(in / fs::path(n)) << std::string(700000, 'x');
  ProcessEnv places("REKIT_PLACES", (root / "places").string());
  struct Shot {
    const char *name, *nav;
    bool pad;
  };
  for (const Shot& s : {Shot{"list-1-places", "next,press,next", true}, Shot{"list-2-downloads", "next,press,next,press,next,next,next,next,next,next,next,next", true},
                        Shot{"list-3-refused", "next,press,next,press,press,press", true}, Shot{"list-4-folder", "next,next,press,next,press", false}}) {
    Hands h;
    SdlEnv env;
    env.set("REKIT_SETUP_NAV", s.nav), env.set("REKIT_SETUP_FRAMES", "150"), env.set("REKIT_SETUP_SHOT", (fs::path(to) / (std::string(s.name) + ".bmp")).string());
    go(h, demo(h), root / "user", [&] {
      if (s.pad) h.wait("screen files"), h.pad(SDL_GAMEPAD_BUTTON_GUIDE);
      for (int i = 0; i < 5000 && !h.over; ++i) std::this_thread::sleep_for(2ms);
    });
    EXPECT(h.count("shot ") == 1);
  }
}
