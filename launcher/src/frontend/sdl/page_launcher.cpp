#include "frontend/sdl/page_launcher.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <objc/message.h>
#include <objc/runtime.h>
#endif

#include "app/parts.h"
#include "frontend/sdl/crash_report.h"
#include "frontend/sdl/file_ask.h"
#include "frontend/sdl/key_names.h"
#include "frontend/sdl/launcher_settings.h"
#include "frontend/sdl/one_window.h"
#include "frontend/sdl/pad_input.h"
#include "frontend/sdl/plain_box.h"
#include "frontend/sdl/sdl_focus.h"
#include "frontend/sdl/sdl_quit.h"
#include "frontend/sdl/sdl_update.h"
#include "frontend/sdl/small_update.h"
#include "frontend/sdl/setup_pads.h"
#include "rekit/portable.h"
#include "window/check.h"
#include "window/window.h"

namespace sdlfe {
namespace {

using namespace app;

constexpr int kBusyMs = 50;     // App::idle_ms() while anything works
constexpr int kFillMs = 100;    // the page gets a job's progress
constexpr int kLookMs = 1000;   // and what another launcher changed
constexpr int kComeMs = 200;    // the locks' folder read, for another start's wish
constexpr int kPadMs = 16;      // the controllers' events don't end the window's wait
constexpr char kDropWords[] = "Let go to show the launcher this file or folder";

#if defined(_WIN32)
constexpr char kWindowName[] = "launcher-window.exe";
#elif defined(__APPLE__)
constexpr char kWindowName[] = "launcher-window.dylib";
#else
constexpr char kWindowName[] = "launcher-window";
#endif

// The window's program: with the launcher's own files, else where a development build has it.
std::string window_program(const std::string& program_dir) {
  if (const char* given = sdlfe::family::sdl_env("LAUNCHER_WINDOW")) return given;  // checks
  std::error_code ec;
#if defined(__APPLE__)
  const fs::path packed = fs::u8path(program_dir).parent_path() / "Frameworks" / kWindowName;
#else
  const fs::path packed = fs::u8path(program_dir) / REKIT_WINDOW_CHROMIUM / kWindowName;
#endif
#ifdef REKIT_LAUNCHER_WINDOW_DIR
  if (!fs::exists(packed, ec)) {
#if defined(__APPLE__)
    return (fs::u8path(REKIT_LAUNCHER_WINDOW_DIR) / kWindowName).u8string();
#else
    return (fs::u8path(REKIT_LAUNCHER_WINDOW_DIR) / REKIT_WINDOW_CHROMIUM / kWindowName).u8string();
#endif
  }
#endif
  return packed.u8string();
}

// What Chromium keeps for itself: nothing of the player's, and never in the data folder, which can be moved while the
// window has it open. One for each data folder.
std::string window_data(const LauncherOptions& o) {
  if (rekit::portable().on) return (fs::u8path(rekit::portable().data) / "window").u8string();
  fs::path caches;
#if defined(_WIN32)
  if (const char* d = SDL_getenv("LOCALAPPDATA")) caches = fs::u8path(d);
#elif defined(__APPLE__)
  if (const char* d = SDL_GetUserFolder(SDL_FOLDER_HOME)) caches = fs::u8path(d) / "Library/Caches";
#else
  if (const char* d = SDL_getenv("XDG_CACHE_HOME"); d && *d == '/') caches = d;
  else if (const char* h = SDL_GetUserFolder(SDL_FOLDER_HOME)) caches = fs::path(h) / ".cache";
#endif
  if (o.check || o.write_dir_fixed || caches.empty()) return (fs::u8path(o.write_dir) / "window").u8string();
  uint32_t sum = 2166136261u;  // FNV-1a of the folder's name
  for (const unsigned char c : o.write_dir) sum = (sum ^ c) * 16777619u;
  char name[24];
  std::snprintf(name, sizeof name, "window-%08x", sum);
  return (caches / sdlfe::family::get().program / name).u8string();
}

class PageLauncher : public App, private FileAsk, private SetupPads {
 public:
  PageLauncher(const LauncherOptions& o, const catalog::Here& here, bool check_run) : App(o), assets_(here.carried), window_(handlers()) { set_catalog(here, check_run), use_pages({assets_ + "/pages", rekit::window::kInterface}); }
  void run();

