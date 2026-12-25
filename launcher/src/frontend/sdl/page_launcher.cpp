#include "frontend/sdl/page_launcher.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/parts.h"
#include "frontend/sdl/crash_report.h"
#include "frontend/sdl/launcher_settings.h"
#include "frontend/sdl/sdl_quit.h"
#include "rekit/portable.h"
#include "window/check.h"
#include "window/window.h"

namespace sdlfe {
namespace {

using namespace app;

constexpr int kBusyMs = 50;     // App::idle_ms() while anything works
constexpr int kFillMs = 100;    // the page gets a job's progress
constexpr int kLookMs = 1000;   // and what another launcher changed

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

class PageLauncher : public App {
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
  Window window() const override { return {front_, false, !window_.is_open()}; }

  rekit::window::Handlers handlers();
  bool open_window();
  std::vector<rekit::window::PageSet> pages();  // best first, the launcher's own last
  void tell();           // the page gets what has changed
  void put_question();
  void show_art();
  int rest_ms();
  void events();
  void check_page();     // checks: a test's lines for the page

  const std::string assets_;
  rekit::window::Window window_;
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
    std::printf("mw3: launcher: page: %s %s\n", a.name.c_str(), a.name == "store_set" ? "" : a.input.substr(0, 200).c_str());
    act(a.name, a.input, [answer](const std::string& said) { answer.give(said); });
    tell();  // before its answer (window.h)
    return true;
  };
  h.answered = [this](const std::string& question, const std::string& choice) {
    std::printf("mw3: launcher: page: %s: %s\n", question.c_str(), choice.c_str());
    asked_json_.clear();  // its box is gone: the same one, still open, is put again
    if (!answer(question, choice)) std::printf("mw3: launcher: page: %s: not open any more\n", question.c_str());
    tell();
  };
  h.front = [this](bool yes) { front_ = yes, stale_ = true; };
  h.close = [this] { ask_quit("the window's close button"); };
  h.failed = [this](const std::string& code, const std::string&) {
    std::fprintf(stderr, "mw3: launcher: its window can't go on (%s)\n", code.c_str());
    done_ = true;
  };
  h.up = [this](size_t n) {
    std::printf("mw3: launcher: its pages have come up (%zu) %.0f ms after the start\n", n + 1, since_start());
    pages_up(n), crash_report_note(pages_said());
  };
  h.passed = [this](size_t n, const std::string& code, const std::string& words) { pages_passed(n, code, words), crash_report_note(pages_said()); };
  h.log = [](const std::string& line) { std::printf("mw3: launcher: %s\n", line.c_str()); };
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
  w.title = sdlfe::family::get().window_title;
  w.width = o_.win_w, w.height = o_.win_h;
  w.hidden = o_.hidden;
  std::printf("mw3: launcher: its screens are the web pages in %s\n", w.pages.front().at.c_str());
  told_.clear(), art_.clear(), asked_json_.clear();  // a new window knows nothing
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
  if (q && !window_.ask(json)) std::fprintf(stderr, "mw3: launcher: the question %s can't be shown\n", q->id.c_str());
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
}

int PageLauncher::rest_ms() {
  if (done_) return 0;
  if (check_) return 20;
  return idle_ms();
}

void PageLauncher::events() {
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    if (e.type == SDL_EVENT_QUIT) {  // the Mac's Cmd+Q and Dock, or the computer's (sdl_quit.h)
      if (system_quits_) done_ = true, std::printf("mw3: launcher: quit: told to by the system: not asked\n");
      else ask_quit("the app's Quit");
    }
  }
}

// MW3_LAUNCHER_PAGE_TEST=<folder>: each line added to its file `do` goes to the page (the window's test tool, a test
// build's alone), what comes back to `said`.
void PageLauncher::check_page() {
  if (!check_) return;
  std::ifstream in(std::string(check_) + "/do", std::ios::binary);
  if (!in || !in.seekg(check_at_)) return;
  for (std::string line; std::getline(in, line) && !in.eof();) {  // a line half written: at its end
    check_at_ = in.tellg();
    window_.test(line);
  }
}

void PageLauncher::run() {
  begin();
  look(false);
  std::printf("mw3: launcher: the statuses and the install search done %.0f ms after the start\n", since_start());
  const bool first_start = first_notes();
  if (install_.ok && !install_.elsewhere && first_start) screen_ = kNotes, mw3_notes_seen();  // a find elsewhere: after its copy
  if (vulkan_ != Vulkan::kOk) show_vulkan(kMw3Name);
  SDL_AddEventWatch(&PageLauncher::quits, this);
  listen_for_quits();
  needs_follow();  // as found: only what moves from now on
  open_window();
  std::printf("mw3: launcher: its window asked for %.0f ms after the start\n", since_start());
  while (!done_) {
    answers();
    events();
    step();
    check_page();
    const Uint64 since = SDL_GetTicks() - told_at_;
    if (stale_ || since >= static_cast<Uint64>(kLookMs) || (since >= static_cast<Uint64>(kFillMs) && idle_ms() <= kBusyMs)) tell();
    window_.wait(rest_ms());
    window_.tick();
  }
  leave([this] { window_.close(); });
  window_.tick();  // the last answers
  window_.close();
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