 private:
  // What App asks of the screens (app/app.h).
  void changed() override { stale_ = true; }
  void come_back() override {
    if (!o_.hidden && !runs_.any()) window_.front();
  }
  void quit_asked() override { window_.front(); }
  Window window() const override { return {front_, !window_.is_open()}; }
  void pick_file(int what, Picks kind) override;
  void pick_folder(int what) override { ask_folder(what); }
  bool picking() const override { return asking_; }
  std::string picking_what() const override { return !asking_ ? "" : ask_is_folder_ ? "folder" : "file"; }
  std::optional<state::Input> input() const override;
  bool let_to_front(SDL_Process* game) override;
  void open(const std::string& target) override;
  void crash_box(const std::string& title, const std::string& words) override { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), words.c_str(), nullptr); }
  std::string pad_back_words() const override { return rekit::sdl::pad_back_words(); }
  void controls_opened(const rekit::Toml& settings) override;
  void controls_starts(int device) override;
  core::ControllersEvents::Learnt controls_learn(size_t n, const std::string& mapping) override { return learn(n, mapping); }

  rekit::window::Handlers handlers();
  bool open_window();
  std::vector<rekit::window::PageSet> pages();  // best first, the launcher's own last
  void tell();           // the page gets what has changed
  void put_question();
  void show_art();
  int rest_ms();
  void events();
  void open_pad(SDL_JoystickID id);
  bool own_pads() const { return o_.hidden || check_; }  // a check, shown or not, opens none of the player's
  void open_the_picker();
  void look_at_pick();
  SDL_Window* over();    // for a file window to be over the launcher's
  bool setting_up_keys() const { return screen_ == kControls && controllers_.capture() && controllers_.device() == 0 && !asking(); }
  void follow();         // the window is told what goes on: a game runs, keys are set up, the controller is for something else
  void without_window();  // it failed: the system's box, until there is one again or the launcher ends
  std::string plain_box(const state::Question& q);
  std::string update_plainly();  // the launcher's own update with no window: why it didn't go in, "" the new one starts
  std::string ask_app(const std::string& action);  // act(), its answer waited for: what went wrong, "" nothing
  void go_on();          // a turn of the loop without a window
  std::string own_program() const;
  bool start_again();    // this program anew
  void others();         // starts that found this launcher open
  void play_at_start(const std::string& key);  // a game named on the command line
  void check_page();     // checks: a test's lines for the page
  void check_pad(const std::string& line);

  const std::string assets_;
  rekit::window::Window window_;
  PadInput pads_{[this](const std::string& name, bool again) { window_.input(name, again); }};
  SDL_JoystickID pad_ = 0;        // the last one touched
  std::string using_ = "mouse";   // mouse | keys | pad: what was
  SDL_Window* over_ = nullptr;
  std::string boxes_ = sdlfe::family::sdl_env("LAUNCHER_BOX") ? sdlfe::family::sdl_env("LAUNCHER_BOX") : "";  // checks: the hidden launcher's answers to its boxes in turn, "again,quit"
  std::string failed_, failed_words_;  // failed()'s, until it is asked about
  Uint64 came_at_ = 0;
  bool rests_ = false, keys_ = false;  // as the window was told
  bool front_ = false, stale_ = true;
  std::map<std::string, std::string> told_;  // each part of the state as the window last got it
  std::map<std::string, std::string> art_;
  std::string asked_json_;  // the question that is over the page; "" none
  Uint64 told_at_ = 0;
  const Uint64 start_ = SDL_GetTicksNS();
  double since_start() const { return static_cast<double>(SDL_GetTicksNS() - start_) / 1e6; }
  std::atomic<bool> system_quits_{false};
  static bool SDLCALL quits(void* user, SDL_Event* e) {
    if (e->type == SDL_EVENT_QUIT && system_quits()) static_cast<PageLauncher*>(user)->system_quits_ = true;  // only known as it is sent
    return true;
  }
  const char* const check_ = sdlfe::family::sdl_env("LAUNCHER_PAGE_TEST");
  std::streamoff check_at_ = 0;
};

rekit::window::Handlers PageLauncher::handlers() {
  rekit::window::Handlers h;
  h.action = [this](const rekit::window::Action& a, const rekit::window::Answer& answer) {
    std::printf(REKIT_LOG "launcher: page: %s %s\n", a.name.c_str(), a.name == "store_set" ? "" : a.input.substr(0, 200).c_str());
    act(a.name, a.input, [answer](const std::string& said) { answer.give(said); });
    tell();  // before its answer (window.h)
    return true;
  };
  h.answered = [this](const std::string& question, const std::string& choice) {
    std::printf(REKIT_LOG "launcher: page: %s: %s\n", question.c_str(), choice.c_str());
    asked_json_.clear();  // its box is gone: the same one, still open, is put again
    if (!answer(question, choice)) std::printf(REKIT_LOG "launcher: page: %s: not open any more\n", question.c_str());
    tell();
  };
  h.dropped = [this](const std::vector<std::string>& files) {
    if (files.empty() || asking() || asking_) return;
    if (screen_ == kMain && !work()) status_ = "Nothing here takes a file. Open a game's GAME FILES and let go of it there.", status_good_ = false;
    dropped(files.front());  // as picked on this screen
    stale_ = true;
  };
  h.using_ = [this](const std::string& what) { using_ = what, stale_ = true; };
  h.front = [this](bool yes) { front_ = yes, stale_ = true; };
  h.key = [this](const std::string& code, bool down) {
    if (!setting_up_keys()) return;
    const std::string name = key_name(code);
    if (name.empty()) std::printf(REKIT_LOG "launcher: controls: the key %s has no name\n", code.c_str());
    else controllers_.input({rekit::Input::kKeyboard, name}, down, SDL_GetTicks()), stale_ = true;
  };
  h.close = [this] { ask_quit("the window's close button"); };
  h.failed = [this](const std::string& code, const std::string& words) {
    std::fprintf(stderr, REKIT_LOG "launcher: its window can't go on (%s: %s)\n", code.c_str(), words.c_str());
    failed_ = code, failed_words_ = words;
  };
  h.up = [this](size_t n) {
    std::printf(REKIT_LOG "launcher: its pages have come up (%zu) %.0f ms after the start\n", n + 1, since_start());
    pages_up(n), crash_report_note(pages_said());
    if (portable_copy()) small_update::clear_other_chromium(fs::u8path(o_.program_dir), REKIT_WINDOW_CHROMIUM);  // this one's works
  };
  h.passed = [this](size_t n, const std::string& code, const std::string& words) { pages_passed(n, code, words), crash_report_note(pages_said()); };
  h.log = [](const std::string& line) { std::printf(REKIT_LOG "launcher: %s\n", line.c_str()); };
  h.test = [this](const std::string& reply) {
    if (check_) std::ofstream(std::string(check_) + "/said", std::ios::app | std::ios::binary) << reply << "\n";
  };
  return h;
}

std::vector<rekit::window::PageSet> PageLauncher::pages() {
  std::vector<rekit::window::PageSet> all;
  for (const rekit::pages::Keeper::Set& s : page_sets()) all.push_back({s.at, s.sha256});
  return all;
}

bool PageLauncher::open_window() {
  rekit::window::Options w;
  w.program = window_program(o_.program_dir);
  w.pages = pages();
  w.data = window_data(o_);
  w.icon = assets_ + "/icon.png";
  w.app_id = sdlfe::family::get().program;
  w.launcher = own_program();
  w.title = sdlfe::family::get().window_title;
  w.width = o_.win_w, w.height = o_.win_h;
  w.hidden = o_.hidden;
  w.drop_words = kDropWords;
  std::printf(REKIT_LOG "launcher: its screens are the web pages in %s\n", w.pages.front().at.c_str());
  told_.clear(), art_.clear(), asked_json_.clear(), rests_ = keys_ = false;  // a new window knows nothing
  if (!window_.open(w)) return false;  // Handlers.failed says why at the next tick
  tell();
  window_.begin();
  return true;
}

// The state's parts that differ from what the window has. It keeps them all for a page that loads again.
void PageLauncher::tell() {
  stale_ = false, told_at_ = SDL_GetTicks();
  if (!window_.is_open()) return;
  show_art();
  for (auto& [name, json] : state::parts(fill())) {
    std::string& last = told_[name];
    if (last == json) continue;
    last = json;
    window_.state(name, std::move(json));
  }
  put_question();
}

// The question App has open, over the page. Not while a file window is open for it: it is put again after.
void PageLauncher::put_question() {
  const std::optional<state::Question> q = picking() ? std::nullopt : question();
  const std::string json = q ? state::to_json(*q) : std::string();
  if (json == asked_json_) return;
  if (!asked_json_.empty()) window_.unask();
  asked_json_ = json;
  if (q && !window_.ask(json)) std::fprintf(stderr, REKIT_LOG "launcher: the question %s can't be shown\n", q->id.c_str());
}

// Each game's pictures under the state's names for them: the launcher's own, else the fetched catalog's.
void PageLauncher::show_art() {
  const auto show = [&](const std::string& name, const std::string& file) {
    if (file.empty()) return;
    std::error_code ec;
    fs::path at = fs::u8path(assets_) / fs::u8path(file);
    if (!fs::exists(at, ec)) at = fs::u8path(sdlfe::catalog::cache_dir(o_.write_dir)) / fs::u8path(file);
    std::string& last = art_[name];
    if (last == at.u8string() || !fs::exists(at, ec)) return;
    last = at.u8string();
    window_.picture(name, last);
  };
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    const upgrades::update::CatalogGame& e = entry(i);
    show(e.key + "/cover", e.cover), show(e.key + "/scene", e.banner);
  }
  for (const rekit::LauncherBanner* b : banner_items())
    for (const rekit::LauncherBanner::Picture& p : b->pictures)
      if (const std::string at = sdlfe::catalog::banner_picture(o_.write_dir, p), name = banner_art(*b, p); !at.empty() && art_[name] != at) window_.picture(name, art_[name] = at);
}

int PageLauncher::rest_ms() {
  if (done_) return 0;
  if (check_) return kPadMs;
  if (front_ && SDL_HasGamepad()) return std::min(kPadMs, idle_ms());
  return idle_ms();
}

void PageLauncher::events() {
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    if (e.type == SDL_EVENT_QUIT) {  // the Mac's Cmd+Q and Dock, or the computer's (sdl_quit.h)
      if (system_quits_) done_ = true, std::printf(REKIT_LOG "launcher: quit: told to by the system: not asked\n");
      else ask_quit("the app's Quit");
      continue;
    }
    if (e.type == SDL_EVENT_GAMEPAD_ADDED) open_pad(e.gdevice.which);
    if (screen_ == kControls && (e.type == SDL_EVENT_JOYSTICK_ADDED || e.type == SDL_EVENT_JOYSTICK_REMOVED) && !controllers_.capture()) {
      ctl_find_pads(controllers_, own_pads()), stale_ = true;
      continue;
    }
    if (e.type < SDL_EVENT_JOYSTICK_AXIS_MOTION || e.type >= SDL_EVENT_FINGER_DOWN || !front_) continue;  // SDL has a key too, on the Mac: the window's is the one
    if (screen_ == kControls && !asking() && ctl_event(e, controllers_)) {  // a device being set up takes its own inputs
      stale_ = true;
      continue;
    }
    if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (std::exchange(pad_, e.gbutton.which) != e.gbutton.which || using_ != "pad")) using_ = "pad", stale_ = true;
    pads_.event(e);
  }
}

void PageLauncher::open_pad(SDL_JoystickID id) {
  if (!own_pads() || SDL_IsJoystickVirtual(id)) SDL_OpenGamepad(id);  // a check sees its own alone
}

std::optional<state::Input> PageLauncher::input() const {
  if (using_ != "pad") return state::Input{using_, "Enter", "Esc", "F1", "F2", "Ctrl+Page Up", "Ctrl+Page Down"};
  const std::string print = rekit::sdl::pad_print(pad_, rekit::sdl::PadPress::kAccept);
  const bool sony = print == "CROSS";
  return state::Input{using_, print.empty() ? "A" : print, rekit::sdl::pad_back_words(), sony ? "SQUARE" : "X", sony ? "TRIANGLE" : "Y", sony ? "L1" : "LB", sony ? "R1" : "RB"};
}

void PageLauncher::controls_opened(const rekit::Toml& settings) {
  rekit::sdl::add_gamepad_mappings(settings, [](const std::string& l) { std::printf(REKIT_LOG "launcher: %s\n", l.c_str()); });
  ctl_find_pads(controllers_, own_pads());
  App::controls_opened(settings);
}

void PageLauncher::controls_starts(int device) {
  ctl_rd_.reset();
  if (device) ctl_rd_.rest_from(ctl_pads_[static_cast<size_t>(device - 1)].js);
  App::controls_starts(device);
}

// The rest of the launcher goes on: its work, a game that runs, a quit.
void PageLauncher::go_on() {
  answers(), events(), step();
  if (const std::optional<state::Question> q = asking() ? question() : std::nullopt) answer(q->id, plain_box(*q));  // a quit's
  SDL_Delay(20);
}

std::string PageLauncher::ask_app(const std::string& action) {
  std::optional<std::string> said;
  act(action, "{}", [&said](const std::string& answer) { said = answer; });
  while (!said && !done_) go_on();
  if (!said) return "";
  upgrades::update::detail::Json a;
  upgrades::update::detail::Reader(*said).value(&a);
  const auto* error = a.at("error");
  const auto* words = error ? error->at("words") : nullptr;
  return !words ? "" : words->s.empty() ? "That didn't work." : words->s;
}

std::string PageLauncher::plain_box(const state::Question& q) {
  if (!o_.hidden) return ask_plainly(q);
  const size_t end = std::min(boxes_.find(','), boxes_.size());
  const std::string pressed = boxes_.empty() ? q.back : boxes_.substr(0, end);
  boxes_.erase(0, end + 1);
  std::string words;
  for (const std::string& l : q.lines) words += l + " ";
  std::printf(REKIT_LOG "launcher: box: %s: %s(%s)\n", q.title.c_str(), words.c_str(), pressed.c_str());
  return pressed;
}

std::string PageLauncher::update_plainly() {
  if (asking())
    if (const std::optional<state::Question> q = question()) answer(q->id, q->back);  // nobody can see it
  if (!own_update_.newer() && !own_update_.checking())
    if (const std::string wrong = ask_app("check_updates"); !wrong.empty()) return wrong;
  while (!done_ && (own_update_.checking() || own_update_.staging())) go_on();  // what has come by itself is taken as it is
  if (done_) return "";
  if (!own_update_.newer()) return "There is no newer version of the launcher, or it couldn't be asked for.";
  if (const std::string wrong = ask_app("update_launcher"); !wrong.empty()) return wrong;
  // Its download may take minutes: a small window of SDL's own says how far it is.
  const std::string what = "Updating the " + family::get().launcher;
  SDL_Window* w = nullptr;
  SDL_Renderer* r = nullptr;
  if (!o_.hidden && !SDL_CreateWindowAndRenderer(what.c_str(), 640, 110, 0, &w, &r)) std::fprintf(stderr, REKIT_LOG "launcher: no window for the update's progress: %s\n", SDL_GetError());
  while (!done_ && work()) {
    go_on();
    if (!r) continue;
    char part[32] = "";
    if (const double f = work() ? work()->progress().fraction : 1; f > 0) std::snprintf(part, sizeof part, " %d%%", static_cast<int>(f * 100));
    SDL_SetRenderScale(r, 2, 2), SDL_SetRenderDrawColor(r, 11, 14, 18, 255), SDL_RenderClear(r);
    SDL_SetRenderDrawColor(r, 228, 230, 232, 255), SDL_RenderDebugText(r, 16, 18, (what + part).c_str());
    SDL_RenderDebugText(r, 16, 34, "It opens again by itself."), SDL_RenderPresent(r);
  }
  if (r) SDL_DestroyRenderer(r);
  if (w) SDL_DestroyWindow(w);
  return done_ ? "" : status_;
}

std::string PageLauncher::own_program() const {
#if defined(_WIN32)
  const std::string exe = ".exe";
#else
  const std::string exe;
#endif
  return (fs::u8path(o_.program_dir) / (family::get().program + exe)).make_preferred().u8string();
}

bool PageLauncher::start_again() {
  const std::string program = own_program();
  std::printf(REKIT_LOG "launcher: it starts again\n");
  if (check_) std::ofstream(std::string(check_) + "/do", std::ios::trunc);  // the next one begins with none
  return start_detached(program, o_.game_args);  // its own folder and window
}

void PageLauncher::without_window() {
  const std::string code = std::exchange(failed_, "");
  window_.close();
#if defined(_WIN32)
  if (GetSystemMetrics(SM_SHUTTINGDOWN)) return static_cast<void>(done_ = true);  // Windows ends Chromium first
#endif
  for (std::string wrong; !done_;) {
    state::Question q = window_failed(code, family::get().launcher, failed_words_);
    if (!wrong.empty()) q.lines = {wrong};
    const std::string pressed = plain_box(q);
    std::printf(REKIT_LOG "launcher: its window can't go on (%s): %s\n", code.c_str(), pressed.c_str());
    if (pressed == "update") {
      wrong = update_plainly();
    } else if (pressed == "again") {
#if defined(__APPLE__)
      if (start_again()) return static_cast<void>(done_ = true);  // Chromium starts once in a process
      wrong = "The launcher can't be started again: open it by hand.";
#else
      open_window();
      return;  // what goes wrong now is asked about anew
#endif
    } else {
      done_ = true;
    }
  }
}

void PageLauncher::others() {
  if (done_) return;  // one that comes now waits until this one has ended, and opens then
  if (SDL_GetTicks() - came_at_ < static_cast<Uint64>(kComeMs) || o_.locks->folder().empty()) return;
  came_at_ = SDL_GetTicks();
  for (const Came& c : others_came(o_.locks->folder())) {
    std::printf(REKIT_LOG "launcher: started again: this one comes to the front\n");
    window_.front();
    for (const std::string& g : c.games) play_at_start(g);
  }
}

void PageLauncher::play_at_start(const std::string& key) {
  std::printf(REKIT_LOG "launcher: %s asked for on the command line\n", key.c_str());
  act("play", "{\"game\": \"" + key + "\"}", [this, key](const std::string& answer) {
    std::printf(REKIT_LOG "launcher: %s asked for on the command line: %s\n", key.c_str(), answer.c_str());
    upgrades::update::detail::Json a;
    upgrades::update::detail::Reader(answer).value(&a);
    const auto* error = a.at("error");
    if (const auto* words = error ? error->at("words") : nullptr; words && !words->s.empty()) status_ = words->s, status_good_ = false;  // nobody pressed a button that could say it
    stale_ = true;
  });
}

void PageLauncher::follow() {
  const bool keys = setting_up_keys(), rests = runs_.any() && !runs_.any_starting();
  if (std::exchange(keys_, keys) != keys) window_.keys(keys);
  if (std::exchange(rests_, rests) != rests) window_.rest(rests), std::printf(REKIT_LOG "launcher: the page %s\n", rests ? "rests: a game runs" : "is wanted again");
  pads_.listen(front_ && !asking_ && !runs_.any_starting() && !(screen_ == kControls && controllers_.capture() && !asking()));
  pads_.tick();
  if (screen_ == kControls && !asking()) controllers_.tick(SDL_GetTicks());
}

// Windows lets only the program in front say who may take its place: the window's.
bool PageLauncher::let_to_front(SDL_Process* game) {
#if defined(_WIN32)
  const Sint64 process = game ? SDL_GetNumberProperty(SDL_GetProcessProperties(game), SDL_PROP_PROCESS_PID_NUMBER, 0) : 0;
  allow_foreground(game);  // the launcher itself has the right when its own start gave it one
  return process > 0 && window_.is_open() && (window_.let_front(static_cast<long>(process)), true);
#else
  return allow_foreground(game);
#endif
}

void PageLauncher::open(const std::string& target) {
  std::printf(REKIT_LOG "launcher: opens %s\n", target.c_str());
  if (o_.hidden) return;
  std::string url = target;
#if !defined(_WIN32)
  if (target.rfind("https://", 0) != 0) {  // a folder
    url = "file://";
    for (const unsigned char c : target) {
      char hex[4];
      std::snprintf(hex, sizeof hex, "%%%02X", c);
      url += std::isalnum(c) || std::strchr("/-_.~", c) ? std::string(1, static_cast<char>(c)) : hex;
    }
  }
#endif
  if (!SDL_OpenURL(url.c_str())) std::fprintf(stderr, REKIT_LOG "launcher: it can't be opened: %s\n", SDL_GetError());
}

void PageLauncher::pick_file(int what, Picks kind) {
  switch (kind) {
    case Picks::kAny: return ask_file(what, nullptr, 0);
    case Picks::kGameFiles: return ask_file(what, kGameFiles, kGameFilesCount);
    case Picks::kDownload: return ask_file(what, kPackageFiles, 1);
    case Picks::kDisc: return ask_file(what, kDiscFiles, kDiscFilesCount);
  }
}

// SDL opens a file window over one of its own: a hidden one, with the launcher's window in its properties.
SDL_Window* PageLauncher::over() {
  void* const handle = reinterpret_cast<void*>(static_cast<uintptr_t>(window_.handle()));
  if (o_.hidden || !handle) return nullptr;
  if (!over_ && !(over_ = SDL_CreateWindow("", 1, 1, SDL_WINDOW_HIDDEN))) return nullptr;
  const SDL_PropertiesID p = SDL_GetWindowProperties(over_);
#if defined(_WIN32)
  SDL_SetPointerProperty(p, SDL_PROP_WINDOW_WIN32_HWND_POINTER, handle);
#elif defined(__APPLE__)
  void* const ns = reinterpret_cast<void* (*)(void*, SEL)>(objc_msgSend)(handle, sel_registerName("window"));  // the handle is its view
  SDL_SetPointerProperty(p, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, ns);
#else
  SDL_SetNumberProperty(p, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, static_cast<Sint64>(window_.handle()));
#endif
  return over_;
}

void PageLauncher::open_the_picker() {
  FileAsk::open_picker(over(), page_game_, [this] {
    const char* const given = sdlfe::family::sdl_env("LAUNCHER_PICKER");  // checks: "path:<file or folder>"
    if (!given || std::strncmp(given, "path:", 5) != 0) return false;
    const char* list[] = {given + 5, nullptr};
    return Pick::done(&pick_, list, 0), true;
  });
}

void PageLauncher::look_at_pick() {
  if (!asking_ || ask_pending_) return;
  int what = 0;
  std::string path;
  bool cancelled = false;
  {
    std::lock_guard<std::mutex> g(pick_.m);
    if (!pick_.answered) return;
    cancelled = pick_.cancelled, what = pick_.what, path = pick_.path;
  }
  asking_ = false, stale_ = true;
  std::printf(REKIT_LOG "launcher: the picker answered (%s) %.0f ms after it was asked for\n", cancelled ? "cancelled" : "a pick", static_cast<double>(SDL_GetTicksNS() - ask_at_) / 1e6);
  if (!cancelled) picked(what, path);
}

// MW3_LAUNCHER_PAGE_TEST=<folder>: each line added to its file `do` goes to the page (the window's test tool, a test
// build's alone), what comes back to `said`. "front true" and "pad ..." are done here: a hidden window has neither.
void PageLauncher::check_page() {
  if (!check_) return;
  std::ifstream in(std::string(check_) + "/do", std::ios::binary);
  if (!in || !in.seekg(check_at_)) return;
  for (std::string line; std::getline(in, line) && !in.eof();) {  // a line half written: at its end
    check_at_ = in.tellg();
    if (line.rfind("front ", 0) == 0) front_ = line == "front true", stale_ = true;
    else if (line.rfind("pad ", 0) == 0) check_pad(line.substr(4));
    else window_.test(line);
  }
}

// "pad on", "pad off": a controller of SDL's own making; "pad <button's number> down|up".
void PageLauncher::check_pad(const std::string& line) {
  static SDL_JoystickID id = 0;
  if (line == "on") {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD, d.naxes = SDL_GAMEPAD_AXIS_COUNT, d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT, d.name = "Test controller";
    id = SDL_AttachVirtualJoystick(&d);
  } else if (line == "off") {
    SDL_DetachVirtualJoystick(id);
  } else {
    SDL_SetJoystickVirtualButton(SDL_GetJoystickFromID(id), std::atoi(line.c_str()), line.find("down") != std::string::npos);
  }
}

void PageLauncher::run() {
  begin();
  look(false);
  std::printf(REKIT_LOG "launcher: the statuses and the install search done %.0f ms after the start\n", since_start());
  const bool first_start = first_notes();
  if (install_.ok && !install_.elsewhere && first_start) screen_ = kNotes, mw3_notes_seen();  // a find elsewhere: after its copy
  if (vulkan_ != Vulkan::kOk) show_vulkan(kMw3Name);
  SDL_AddEventWatch(&PageLauncher::quits, this);
  listen_for_quits();
  // SDL has no window of its own in front, ever: whether the launcher's is, the window says (BT-164: never a game's pad).
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  needs_follow();  // as found: only what moves from now on
  if (check_) std::ofstream(std::string(check_) + "/pid") << process() << "\n";
  open_window();
  std::printf(REKIT_LOG "launcher: its window asked for %.0f ms after the start\n", since_start());
  for (const auto& [wanted, at] : {std::pair{o_.play, kMw3At}, {o_.play_pm, kPmAt}, {o_.play_mw1, kMw1At}})
    if (wanted && at >= 0) play_at_start(family::known_games().at(static_cast<size_t>(at)).key);
  while (!done_) {
    answers();
    events();
    if (!failed_.empty()) without_window();
    look_at_pick();
    step();
    check_page();
    others();
    follow();
    const Uint64 since = SDL_GetTicks() - told_at_;
    if (stale_ || since >= static_cast<Uint64>(kLookMs) || (since >= static_cast<Uint64>(kFillMs) && idle_ms() <= kBusyMs)) tell();
    if (ask_pending_) open_the_picker();  // the page knows by now: the system's call may take its time
    window_.wait(rest_ms());
    window_.tick();
  }
  if (!o_.locks->folder().empty()) say_ending(o_.locks->folder());
  leave([this] { window_.close(), o_.locks->window_closed(); });
  window_.tick();  // the last answers
  window_.close();
  if (over_) SDL_DestroyWindow(over_);
  SDL_RemoveEventWatch(&PageLauncher::quits, this);
}

}  // namespace

int check_pages_with(const std::vector<std::string>& args, const std::string& program_dir, const std::string& assets) {
  rekit::window::Options w;
  w.program = window_program(program_dir);
  w.pages = {{assets + "/pages", {}}};
  w.title = sdlfe::family::get().window_title;
  return rekit::window::check_pages(args, std::move(w));
}

void run_page_launcher(const LauncherOptions& o, const catalog::Here& here, bool check_run) { PageLauncher(o, here, check_run).run(); }

}  // namespace sdlfe
