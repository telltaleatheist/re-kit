#include "rekit/sdl/setup_screen.h"
#include "rekit/family.h"
#include "rekit/settings.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

#include "rekit/archive.h"
#include "rekit/game_folder.h"
#include "rekit/name_kept.h"
#include "rekit/needs.h"
#include "rekit/own_file.h"
#include "rekit/sdl/child.h"
#include "rekit/sdl/controls_input.h"
#include "rekit/sdl/pickers.h"
#include "rekit/sdl/setup_original.h"
#include "rekit/update.h"
#include "../narrow.h"
#include "../search_stop.h"
#include "file_list.h"
#include "kit_assets.h"
#include "setup_ops.h"
#include "setup_text.h"

namespace fs = std::filesystem;

namespace rekit::sdl {
namespace {

// The setup window (16:9, as the launcher's) and the small one a fresh setup works in (docs/plan-in-game-menu.md
// section 1, mockup screen 5). Logical sizes: each scales to its window, letterboxed.
constexpr int W = 960, H = 540, kSmallW = 600, kSmallH = 270;
// The setup window: the header band, the list of sections at the left, the section's content at the right.
constexpr int kHeadH = 72, kNavW = 180, kCx = 204, kCw = W - 24 - kCx;
// The kit's own file list: its panel's rows.
constexpr int kListY = 184, kRowH = 28, kListRows = 10;
// A search is shown only once it has taken this long, and then for this long at least: nothing blinks.
constexpr Uint64 kLookQuiet = 330000000, kLookShown = 500000000;
constexpr const char* kLookingWords = "Looking on this computer. You can pick your own copy meanwhile.";
constexpr Uint64 kHoldFirst = 400000000, kHoldNext = 70000000;  // a direction held: its second move, then each next

enum Id { kFind = 10, kDownload, kBack, kUseFound, kPickFile, kPickFolder, kSearch, kOwnCopy, kGo = 30, kCancel, kPickOther = 33, kInstallTo, kListClose, kCopyIt,
          kNeedGet = 40, kNeedLater, kNeedPlay, kNeedLauncher, kSaidOk, kNeedRow = 100 };  // a need's row: kNeedRow + row * 8 + action
enum NeedAction { kRowGet, kRowSearch, kRowFolder, kRowFile };
enum Style { kPlain, kPrimary, kLink };

struct Button {
  int id = 0;
  SDL_Rect r{};
  std::string label, sub;
  bool enabled = true;
  Style style = kPlain;
};

std::string upper(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}
SDL_Color mix(SDL_Color a, SDL_Color b, int b_parts, int of) {
  auto m = [&](Uint8 x, Uint8 y) { return static_cast<Uint8>((x * (of - b_parts) + y * b_parts) / of); };
  return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), 255};
}

// An operation on a worker thread.
struct Work {
  std::thread th;
  std::mutex m;
  Progress progress;
  InstallResult result;
  std::atomic<bool> cancel{false}, done{false};
  std::string title, sub;  // what it is, and what it works on (a download's source and size, a copy's folder)
  enum Kind { kLook, kInstall, kDownload, kShared, kNeed } kind = kLook;
  size_t row = 0;  // kNeed: which need
  ~Work() {
    cancel = true;
    if (th.joinable()) th.join();
  }
  void start(std::function<InstallResult(const ProgressFn&)> op) {
    th = std::thread([this, op] {
      InstallResult r = op([this](const Progress& p) {
        std::lock_guard<std::mutex> g(m);
        progress = p;
        return !cancel.load();
      });
      std::lock_guard<std::mutex> g(m);
      result = std::move(r);
      done = true;
    });
  }
};

// The search of this computer, on a thread of its own. Nothing has to wait for its end: one held by a drive that doesn't
// answer is left behind, so it works on copies of what the caller has.
struct Search {
  struct State {
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    std::string at;
    Found found;  // search_copy's
  };
  std::shared_ptr<State> s = std::make_shared<State>();
  rekit::detail::SearchStop stop = std::make_shared<std::atomic<bool>>(false);

  Search(const Game& g, const std::string& program_dir, const std::string& user_folder) {
    std::thread([s = s, stop = stop, g, program_dir, user_folder] {
      rekit::detail::search_stop() = stop;
      std::string at;
      Found found;
      try {
        at = detail::search_copy(g, program_dir, user_folder, &found);
      } catch (const std::exception& e) {
        std::fprintf(stderr, "setup: the search ended: %s\n", e.what());
      }
      std::lock_guard<std::mutex> l(s->m);
      s->at = std::move(at), s->found = std::move(found), s->done = true;
      s->cv.notify_all();
    }).detach();
  }
  ~Search() { *stop = true; }
  bool wait(int ms) const {
    std::unique_lock<std::mutex> l(s->m);
    return s->cv.wait_for(l, std::chrono::milliseconds(ms), [&] { return s->done; });
  }
};

// A picked file or folder (SDL's dialogs answer through a callback, on another thread on some systems).
struct Pick {
  std::mutex m;
  int what = 0;
  std::string path;
  bool answered = false, cancelled = false, failed = false;  // failed: no window could be shown (a null list)
  static void SDLCALL done(void* user, const char* const* list, int) {
    auto* p = static_cast<Pick*>(user);
    std::lock_guard<std::mutex> g(p->m);
    p->answered = true, p->failed = !list;
    if (list && list[0] && *list[0]) p->path = list[0];  // zenity's cancel is an empty name
    else p->cancelled = true;
  }
};

struct Sound {
  SDL_AudioSpec spec{};
  Uint8* buf = nullptr;
  Uint32 len = 0;
  float gain = 1.0f;
  ~Sound() { SDL_free(buf); }
};

class Screen {
 public:
  Screen(const Game& g, const Theme& t, const SetupOptions& o) : g_(g), t_(t), o_(o) {}
  ~Screen();
  SetupResult run();
  void note(const char* fmt, const std::string& a) { say(fmt, a); }

 private:
  // kFiles: GAME FILES (the setup window's section); kAsking: the small window while the catalog is asked; kNeedAsk: the
  // small window asking the needs' catalog, then the one question; kNeeds: WHAT <GAME> NEEDS, a row each.
  // kList: the kit's own file list, over the screen it was opened from.
  // kLooking: the small window while the first start's search goes on.
  // kSaid: the setup worked and has warnings (SetupResult::warnings), in either window.
  enum Kind { kFiles, kConfirm, kWorking, kAsking, kNeedAsk, kNeeds, kList, kSaid, kLooking } screen_ = kFiles;

  void say(const char* fmt, const std::string& a = {}, const std::string& b = {});
  void layout();
  void draw();
  void draw_head(int w, int h, int badge, int size);
  // GAME FILES' boxes: each one's top and height, and the top its words and buttons are placed from.
  struct FileRooms {
    int found = 166, found_h = 92, found_in = 166, own = 270, own_h = 108, own_in = 270;
    bool download = true;
  } rooms_;
  FileRooms file_rooms();
  std::string status_words();
  void draw_files();
  void draw_progress(int x, int y, int w, bool small);
  void panel(int y, int h, const char* label);
  void plate(const Button& b, bool hot);
  void activate(int id);
  void nav(int action);
  void search();
  void look_here();
  void search_here();
  void start_search();
  void take_search();
  void stop_search();
  void step_search();
  void first_start();
  void nav_batch();
  void nav_step(const std::string& s);
  static std::vector<std::string> steps(const std::string& all);
  void look_at(const std::string& path, const std::string& file = {});
  std::function<InstallResult(const ProgressFn&)> settled(std::function<InstallResult(const ProgressFn&)> op) const;
  void picked(int what, const std::string& path);
  void ask_file(int what);
  void ask_folder(int what);
  void open_picker();
  bool use_list() const;
  void open_list(const std::string& status);
  void close_list();
  void list_press();
  void list_shown();
  void draw_list();
  int list_row(float x, float y) const;  // the row under the pointer, or -1
  std::string list_hint_;                // the buttons it names, as logged
  void list_view() { list_top_ = std::clamp(list_top_, std::max(0, list_.at() - kListRows + 1), std::max(0, list_.at())); }
  void refused(const std::string& status, bool good);
  void pad_event(const SDL_Event& e);
  void step_nav();
  void finish_work();
  // Other games' files (Game::needs): ready() is the end of the game's own part.
  void ready(const std::string& install_dir);
  void start_needs();
  void find_needs();
  bool needs_found() const;
  void ask_needs(const std::vector<size_t>& rows, bool then_get);
  void needs_answered();
  void next_need();
  void need_from(size_t row, const std::string& source);
  void to_needs(const std::string& status, bool good);
  void finish_needs();
  void finish();
  int draw_said(bool draw);
  void draw_needs();
  std::string needs_question() const;
  int row_y(size_t row) const;  // WHAT <GAME> NEEDS: a row's top (a found row is short, a missing one has its buttons)
  void ask_catalog();
  void offer_download();
  void drop_download();
  void start_download();
  bool start_shared_copy();
  void start_work(std::unique_ptr<Work> w, std::function<InstallResult(const ProgressFn&)> op);
  void to_small();
  void to_full(const std::string& status, bool good);
  void size_window();
  void preview(const std::string& what);
  std::string download_sub() const;
  void play(const Sound& s);
  std::string out_dir() const;
  std::string what_to_pick() const { return detail::what_to_pick(g_); }
  std::string find_words() const { return detail::find_words(g_); }
  std::string found_words(const Found& f) const { return detail::found_words(g_, f); }
  void confirm_text();
  void load_look();
  void blit_png(SDL_Texture* t, const SDL_FRect& d);
  int lw() const { return small_ ? kSmallW : W; }
  int lh() const { return small_ ? kSmallH : H; }

  const Game& g_;
  const Theme& t_;
  SetupOptions o_;
  SDL_Window* win_ = nullptr;
  SDL_Renderer* ren_ = nullptr;
  SDL_Texture *badge_ = nullptr, *background_ = nullptr, *band_ = nullptr, *plate_ = nullptr;
  int plate_w_ = 0, plate_h_ = 0;
  detail::Text title_, body_;  // the theme's bold font (titles, buttons, labels) and its body font (sentences)
  std::vector<Button> buttons_;
  int hot_ = -1, focus_ = -1;
  std::string status_;
  bool status_good_ = true;
  // The small window (a fresh setup's automatic first start, 2026-11-27) or the setup window.
  bool small_ = false;
  // FOUND ON THIS COMPUTER: the search's copy ("" none), and whether it has looked; `use_found_`: the find it looks at
  // now is installed without the confirm (the first start's, USE THIS).
  std::string found_here_;
  bool searched_ = false, use_found_ = false, looking_found_ = false;
  // USE MY OWN COPY INSTEAD pressed in the small window: what it works on stops, and the setup window opens.
  bool own_copy_ = false;
  bool shared_tried_ = false;  // the shared copy asked for once (start_shared_copy)
  std::unique_ptr<Work> work_;
  std::shared_ptr<Found> found_;
  // The search's find when it unpacked an archive (Found::unpacked), and the archive's size and time then: the look at
  // it takes this and doesn't unpack it again. Dropped by any look.
  Found searched_found_;
  std::string searched_stamp_;
  std::string found_name_, found_sub_, words_, into_, confirm_text_, confirm_into_;
  bool copy_it_ = false;           // COPY IT INSTEAD: a single file copied, not read where it is
  std::string own_at_;              // the notice's path (own_file.h), shortened to fit
  bool confirm_in_place_ = false;  // the confirm's copy is played where it is (Game::in_place)
  // The search at work, when it began and when the window said so (0 not yet); the first start's own; one let go of,
  // which the next work gives a moment to end.
  std::unique_ptr<Search> look_;
  Uint64 look_at_ = 0, look_shown_ = 0;
  bool look_first_ = false;
  std::unique_ptr<Search> look_left_;
  Pick pick_;
  bool asking_ = false, ask_pending_ = false, ask_folder_ = false;
  Uint64 ask_at_ = 0;
  // The kit's own file list (Game::file_list).
  detail::FileList list_;
  int list_what_ = 0, list_top_ = 0;        // what is picked; the first row drawn
  Kind list_over_ = kFiles;                 // the screen it was opened from
  std::string list_over_status_, picked_;   // that screen's status; the file or folder picked from it, being used
  bool list_over_good_ = true, no_picker_ = false;  // no_picker_: the system's window failed once
  bool pad_last_ = false;                   // a controller was the last thing used
  SDL_JoystickID pad_ = 0;
  int held_ = 0;                            // a direction held on the controller, as nav's action
  bool held_stick_ = false;
  Uint64 held_next_ = 0;
  std::vector<std::string> nav_left_;       // REKIT_SETUP_NAV's steps not taken yet, one at a time
  std::vector<std::string> nav_batch_;      // the same, all at once but for a search between them
  std::string nav_look_;                    // REKIT_SETUP_NAV_LOOK
  bool auto_go_ = false, pick_other_ = false;
  bool done_ = false;
  SetupResult result_;
  Sound click_, hover_;
  SDL_AudioStream* audio_ = nullptr;
  bool audio_tried_ = false;
  std::string nav_install_;  // REKIT_SETUP_NAV_INSTALL, pressed once when the first install or download starts
  std::string preview_;      // REKIT_SETUP_PREVIEW: a review's picture, held
  // DOWNLOAD THEM (Game::original_catalogs): the catalog asked on its own thread at the start.
  std::thread catalog_th_;
  std::mutex catalog_m_;
  std::atomic<bool> catalog_done_{false}, stop_{false};
  bool catalog_tried_ = false;  // ask_catalog was here
  bool catalog_asked_ = false, auto_download_ = false, allow_file_ = false;
  bool download_at_once_ = false;  // the first start with none found: the offer downloads as it comes
  std::vector<OriginalSource> catalog_answer_, offer_;  // the thread's answer; the sources offered
  std::string catalog_why_, original_dir_, downloaded_;  // downloaded_: the fetched file, deleted after its look/install
  // Game::needs: a row each, in order.
  struct NeedRow {
    std::string where;                    // its files, found or installed ("" missing)
    std::string why;                      // missing: why, in plain words
    std::vector<OriginalSource> sources;  // what the catalog offers for it
    bool tried = false;                   // a download was tried or declined: RETRY
    bool no_source = false;               // the signed catalog lists none for it: no DOWNLOAD or RETRY button
  };
  std::vector<NeedRow> rows_;
  bool needs_on_ = false;                // the needs' part has begun
  std::thread needs_th_;                 // the needs' catalog, asked on its own thread
  std::atomic<bool> needs_done_{false};
  bool needs_asked_ = false, needs_then_get_ = false;
  std::vector<std::vector<OriginalSource>> needs_answer_;
  std::vector<std::string> needs_why_;
  std::vector<size_t> needs_rows_asked_, queue_;
  std::string needs_dir_;                // their downloads' folder
  std::vector<std::string> needs_steps_; // REKIT_SETUP_NEEDS, in order: download, later, row<i>:get|search|folder|file, play
  std::string next_step(bool rows);
  size_t queue_total_ = 0;
};

Screen::~Screen() {
  stop_ = true;
  if (look_) stop_search();
  if (look_left_) look_left_->wait(200);
  work_.reset();
  if (catalog_th_.joinable()) catalog_th_.join();
  if (needs_th_.joinable()) needs_th_.join();
  tidy_original_dir(needs_dir_);
  drop_download();
  tidy_original_dir(original_dir_);
  for (SDL_Texture* t : {badge_, background_, band_, plate_})
    if (t) SDL_DestroyTexture(t);
  if (audio_) SDL_DestroyAudioStream(audio_);
  title_.forget(), body_.forget();  // before their renderer goes
  if (ren_) SDL_DestroyRenderer(ren_);
  if (win_) SDL_DestroyWindow(win_);
}

void Screen::say(const char* fmt, const std::string& a, const std::string& b) {
  // fmt is one of this file's literals, with one or two %s.
  const int n = std::snprintf(nullptr, 0, fmt, a.c_str(), b.c_str());
  std::string line(n > 0 ? static_cast<size_t>(n) : 0, '\0');
  if (n > 0) std::snprintf(line.data(), line.size() + 1, fmt, a.c_str(), b.c_str());
  if (o_.log) return o_.log(line);
  std::printf("%s%s\n", o_.log_prefix.c_str(), line.c_str());
  std::fflush(stdout);
}

std::string Screen::out_dir() const {
  return detail::out_dir(into_, o_.default_out);
}

void Screen::confirm_text() {
  const std::string own = found_ ? detail::in_place_dir(g_, *found_, into_, o_, copy_it_ || !downloaded_.empty()) : std::string();
  confirm_in_place_ = !own.empty();
  const std::string file = found_ ? detail::file_words(g_, *found_, own) : std::string();
  if (confirm_in_place_) {
    confirm_text_ = !file.empty() ? words_ + file : words_ + " It is played where it is: nothing is copied, and nothing is written into it.";
    confirm_into_ = own;
    say("game files read where they are, %s", confirm_into_);
    return;
  }
  confirm_text_ = words_ + file + " Your own files are only read, and may be deleted afterwards.";
  confirm_into_ = out_dir();
  say("game files into %s", confirm_into_);
}

void Screen::layout() {
  buttons_.clear();
  auto add = [&](int id, SDL_Rect r, std::string label, Style style = kPlain, std::string sub = {}, bool on = true) {
    buttons_.push_back({id, r, std::move(label), std::move(sub), on, style});
  };
  const char* name = "files";
  if (small_ && screen_ == kSaid) {
    name = "said";
    add(kSaidOk, {kSmallW - 24 - 120, 212, 120, 36}, "OK", kPrimary);
  } else if (small_ && screen_ == kNeedAsk && !work_) {  // the needs' question (or its catalog asked): NOT NOW, DOWNLOAD
    name = needs_asked_ ? "needs-asking" : "needs-ask";
    add(kNeedLater, {kSmallW - 24 - 140 - 12 - 120, 212, 120, 36}, "NOT NOW");
    if (!needs_asked_) add(kNeedGet, {kSmallW - 24 - 140, 212, 140, 36}, "DOWNLOAD", kPrimary);
  } else if (small_ && screen_ == kLooking) {
    name = "looking";
    add(kPickFile, {24, 212, 160, 36}, "PICK A FILE");
    add(kBack, {kSmallW - 24 - 120, 212, 120, 36}, "QUIT");
  } else if (small_) {  // the small window: the link at the left, CANCEL at the right
    name = screen_ == kAsking ? "asking" : "work";
    add(kOwnCopy, {24, 212, 250, 36}, needs_on_ ? "PICK THEM MYSELF" : "USE MY OWN COPY INSTEAD", kLink);
    add(kCancel, {kSmallW - 24 - 120, 212, 120, 36}, "CANCEL");
  } else {
    switch (screen_) {
      case kFiles:
      case kLooking:
      case kAsking:
        screen_ = kFiles;
        rooms_ = file_rooms();
        if (!found_here_.empty()) add(kUseFound, {kCx + kCw - 16 - 140, rooms_.found_in + 30, 140, 40}, "USE THIS", kPrimary);
        add(kPickFile, {kCx + 16, rooms_.own_in + 62, 160, 36}, "PICK A FILE");
        if (g_.file_list.folders) add(kPickFolder, {kCx + 188, rooms_.own_in + 62, 160, 36}, "PICK A FOLDER");
        add(kSearch, {kCx + (g_.file_list.folders ? 360 : 188), rooms_.own_in + 62, 160, 36}, "SEARCH AGAIN");
        // The accent for the one suggested action: USE THIS when a copy was found, else DOWNLOAD.
        if (!offer_.empty()) add(kDownload, {kCx + kCw - 16 - 160, 414, 160, 40}, "DOWNLOAD", found_here_.empty() ? kPrimary : kPlain);
        break;
      case kConfirm:
        name = "confirm";
        add(kPickOther, {kCx, 136, 520, 56}, found_name_, kPlain, found_sub_);
        add(kGo, {kCx, 330, 150, 40}, g_.file_in_place && confirm_in_place_ ? "USE THIS FILE" : "INSTALL", kPrimary);
        if (g_.file_in_place && confirm_in_place_ && g_.install) add(kCopyIt, {kCx + 162, 330, 180, 40}, "COPY IT INSTEAD");
        else add(kInstallTo, {kCx + 162, 330, 180, 40}, "CHANGE FOLDER");
        add(kBack, {kCx + 354, 330, 130, 40}, "BACK");
        break;
      case kWorking:
        name = "work";
        add(kCancel, {kCx, 330, 140, 38}, "CANCEL");
        break;
      case kSaid:
        name = "said";
        add(kSaidOk, {kCx + kCw - 140, 476, 140, 40}, "OK", kPrimary);
        break;
      case kList:
        name = "list";
        add(kBack, {kCx, 480, 110, 36}, "BACK");
        add(kListClose, {kCx + 122, 480, 110, 36}, "CLOSE");
        break;
      case kNeeds:
      case kNeedAsk:
        screen_ = kNeeds, name = "needs";
        for (size_t i = 0; i < rows_.size(); ++i) {
          if (!rows_[i].where.empty()) continue;
          const int y = row_y(i) + 60, id = kNeedRow + static_cast<int>(i) * 8;
          int x = kCx + 16;
          if (!g_.original_catalogs.empty() && !rows_[i].no_source) add(id + kRowGet, {x, y, 120, 34}, rows_[i].tried ? "RETRY" : "DOWNLOAD"), x += 130;
          add(id + kRowSearch, {x, y, 150, 34}, "SEARCH AGAIN"), x += 160;
          add(id + kRowFolder, {x, y, 150, 34}, "PICK A FOLDER"), x += 160;
          add(id + kRowFile, {x, y, 130, 34}, "PICK A FILE");
        }
        if (g_.open_launcher) add(kNeedLauncher, {kCx, 484, 300, 24}, "GET THEM FROM THE LAUNCHER", kLink);
        add(kNeedPlay, {kCx + kCw - 140, 476, 140, 40}, "PLAY", kPrimary, {}, needs_found());
        break;
    }
    // QUIT (or PLAY) at the header's right, last in the keys' order.
    if (screen_ == kFiles) add(kBack, {W - 24 - 110, 20, 110, 32}, o_.play_button && !o_.in_use.empty() ? "PLAY" : "QUIT");
    if (screen_ == kNeeds) add(kBack, {W - 24 - 110, 20, 110, 32}, "QUIT");
  }
  std::string labels;
  for (const Button& b : buttons_) labels += (labels.empty() ? "" : ", ") + b.label;
  say("screen %s: %s", name, labels);
  say("header %s", t_.header.empty() ? upper(g_.title) : t_.header);
  say("status %s", status_.empty() ? "(none)" : status_);
  if (screen_ == kFiles && !small_)
    if (const std::string shown = status_words(); shown != status_) say("status, on one line: %s", shown);
  if (screen_ == kFiles && !small_ && !o_.notice.empty()) say("notice %s", o_.notice);
  if (screen_ == kNeedAsk && small_ && !needs_asked_ && !work_) say("question %s", needs_question());
  if (screen_ == kNeeds && !small_)
    for (size_t i = 0; i < rows_.size(); ++i)
      say("row %s", g_.needs[i].title + ": " + (rows_[i].where.empty() ? "missing, " + rows_[i].why : "found at " + rows_[i].where));
  if (screen_ == kSaid)
    for (const std::string& w : result_.warnings) say("warning %s", w);
  hot_ = -1, focus_ = screen_ == kSaid ? 0 : -1;  // one button: Enter or A is enough
}

void Screen::blit_png(SDL_Texture* t, const SDL_FRect& d) { SDL_RenderTexture(ren_, t, nullptr, &d); }

void Screen::plate(const Button& b, bool hot) {
  const SDL_FRect r{static_cast<float>(b.r.x), static_cast<float>(b.r.y), static_cast<float>(b.r.w), static_cast<float>(b.r.h)};
  auto fill = [&](SDL_Color c, const SDL_FRect& f) {
    SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, 255);
    SDL_RenderFillRect(ren_, &f);
  };
  auto edge = [&](SDL_Color c) {
    SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, 255);
    SDL_RenderRect(ren_, &r);
  };
  const int cx = b.r.x + b.r.w / 2, cy = b.r.y + b.r.h / 2;
  int big = b.r.h >= 50 ? 20 : b.r.h >= 38 ? 17 : 16;
  while (big > 11 && title_.width(b.label, big) > b.r.w - 16) --big;  // a wide font's label fits its button
  if (b.style == kLink) {  // words in the accent, underlined
    const SDL_Color c = hot ? mix(t_.accent, t_.text, 1, 2) : t_.accent;
    title_.draw(ren_, b.label, big, c, b.r.x, cy, -1);
    fill(c, {static_cast<float>(b.r.x), cy + big / 2.0f + 2, static_cast<float>(title_.width(b.label, big)), 1});
    return;
  }
  SDL_Color words = !b.enabled ? t_.dim : hot ? t_.accent : t_.plate_text;
  if (b.style == kPrimary && b.enabled) {
    fill(hot ? mix(t_.accent, SDL_Color{255, 255, 255, 255}, 1, 5) : t_.accent, r);
    words = t_.on_accent;
  } else if (plate_) {
    const Uint8 m = !b.enabled ? 90 : hot ? 255 : 215;
    SDL_SetTextureColorMod(plate_, m, m, m);
    if (t_.plate_slice > 0) {
      const float s = static_cast<float>(t_.plate_slice);
      SDL_RenderTexture9Grid(ren_, plate_, nullptr, s, s, s, s, 1.0f, &r);
    } else {
      SDL_RenderTexture(ren_, plate_, nullptr, &r);
    }
    if (hot) edge(t_.accent);
  } else {
    fill(b.enabled ? (hot ? mix(t_.plate_colour, t_.plate_edge, 1, 3) : t_.plate_colour) : t_.plate_off, r);
    edge(hot ? t_.accent : t_.plate_edge);
  }
  if (b.sub.empty()) {
    title_.draw(ren_, b.label, big, words, cx, cy + 1);
  } else {
    title_.draw(ren_, title_.fit(b.label, big, b.r.w - 20), big, words, cx, cy - 10);
    body_.draw(ren_, body_.fit(b.sub, 13, b.r.w - 20), 13, b.enabled ? t_.dim : t_.plate_off, cx, cy + 10);
  }
}

// The band across the top: the badge and the game's title (and the setup window's second line).
void Screen::draw_head(int w, int h, int badge, int size) {
  const SDL_FRect top{0, 0, static_cast<float>(w), static_cast<float>(h)};
  if (band_) {
    blit_png(band_, top);
  } else {
    SDL_SetRenderDrawColor(ren_, t_.band_colour.r, t_.band_colour.g, t_.band_colour.b, 255);
    SDL_RenderFillRect(ren_, &top);
  }
  SDL_SetRenderDrawColor(ren_, t_.rule.r, t_.rule.g, t_.rule.b, 255);
  const SDL_FRect line{0, static_cast<float>(h), static_cast<float>(w), 1};
  SDL_RenderFillRect(ren_, &line);
  const std::string name = t_.header.empty() ? upper(g_.title) : t_.header;
  int x = 24;
  if (badge_)
    blit_png(badge_, badge_fit(badge_, {24.0f, (h - badge) / 2.0f, static_cast<float>(badge), static_cast<float>(badge)})), x += badge + 14;
  const int room = w - x - (small_ ? 24 : 160);
  while (size > 14 && title_.width(name, size) > room) --size;
  if (small_) {
    title_.draw(ren_, name, size, t_.text, x, h / 2, -1);
  } else {
    title_.draw(ren_, name, size, t_.text, x, h / 2 - 9, -1);
    title_.draw(ren_, o_.in_use.empty() && screen_ != kSaid ? "SETUP  \xC2\xB7  THE GAME NEEDS ITS ORIGINAL FILES" : "SETUP  \xC2\xB7  GAME FILES", 13,
                t_.accent, x + 1, h / 2 + 15, -1);
  }
}

void Screen::panel(int y, int h, const char* label) {
  const SDL_FRect r{static_cast<float>(kCx), static_cast<float>(y), static_cast<float>(kCw), static_cast<float>(h)};
  SDL_SetRenderDrawColor(ren_, t_.panel.r, t_.panel.g, t_.panel.b, 255);
  SDL_RenderFillRect(ren_, &r);
  SDL_SetRenderDrawColor(ren_, t_.rule.r, t_.rule.g, t_.rule.b, 255);
  SDL_RenderRect(ren_, &r);
  title_.draw(ren_, label, 14, t_.accent, kCx + 16, y + 18, -1);
}

// The status line, the path in use in it shortened so that it is one line and the file's name can be read.
std::string Screen::status_words() {
  const size_t at = o_.in_use.empty() || body_.width(status_, 15) <= kCw ? std::string::npos : status_.find(o_.in_use);
  if (at == std::string::npos) return status_;
  std::string words = status_;
  const int room = kCw - body_.width(words.erase(at, o_.in_use.size()), 15);
  return words.insert(at, rekit::name_kept(o_.in_use, body_.fit(o_.in_use, 15, room, 3), room,
                                           [this](const std::string& s) { return body_.width(s, 15); }));
}

// With no download to offer, two boxes share the three's room, below the words and the status whatever they need.
Screen::FileRooms Screen::file_rooms() {
  FileRooms r;
  if (r.download = detail::offers_download(g_); r.download) return r;
  const int skip = body_.line_skip(15), end = 478, gap = 12;
  const size_t lines = body_.wrap(find_words(), 15, kCw).size(), status = body_.wrap(status_words(), 15, kCw).size();
  r.found = std::max(r.found, 96 + 6 + static_cast<int>(lines + status) * skip - skip / 2 + 4);
  const int spare = (end - gap - r.found - r.found_h - r.own_h) / 2;
  r.found_h += spare, r.own = r.found + r.found_h + gap, r.own_h = end - r.own;
  r.found_in = r.found + spare / 2, r.own_in = r.own + spare / 2;
  return r;
}

void Screen::draw_files() {
  int y = 96;
  y += body_.draw_wrapped(ren_, find_words(), 15, t_.text, kCx, y, kCw, -1);
  if (!status_.empty()) body_.draw_wrapped(ren_, status_words(), 15, status_good_ ? t_.good : t_.bad, kCx, y + 6, kCw, -1);
  panel(rooms_.found, rooms_.found_h, "FOUND ON THIS COMPUTER");
  if (!found_here_.empty()) {
    title_.draw(ren_, "A COPY OF " + upper(g_.title), 15, t_.ready, kCx + 16, rooms_.found_in + 36, -1);
    body_.draw(ren_, body_.fit(found_here_, 14, kCw - 200, 3), 14, t_.dim, kCx + 16, rooms_.found_in + 60, -1);
  } else {
    body_.draw(ren_, look_shown_ ? "Looking on this computer..." : searched_ ? "No copy was found on this computer." : "SEARCH AGAIN looks on this computer.", 15, t_.dim,
               kCx + 16, rooms_.found_in + 48, -1);
  }
  panel(rooms_.own, rooms_.own_h, "USE MY OWN COPY");
  body_.draw(ren_, body_.fit(detail::own_words(g_), 15, kCw - 32), 15, t_.dim, kCx + 16, rooms_.own_in + 38, -1);
  if (rooms_.download) {
    panel(390, 88, "DOWNLOAD THEM");
    if (!offer_.empty()) {
      const OriginalSource& o = offer_.front();
      title_.draw(ren_, "THE ORIGINAL GAME FILES", 15, t_.text, kCx + 16, 424, -1);
      body_.draw(ren_, body_.fit((o.note.empty() ? std::string("From the game's catalog") : "From " + o.note) + "  \xC2\xB7  " +
                                     detail::megabytes(o.size), 14, kCw - 220),
                 14, t_.dim, kCx + 16, 448, -1);
    } else {
      body_.draw(ren_, catalog_asked_ ? "Asking the game's catalog..." : "No download is available right now.", 15, t_.dim, kCx + 16, 436, -1);
    }
  }
  std::string notice = o_.notice;
  if (const size_t at = own_at_.empty() ? std::string::npos : notice.find(own_at_); at != std::string::npos)
    notice.replace(at, own_at_.size(), body_.fit(own_at_, 14, 400, 3));  // two lines are left for it
  if (!notice.empty()) body_.draw_wrapped(ren_, notice, 14, t_.bad, kCx, 500, kCw, -1);
}

// A work's title, what it works on, the bar and its percent, the stage and the file.
void Screen::draw_progress(int x, int y, int w, bool small) {
  Progress p;
  std::string title, sub;
  if (work_) {
    std::lock_guard<std::mutex> g(work_->m);
    p = work_->progress, title = work_->title, sub = work_->sub;
    if (!p.from.empty()) {  // where the bytes come from now (a download left for the next source): from "From " on
      const size_t at = sub.find("From ");
      sub = (at == std::string::npos ? std::string() : sub.substr(0, at)) + p.from;
    }
  } else if (screen_ == kAsking) {
    title = "GETTING THE ORIGINAL GAME FILES", sub = "Asking the game's catalog...";
  } else if (screen_ == kNeedAsk) {
    title = "GETTING READY", sub = "Asking the game's catalog for the other games' files...";
  }
  if (screen_ == kLooking) title = "LOOKING FOR THE GAME FILES", sub = "On this computer and its drives.";
  title_.draw(ren_, title_.fit(title, small ? 20 : 26, w), small ? 20 : 26, t_.accent, x, y, -1);
  body_.draw(ren_, body_.fit(sub, 14, w, 3), 14, t_.dim, x, y + 26, -1);
  const float f = static_cast<float>(std::clamp(p.fraction, 0.0, 1.0));
  if (screen_ == kLooking) return void(body_.draw_wrapped(ren_, "A drive that is slow to answer can take a few seconds. Or pick your own copy now.", 15, t_.text, x, y + 56, w, -1));
  const int bw = w - 56;
  const SDL_FRect bar{static_cast<float>(x), y + 46.0f, static_cast<float>(bw), 14}, in{x + 1.0f, y + 47.0f, (bw - 2) * f, 12};
  SDL_SetRenderDrawColor(ren_, t_.bg.r, t_.bg.g, t_.bg.b, 255);
  SDL_RenderFillRect(ren_, &bar);
  SDL_SetRenderDrawColor(ren_, t_.rule.r, t_.rule.g, t_.rule.b, 255);
  SDL_RenderRect(ren_, &bar);
  SDL_SetRenderDrawColor(ren_, t_.accent.r, t_.accent.g, t_.accent.b, 255);
  SDL_RenderFillRect(ren_, &in);
  char pct[16];
  std::snprintf(pct, sizeof pct, "%d%%", static_cast<int>(std::lround(p.fraction * 100)));
  title_.draw(ren_, pct, 15, t_.text, x + w, y + 53, 1);
  body_.draw(ren_, body_.fit(p.stage, 15, w), 15, t_.text, x, y + 80, -1);
  body_.draw(ren_, body_.fit(p.message, 13, w), 13, t_.dim, x, y + 100, -1);
}

void Screen::draw() {
  const int w = lw(), h = lh();
  int pw = 0, ph = 0;
  SDL_GetCurrentRenderOutputSize(ren_, &pw, &ph);
  const float scale = std::max(1.0f, std::min(static_cast<float>(pw) / w, static_cast<float>(ph) / h));
  title_.set_scale(scale), body_.set_scale(scale);
  SDL_SetRenderDrawColor(ren_, 0, 0, 0, 255);
  SDL_RenderClear(ren_);
  SDL_SetRenderDrawColor(ren_, t_.bg.r, t_.bg.g, t_.bg.b, 255);
  const SDL_FRect all{0, 0, static_cast<float>(w), static_cast<float>(h)};
  SDL_RenderFillRect(ren_, &all);
  if (background_) {  // scaled to cover
    float tw = 0, th = 0;
    SDL_GetTextureSize(background_, &tw, &th);
    const float k = std::max(w / tw, h / th);
    blit_png(background_, {(w - tw * k) / 2, (h - th * k) / 2, tw * k, th * k});
  }
  if (small_) {
    draw_head(w, 56, 32, 22);
    if (screen_ == kSaid) {
      draw_said(true);
    } else if (screen_ == kNeedAsk && !needs_asked_ && !work_) {  // the needs' one question
      title_.draw(ren_, "MORE GAME FILES NEEDED", 20, t_.accent, 24, 86, -1);
      const int th = body_.draw_wrapped(ren_, needs_question(), 15, t_.text, 24, 108, w - 48, -1);
      uint64_t size = 0;
      std::string note;
      for (const NeedRow& r : rows_)
        if (r.where.empty() && !r.sources.empty()) size += r.sources.front().size, note = note.empty() ? r.sources.front().note : note;
      body_.draw(ren_, detail::megabytes(size) + (note.empty() ? std::string() : "  \xC2\xB7  from " + note), 14, t_.dim, 24,
                 std::min(108 + th + 14, 190), -1);
    } else {
      draw_progress(24, 86, w - 48, true);
    }
  } else {
    draw_head(w, kHeadH, 44, 28);
    // The list of sections: GAME FILES, selected (the later sections come with the in-game menu).
    const SDL_FRect nav{0, kHeadH + 1.0f, kNavW, static_cast<float>(h - kHeadH - 1)}, sel{0, kHeadH + 13.0f, kNavW, 40},
        bar{0, kHeadH + 13.0f, 3, 40}, line{kNavW, kHeadH + 1.0f, 1, static_cast<float>(h - kHeadH - 1)};
    SDL_SetRenderDrawColor(ren_, t_.band_colour.r, t_.band_colour.g, t_.band_colour.b, 255);
    SDL_RenderFillRect(ren_, &nav);
    const SDL_Color s = t_.nav_on;
    SDL_SetRenderDrawColor(ren_, s.r, s.g, s.b, 255);
    SDL_RenderFillRect(ren_, &sel);
    SDL_SetRenderDrawColor(ren_, t_.accent.r, t_.accent.g, t_.accent.b, 255);
    SDL_RenderFillRect(ren_, &bar);
    SDL_SetRenderDrawColor(ren_, t_.rule.r, t_.rule.g, t_.rule.b, 255);
    SDL_RenderFillRect(ren_, &line);
    title_.draw(ren_, "GAME FILES", 16, t_.text, 20, kHeadH + 33, -1);
    switch (screen_) {
      case kFiles:
      case kLooking:
      case kAsking: draw_files(); break;
      case kList: draw_list(); break;
      case kSaid: draw_said(true); break;
      case kNeeds:
      case kNeedAsk: draw_needs(); break;
      case kConfirm: {
        title_.draw(ren_, "USE THESE GAME FILES?", 22, t_.accent, kCx, 108, -1);
        const int th = body_.draw_wrapped(ren_, confirm_text_, 15, t_.text, kCx, 216, kCw, -1);
        body_.draw(ren_, (confirm_in_place_ ? "Played from " : "Into ") + body_.fit(confirm_into_, 15, kCw - (g_.file_in_place ? 90 : 40), 3), 15, t_.accent, kCx,
                   std::min(216 + th + 10, 312), -1);
        if (!status_.empty()) body_.draw_wrapped(ren_, status_, 15, status_good_ ? t_.good : t_.bad, kCx, 396, kCw, -1);
        break;
      }
      case kWorking:
        draw_progress(kCx, 116, kCw, false);
        body_.draw(ren_, "Cancel stops within a file and changes nothing.", 14, t_.dim, kCx, 392, -1);
        break;
    }
  }
  const int hot = focus_ >= 0 ? focus_ : hot_;
  for (size_t i = 0; i < buttons_.size(); ++i) plate(buttons_[i], static_cast<int>(i) == hot && buttons_[i].enabled);
  if (ask_pending_ && !use_list()) {  // the frame left on screen while the system's picker comes up
    const SDL_FRect box{w / 2 - 150.0f, h - 42.0f, 300, 30};
    SDL_SetRenderDrawColor(ren_, t_.panel.r, t_.panel.g, t_.panel.b, 255);
    SDL_RenderFillRect(ren_, &box);
    SDL_SetRenderDrawColor(ren_, t_.accent.r, t_.accent.g, t_.accent.b, 255);
    SDL_RenderRect(ren_, &box);
    body_.draw(ren_, ask_folder_ ? "Opening the folder picker..." : "Opening the file picker...", 14, t_.accent, w / 2, h - 27);
  }
}

void Screen::play(const Sound& s) {
  if (!s.buf || o_.hidden || kit_test_mode()) return;  // a test run is silent, its window shown or not
  if (!audio_ && !audio_tried_) {
    audio_tried_ = true;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO))
      audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &s.spec, nullptr, nullptr);
    if (audio_) SDL_ResumeAudioStreamDevice(audio_);
  }
  if (!audio_) return;
  SDL_SetAudioStreamFormat(audio_, &s.spec, nullptr);
  SDL_SetAudioStreamGain(audio_, s.gain);
  SDL_ClearAudioStream(audio_);
  SDL_PutAudioStreamData(audio_, s.buf, static_cast<int>(s.len));
}

void Screen::ask_file(int what) {
  {
    std::lock_guard<std::mutex> g(pick_.m);
    pick_.what = what, pick_.path.clear(), pick_.answered = pick_.cancelled = pick_.failed = false;
  }
  asking_ = ask_pending_ = true, ask_folder_ = false;
}
void Screen::ask_folder(int what) {
  ask_file(what);
  ask_folder_ = true;
}

void Screen::open_picker() {
  ask_pending_ = false, ask_at_ = SDL_GetTicksNS();
  if (use_list()) return asking_ = false, open_list("");
  say("the %s picker asked for", ask_folder_ ? "folder" : "file");
  static const SDL_DialogFileFilter kFiles[] = {{"Your copy: a download, an image or any file of the game", "*"}};
  const char* check = SDL_getenv("REKIT_SETUP_PICKER");
  if (check && (std::strcmp(check, "cancel") == 0 || std::strcmp(check, "fail") == 0)) {
    static const char* const kNone[] = {nullptr};
    Pick::done(&pick_, *check == 'c' ? kNone : nullptr, 0);
  } else if (check && std::strncmp(check, "path:", 5) == 0) {  // checks: the picker's answer as given
    const char* list[] = {check + 5, nullptr};
    Pick::done(&pick_, list, 0);
  } else {
    PickerAsk a;
    a.kind = ask_folder_ ? PickerKind::kOpenFolder : PickerKind::kOpenFile;
    a.done = Pick::done, a.user = &pick_, a.parent = win_;
    if (!ask_folder_) a.filters = kFiles, a.filter_count = 1;
#if defined(__APPLE__)
    // The automatic search leaves the Mac's protected folders alone (search.h); the picker opens in Downloads, where a
    // player's disc image or download is, and what the player picks there is granted without a question.
    static std::string downloads;
    if (const char* home = std::getenv("HOME"); home && *home) downloads = std::string(home) + "/Downloads", a.start = downloads.c_str();
#endif
    if (!::rekit::sdl::open_picker(a)) say("no picker in a run no player is at: cancelled");
  }
}

// ---- The kit's own file list (DESIGN.md) ----

// Asked at each pick: the list in place of the system's window.
bool Screen::use_list() const {
  return g_.file_list.on && !SDL_getenv("REKIT_SETUP_PICKER") && (pad_last_ || no_picker_ || !picker_possible()());
}

// Where the list last was, or its places; `status`: why it is open, or what was wrong with the last pick.
void Screen::open_list(const std::string& status) {
  if (screen_ != kList && picked_.empty()) list_over_ = screen_, list_over_status_ = status_, list_over_good_ = status_good_;
  picked_.clear(), held_ = 0;
  {
    std::lock_guard<std::mutex> g(pick_.m);
    list_what_ = pick_.what;
  }
  list_.open(detail::list_filter(g_, ask_folder_, list_what_ >= kNeedRow));
  status_ = status, status_good_ = false, screen_ = kList;
  list_view(), layout();
  list_shown();
}

void Screen::close_list() {
  list_.close();
  held_ = 0, screen_ = list_over_, status_ = list_over_status_, status_good_ = list_over_good_;
  layout();
}

void Screen::list_shown() {
  std::string names;
  const auto& rows = list_.rows();
  for (size_t i = 0; i < rows.size() && i < 12; ++i) names += (i ? ", " : "") + rows[i].name;
  if (rows.size() > 12) names += ", ... (" + std::to_string(rows.size()) + ")";
  say(list_.waiting() ? "list %s (reading): %s" : "list %s: %s", list_.where().empty() ? "places" : list_.where(), names);
  if (!list_.says().empty()) say("list says %s", list_.says());
}

void Screen::list_press() {
  fs::path at;
  status_.clear();
  if (!list_.press(&at)) return list_view(), list_shown();
  std::string path;
  if (!narrow(at, &path)) {
    status_ = "This program can't open a name with those letters. Give the file or its folder a plainer name first.", status_good_ = false;
    return say("status %s", status_);
  }
  say("list pick %s", path);
  list_.close();
  const std::string why = list_over_status_;  // of the screen below, which a pick for it lays out again
  picked_ = path, screen_ = list_over_, status_ = why, status_good_ = list_over_good_;
  picked(list_what_, path);
  if (!work_) picked_.clear();  // used at once (CHANGE FOLDER, a need's folder)
}

// A pick that can't be used: from the kit's own list, back on it with the reason; else the setup window with it.
void Screen::refused(const std::string& status, bool good) {
  if (picked_.empty()) return to_full(status, good);
  open_list(status);
  status_good_ = good;
}

void Screen::draw_list() {
  const bool folder = ask_folder_;
  title_.draw(ren_, list_what_ == kInstallTo ? "PICK WHERE THE GAME GOES" : folder ? "PICK A FOLDER" : "PICK A FILE", 22, t_.accent, kCx, 98, -1);
  const std::string where = list_.where();
  body_.draw(ren_, where.empty() ? "Where to look:" : body_.fit(where, 14, kCw - 90), 14, t_.dim, kCx, 122, -1);
  const std::string& words = list_.says().empty() ? status_ : list_.says();
  const int size = body_.wrap(words, 15, kCw).size() > 2 ? 13 : 15;
  if (!words.empty()) body_.draw_wrapped(ren_, words, size, list_.says().empty() && status_good_ ? t_.good : t_.bad, kCx, 144, kCw, -1);
  const SDL_FRect box{static_cast<float>(kCx), static_cast<float>(kListY), static_cast<float>(kCw), kRowH * kListRows + 4.0f};
  auto fill = [&](SDL_Color c, const SDL_FRect& f) {
    SDL_SetRenderDrawColor(ren_, c.r, c.g, c.b, 255);
    SDL_RenderFillRect(ren_, &f);
  };
  fill(t_.panel, box);
  SDL_SetRenderDrawColor(ren_, t_.rule.r, t_.rule.g, t_.rule.b, 255);
  SDL_RenderRect(ren_, &box);
  const auto& rows = list_.rows();
  const int n = static_cast<int>(rows.size());
  list_top_ = std::clamp(list_top_, 0, std::max(0, n - kListRows));
  for (int i = list_top_; i < std::min(n, list_top_ + kListRows); ++i) {
    const detail::ListRow& r = rows[static_cast<size_t>(i)];
    const float y = kListY + 2.0f + kRowH * (i - list_top_), x = kCx + 14.0f;
    const bool on = i == list_.at(), file = r.kind == detail::ListRow::kFile, use = r.kind == detail::ListRow::kUse;
    if (on) fill(t_.nav_on, {kCx + 1.0f, y, kCw - 2.0f, kRowH}), fill(t_.accent, {kCx + 1.0f, y, 3, kRowH});
    const SDL_Color c = on ? t_.text : file || use ? t_.text : mix(t_.text, t_.dim, 1, 2);
    const SDL_Color mark = on || use ? t_.accent : t_.dim;
    if (r.kind == detail::ListRow::kFolder) fill(mark, {x, y + 8, 7, 3}), fill(mark, {x, y + 10, 16, 10});
    else if (r.kind == detail::ListRow::kPlace) fill(mark, {x, y + 11, 16, 7});
    else if (file) fill(mark, {x + 2, y + 7, 11, 14});
    const int tx = use ? kCx + 14 : kCx + 42, mid = static_cast<int>(y) + kRowH / 2;
    const int room = kCw - (tx - kCx) - (file ? 120 : 30);
    if (use) title_.draw(ren_, r.name, 15, t_.accent, tx, mid, -1);
    else body_.draw(ren_, body_.fit(r.name, 16, room), 16, c, tx, mid, -1);
    if (file) body_.draw(ren_, detail::megabytes(r.size), 14, t_.dim, kCx + kCw - 20, mid, 1);
  }
  if (n > kListRows) {
    const float all = box.h - 4, h = std::max(16.0f, all * kListRows / n);
    fill(t_.dim, {box.x + box.w - 7, box.y + 2 + (all - h) * list_top_ / (n - kListRows), 4, h});
  }
  if (list_.waiting()) body_.draw(ren_, "Looking...", 14, t_.accent, kCx + kCw, 122, 1);
  else if (n == 0)
    body_.draw(ren_, where.empty() ? "No place to look in was found." : "There is nothing here that could be the game's.", 15,
               t_.dim, kCx + kCw / 2, kListY + 60);
  std::string press = "ENTER", back = "ESC";
  if (pad_last_ && SDL_GetGamepadFromID(pad_)) {
    press = pad_print(pad_, PadPress::kAccept), back = pad_print(pad_, PadPress::kBack);
    if (press.empty()) press = "THE BOTTOM BUTTON", back = "THE RIGHT BUTTON";
  }
  if (const std::string h = press + ", " + back; h != list_hint_) list_hint_ = h, say("hint %s", h);
  body_.draw(ren_, press + ": open   \xC2\xB7   " + back + ": back" + (n > kListRows ? "   \xC2\xB7   " + std::to_string(list_.at() + 1) + " of " + std::to_string(n) : ""),
             14, t_.dim, kCx + kCw, 498, 1);
}

int Screen::list_row(float x, float y) const {
  if (x < kCx || x >= kCx + kCw || y < kListY + 2 || y >= kListY + 2 + kRowH * kListRows) return -1;
  const int row = list_top_ + static_cast<int>(y - kListY - 2) / kRowH;
  return row < static_cast<int>(list_.rows().size()) ? row : -1;
}

// Which device is in use, controllers opened as they come, and a direction held (the list's: the D-pad or left stick).
void Screen::pad_event(const SDL_Event& e) {
  int dir = 0;
  if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
    SDL_OpenGamepad(e.gdevice.which);
  } else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_WHEEL) {
    pad_last_ = false;
  } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
    pad_last_ = true, pad_ = e.gbutton.which;
    if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) dir = 1;
    else if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP) dir = -1;
    if (dir != 0) held_ = dir, held_stick_ = false, held_next_ = SDL_GetTicksNS() + kHoldFirst;
  } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
    if (!held_stick_ && (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP)) held_ = 0;
  } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
    held_ = 0;
  } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY && g_.file_list.on) {
    const int v = e.gaxis.value;
    if (v >= kAxisPress || v <= -kAxisPress) {
      dir = v > 0 ? 1 : -1;
      if (held_ == dir && held_stick_) return;
      pad_last_ = true, pad_ = e.gaxis.which;
      held_ = dir, held_stick_ = true, held_next_ = SDL_GetTicksNS() + kHoldFirst;
      if (!asking_ && !work_ && screen_ != kAsking) nav(dir);
    } else if (held_stick_ && v < kAxisLetGo && v > -kAxisLetGo) {
      held_ = 0;
    }
  }
}

// REKIT_SETUP_NAV's next step, once nothing is at work.
void Screen::step_nav() {
  if (nav_left_.empty() || asking_ || work_ || look_ || (screen_ == kList && list_.waiting())) return;
  const std::string s = nav_left_.front();
  nav_left_.erase(nav_left_.begin());
  nav_step(s);
}

void Screen::nav_step(const std::string& s) { nav(s == "next" ? 1 : s == "prev" ? -1 : s == "press" ? 2 : s == "back" ? 3 : 0); }

std::vector<std::string> Screen::steps(const std::string& all) {
  std::vector<std::string> out;
  for (size_t at = 0; at <= all.size();) {
    const size_t comma = std::min(all.find(',', at), all.size());
    out.push_back(all.substr(at, comma - at)), at = comma + 1;
  }
  return out;
}

// REKIT_SETUP_NAV's steps with no wait between them, but for a search's end.
void Screen::nav_batch() {
  while (!nav_batch_.empty() && !look_ && !done_) {
    const std::string s = nav_batch_.front();
    nav_batch_.erase(nav_batch_.begin());
    nav_step(s);
  }
}

// REKIT_SETUP_FIND's way (the screen before 2026-11-27): the search's copy looked at and confirmed, else the picker.
void Screen::search() {
  look_here();
  if (!found_here_.empty()) return look_at(found_here_);  // offered, to copy in or pass over
  status_ = "Not found on this computer. Pick it: " + what_to_pick() + ".", status_good_ = true;
  screen_ = kFiles, layout();
  ask_file(kFind);
}

// The search, waited for: its find kept for the look.
void Screen::look_here() {
  start_search();
  while (!look_->wait(1000)) {}
  take_search();
}

void Screen::start_search() {
  if (look_) stop_search();
  SDL_GetBasePath();  // SDL keeps it from its first call, which the search's thread shouldn't be
  look_at_ = SDL_GetTicksNS(), look_shown_ = 0;
  look_ = std::make_unique<Search>(g_, o_.program_dir, o_.user_folder);
}

void Screen::take_search() {
  {
    std::lock_guard<std::mutex> l(look_->s->m);
    found_here_ = look_->s->at, searched_found_ = std::move(look_->s->found);
  }
  look_.reset(), look_shown_ = 0, searched_ = true;
  searched_stamp_ = searched_found_.unpacked ? detail::stamp(found_here_) : std::string();
}

// The player chose something else, or quits: what the search finds from here on is not used.
void Screen::stop_search() {
  *look_->stop = true;
  look_left_ = std::move(look_);
  look_shown_ = 0, look_first_ = false;
}

// SEARCH AGAIN: FOUND ON THIS COMPUTER filled in once it ends (step_search), nothing else.
void Screen::search_here() {
  if (!look_) start_search();
}

// Each frame: a search that takes its time is said, and one that ended is used, once the screen it is for is there
// (the picker or the kit's own list may be open over it).
void Screen::step_search() {
  if (!look_) return;
  const Uint64 now = SDL_GetTicksNS();
  const bool there = !asking_ && (screen_ == kFiles || screen_ == kLooking);
  if (!look_shown_ && there && now - look_at_ >= kLookQuiet) {
    look_shown_ = now;
    say("%s", "search: looking");
    if (screen_ == kFiles) status_ = kLookingWords, status_good_ = true;
    std::string all;
    all.swap(nav_look_);
    for (const std::string& step : steps(all))
      if (!done_) nav_step(step);
    return;
  }
  if (!there || (look_shown_ && now - look_shown_ < kLookShown) || !look_->wait(0)) return;
  const bool first = look_first_;
  look_first_ = false;
  take_search();
  if (first) {
    first_start();
  } else {
    say("search: %s", found_here_.empty() ? "none" : found_here_);
    status_ = found_here_.empty() ? "No copy of " + g_.title + " was found on this computer."
                                  : "A copy was found on this computer. USE THIS to use it.";
    status_good_ = true;
    // The button under the pointer or in focus stays so: a press may be on its way.
    const auto id = [&](int at) { return at >= 0 && at < static_cast<int>(buttons_.size()) ? buttons_[at].id : 0; };
    const int hot = id(hot_), focus = id(focus_);
    layout();
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
      if (buttons_[i].id == hot) hot_ = i;
      if (buttons_[i].id == focus && focus != kSearch) focus_ = i;
    }
  }
}

// The first start's search has ended and the player chose nothing meanwhile: the copy found used at once, else the
// catalog's download once it answers, else the setup window.
void Screen::first_start() {
  say(found_here_.empty() ? "start: no copy found on this computer" : "start: a copy found at %s", found_here_);
  if (!catalog_tried_) ask_catalog();
  if (!found_here_.empty()) {
    use_found_ = looking_found_ = true;
    look_at(found_here_);
  } else if (catalog_asked_) {
    download_at_once_ = true;
    screen_ = kAsking, layout();
  } else {
    to_full("No copy of " + g_.title + " was found on this computer.", true);
  }
}

void Screen::start_work(std::unique_ptr<Work> w, std::function<InstallResult(const ProgressFn&)> op) {
  if (look_) stop_search();
  if (std::shared_ptr<Search> left = std::move(look_left_))  // the two would ask the game's hooks side by side
    op = [left, op = std::move(op)](const ProgressFn& f) {
      for (int i = 0; i < 20 && !left->wait(50) && f({}); ++i) {}
      return op(f);
    };
  work_ = std::move(w);
  say("work: %s", work_->title);
  work_->start(std::move(op));
  screen_ = kWorking, layout();
  if (!nav_install_.empty() && work_->kind != Work::kLook) {  // REKIT_SETUP_NAV_INSTALL: once an install or download runs
    std::string all;
    all.swap(nav_install_);
    for (const std::string& step : steps(all))
      if (!done_) nav_step(step);
  }
}

// `file`: the picked file itself when `path` is the folder standing for it (only with the game's find hook).
void Screen::look_at(const std::string& path, const std::string& file) {
  found_ = std::make_shared<Found>(), copy_it_ = false;
  auto w = std::make_unique<Work>();
  w->kind = Work::kLook;
  w->title = "LOOKING AT YOUR GAME";
  w->sub = downloaded_.empty() ? path : download_sub();
  auto found = found_;
  const bool seen = searched_found_.unpacked && path == found_here_ && file.empty() && detail::stamp(path) == searched_stamp_;
  if (seen) *found = searched_found_;
  searched_found_ = Found();
  const Game* game = &g_;  // the caller's, kept for the whole of run_setup
  start_work(std::move(w), settled([path, file, found, game, seen, list = !picked_.empty()](const ProgressFn& f) {
    if (seen) {
      InstallResult r;
      r.ok = true;
      return r;
    }
    std::string source = path, itself = file;
    if (list) detail::pick_source(*game, path, &source, &itself);
    return detail::look(*game, source, itself, found.get(), f);
  }));
}

// `op` on a pick from the kit's own list, which can't show that a file is still being copied: waited for before `op`,
// and after an `op` that failed when the file has changed meanwhile. Any other work: `op` as it is.
std::function<InstallResult(const ProgressFn&)> Screen::settled(std::function<InstallResult(const ProgressFn&)> op) const {
  if (picked_.empty()) return op;
  return [op = std::move(op), pick = picked_](const ProgressFn& f) {
    const std::vector<fs::path> files = detail::picked_files(pick);
    InstallResult r;
    for (;;) {
      bool said = false;
      for (const fs::path& p : files)
        if (!detail::wait_settled(p, [&](uint64_t size) {
              said = true;
              return f({"Waiting for the file to finish copying", 0, detail::megabytes(size) + " so far"});
            }))
          return r.cancelled = true, r.summary = "Stopped. Nothing was changed.", r;
      if (said) f({"", 0, ""});
      std::string before, after;
      for (const fs::path& p : files) before += detail::stamp(p) + "\n";
      r = op(f);
      for (const fs::path& p : files) after += detail::stamp(p) + "\n";
      if (r.ok || r.cancelled || before == after) return r;
    }
  };
}

void Screen::picked(int what, const std::string& path) {
  if (what >= kNeedRow) {  // a need's pick: a folder holding its files is read there; else installed from
    const size_t i = static_cast<size_t>((what - kNeedRow) / 8);
    if (i >= rows_.size()) return;
    const Need& n = g_.needs[i];
    std::string why;
    if ((what - kNeedRow) % 8 == kRowFolder && n.accept && n.accept(path, &why)) {
      rows_[i].where = path, rows_[i].why.clear();
      say("needs: %s picked at %s, read there", n.title, path);
      return to_needs(needs_found() ? "Everything is found: PLAY to go on." : "", true);
    }
    return need_from(i, path);
  }
  if (what == kInstallTo) {  // the game's own folder (game_folder_in)
    into_ = fs::path(game_folder_in(path, g_.folder_key, g_.folder_name)).make_preferred().string();
    say("%s goes into %s", g_.title, into_);
    confirm_text();
    status_.clear();
    return layout();
  }
  if (!picked_.empty()) return look_at(path);  // its drive may be slow: pick_source on the look's thread
  std::string source, file;
  detail::pick_source(g_, path, &source, &file);
  look_at(source, file);
}

// The game's catalog asked for its original sources, on a thread of its own (the screen is usable meanwhile).
void Screen::ask_catalog() {
  catalog_tried_ = true;
  if (!detail::offers_download(g_)) return;
  std::vector<std::string> catalogs = g_.original_catalogs;
  if (kit_test_mode()) {  // a game's test run: no network (only a check's file:/// catalog)
    catalogs.erase(std::remove_if(catalogs.begin(), catalogs.end(),
                                  [&](const std::string& a) { return !allow_file_ || a.rfind("file:///", 0) != 0; }),
                   catalogs.end());
    if (catalogs.empty()) return say("original: not asked (RE_KIT_TEST: no network)");
  }
  catalog_asked_ = true;
  std::string error;
  original_dir_ = original_dir(o_.temp_dir, g_.id, &error);
  if (original_dir_.empty()) {
    catalog_why_ = error, catalog_done_ = true;
    return;
  }
  say("original: asking %s for %s", catalogs.front(), g_.original_key);
  const std::vector<std::string> keys = g_.catalog_keys;
  const std::string key = g_.original_key, dir = original_dir_, version = g_.version;
  const bool allow = allow_file_;
  catalog_th_ = std::thread([this, catalogs, keys, key, dir, allow, version] {
    std::vector<OriginalSource> got;
    std::string why;
    catalog_sources(catalogs, keys, key, dir, allow, [this](double) { return !stop_.load(); }, &got, &why, version);
    std::lock_guard<std::mutex> g(catalog_m_);
    catalog_answer_ = std::move(got), catalog_why_ = why;
    catalog_done_ = true;
  });
}

// The catalog's answer, once: its sources offered under DOWNLOAD THEM (downloading at once in the first start's
// small window), or why none are.
void Screen::offer_download() {
  catalog_asked_ = false;
  if (catalog_th_.joinable()) catalog_th_.join();
  {
    std::lock_guard<std::mutex> g(catalog_m_);
    offer_ = catalog_answer_;
    if (offer_.empty()) say("original: none offered: %s", catalog_why_);
  }
  const bool at_once = download_at_once_;
  download_at_once_ = false;
  if (offer_.empty()) {
    tidy_original_dir(original_dir_), original_dir_.clear();
    if (at_once && screen_ == kAsking) to_full("No copy of " + g_.title + " was found on this computer, and none can be downloaded now.", true);
    else if (screen_ == kFiles) layout();
    return;
  }
  say("original: %s sources offered", std::to_string(offer_.size()));
  if (at_once && screen_ == kAsking) return start_download();
  if (screen_ == kFiles) layout();
  if (auto_download_ && screen_ == kFiles && !work_) auto_download_ = false, activate(kDownload);
}

// "From the Internet Archive · 625 MB": the first source's, the one tried first.
std::string Screen::download_sub() const {
  if (offer_.empty()) return {};
  const OriginalSource& o = offer_.front();
  return (o.note.empty() ? std::string("From the game's catalog") : "From " + o.note) + "  \xC2\xB7  " + detail::megabytes(o.size);
}

// The fetched file gone (installed, refused or passed over): only ever the kit's own, in its marked folder.
void Screen::drop_download() {
  if (downloaded_.empty()) return;
  std::error_code ec;
  fs::remove(downloaded_, ec);
  say("original: %s deleted", fs::path(downloaded_).filename().string());
  downloaded_.clear();
}

void Screen::start_download() {
  if (start_shared_copy()) return;
  std::string error;
  if (original_dir_.empty() && (original_dir_ = original_dir(o_.temp_dir, g_.id, &error)).empty()) {
    say("original: not downloaded: %s", error);
    const std::string why = "The game files could not be downloaded (" + error + ").";
    if (small_) return to_full(why, false);
    status_ = why, status_good_ = false;
    return layout();
  }
  drop_download();
  auto w = std::make_unique<Work>();
  w->kind = Work::kDownload;
  w->title = "GETTING THE ORIGINAL GAME FILES";
  w->sub = download_sub();
  const std::vector<OriginalSource> sources = offer_;
  const std::string dir = original_dir_;
  const bool allow = allow_file_;
  start_work(std::move(w), [sources, dir, allow](const ProgressFn& f) { return fetch_original(sources, dir, allow, f); });
}

// Before the first download, another family game's install made from one of the offered sources, copied and checked
// (rekit/shared_original.h); true when that copy has started. Tried once a screen.
bool Screen::start_shared_copy() {
  if (shared_tried_ || g_.source_files.empty()) return false;
  shared_tried_ = true;
  std::vector<SourceFiles> lists;
  for (const SourceFiles& l : g_.source_files)
    for (const OriginalSource& o : offer_)
      if (o.sha256 == l.sha256) {
        lists.push_back(l);
        break;
      }
  if (lists.empty()) return false;
  std::vector<std::string> shas;
  for (const SourceFiles& l : lists) shas.push_back(l.sha256);
  const std::vector<std::string> from = shared_original_candidates(g_.folder_key, shas, detail::shared_exclude(o_, out_dir()));
  if (from.empty()) return false;
  say("original: copying from %s", from.front());
  auto w = std::make_unique<Work>();
  w->kind = Work::kShared;
  w->title = "COPYING THE GAME FILES";
  w->sub = "From " + fs::path(from.front()).parent_path().filename().string();
  start_work(std::move(w), [lists, g = g_, folder = into_, o = o_](const ProgressFn& f) { return detail::shared_copy(g, lists, folder, o, f); });
  return true;
}

// ---- Other games' files (Game::needs; DESIGN.md, Other games a game needs) ----

namespace {

// A need installed from `source` (a download, a disc, an image) into that game's own place (install_need), the
// progress from `from` to 1.
InstallResult install_one(const Need& n, bool all_users, const std::string& user, const std::string& source,
                          const std::string& sha, const std::string& name, const ProgressFn& f, double from) {
  InstallResult r;
  if (!n.install) return r.summary = "this game can't install it", r;
  const NeedInstall ni = install_need(n.folder_name, n.folder_key, n.user_folder_name, all_users, user, sha, name,
                                      [&](const std::string& out, std::string* why) {
                                        return n.install(source, out, [&f, from](const Progress& p) {
                                          Progress q = p;
                                          q.fraction = from + p.fraction * (1 - from);
                                          return f(q);
                                        }, why, &r.warnings);
                                      });
  r.ok = ni.ok, r.cancelled = ni.cancelled, r.install_dir = ni.install;
  r.summary = ni.ok ? n.title + "'s game files are installed." : ni.busy ? "another setup is installing them (" + ni.why + ")" : ni.why;
  return r;
}

}  // namespace

// The game's own files are set: its needs next, or the end.
void Screen::ready(const std::string& install_dir) {
  result_.install_dir = install_dir;
  if (g_.needs.empty()) {
    finish();
    return;
  }
  start_needs();
}

// The setup worked: its end, or first its warnings. From here on closing the window is no cancel.
void Screen::finish() {
  result_.exit = kSetupReady;
  if (result_.warnings.empty() || !win_) return void(done_ = true);
  screen_ = kSaid, status_.clear();
  if (small_ && draw_said(false) > 204) small_ = false, size_window();
  layout();
}

// The warnings under the title; the bottom of the last line. Those with no room left are in the log (layout).
int Screen::draw_said(bool draw) {
  const int x = small_ ? 24 : kCx, w = small_ ? kSmallW - 48 : kCw, big = small_ ? 20 : 22, end = small_ ? 204 : 462;
  const std::string name = upper(g_.needed_by.empty() ? g_.title : g_.needed_by) + " IS SET UP";
  if (draw) title_.draw(ren_, title_.fit(name, big, w), big, t_.accent, x, small_ ? 82 : 108, -1);
  const auto height = [&](int size) {
    int h = 0;
    for (const std::string& s : result_.warnings) h += static_cast<int>(body_.wrap(s, size, w).size()) * body_.line_skip(size) + 8;
    return h - 8;
  };
  const int top = small_ ? 110 : 142, size = top + height(15) > end ? 13 : 15;
  if (!draw) return top + height(15);
  int y = top;
  for (const std::string& s : result_.warnings) {
    const int h = static_cast<int>(body_.wrap(s, size, w).size()) * body_.line_skip(size);
    if (y + h > end) break;
    body_.draw_wrapped(ren_, s, size, t_.text, x, y, w, -1);
    y += h + 8;
  }
  return y - 8;
}

void Screen::start_needs() {
  needs_on_ = true;
  rows_.assign(g_.needs.size(), NeedRow{});
  find_needs();
  if (needs_found()) return finish_needs();
  std::vector<size_t> missing;
  for (size_t i = 0; i < rows_.size(); ++i)
    if (rows_[i].where.empty()) missing.push_back(i);
  ask_needs(missing, false);
  if (!needs_asked_) return to_needs("", true);
  to_small();
  screen_ = kNeedAsk, layout();
}

// Each missing need looked for: the game's own find, then that game's own two places (an earlier install by its setup,
// the launcher or this game). Found ones are read where they are.
void Screen::find_needs() {
  for (size_t i = 0; i < rows_.size(); ++i) {
    const Need& n = g_.needs[i];
    NeedRow& row = rows_[i];
    std::string why, w;
    std::error_code ec;
    if (!row.where.empty() && fs::is_directory(row.where, ec)) continue;
    row.where.clear();
    try {
      if (n.find) w = n.find();
    } catch (...) {
      w.clear();
    }
    if (w.empty())
      for (const std::string& p : need_places(n.folder_name, n.user_folder_name, o_.all_users))
        if (!p.empty() && fs::is_directory(p, ec) && n.accept && n.accept(p, &why)) {
          w = p;
          break;
        }
    if (!w.empty()) row.where = w, row.why.clear(), say("needs: %s found at %s", n.title, w);
    else if (row.why.empty()) row.why = "not found on this computer";
  }
}

bool Screen::needs_found() const {
  for (const NeedRow& r : rows_)
    if (r.where.empty()) return false;
  return true;
}

// The catalog asked for `rows`' sources, on a thread of its own; `then_get`: downloaded as they come (RETRY).
void Screen::ask_needs(const std::vector<size_t>& rows, bool then_get) {
  if (needs_asked_) return;
  std::vector<std::string> catalogs = g_.original_catalogs;
  if (kit_test_mode())
    catalogs.erase(std::remove_if(catalogs.begin(), catalogs.end(),
                                  [&](const std::string& a) { return !allow_file_ || a.rfind("file:///", 0) != 0; }),
                   catalogs.end());
  if (catalogs.empty() || g_.catalog_keys.empty()) {
    const bool test = !g_.original_catalogs.empty() && !g_.catalog_keys.empty();  // only a test run's filter emptied them
    for (size_t i : rows)
      rows_[i].why = test ? "not found on this computer (no download in a test run)" : "not found on this computer, and this game names no download for it";
    return say("needs: no catalog asked");
  }
  std::string error;
  if (needs_dir_.empty() && (needs_dir_ = original_dir(o_.temp_dir, g_.id + "-needs", &error)).empty()) {
    for (size_t i : rows) rows_[i].why = "it can't be downloaded (" + error + ")";
    return say("needs: no catalog asked: %s", error);
  }
  if (needs_th_.joinable()) needs_th_.join();
  needs_asked_ = true, needs_then_get_ = then_get, needs_done_ = false, needs_rows_asked_ = rows;
  std::vector<std::string> keys;
  for (size_t i : rows) keys.push_back(g_.needs[i].key);
  std::vector<std::string> versions;
  for (size_t i : rows) versions.push_back(g_.needs[i].version);
  say("needs: asking %s", catalogs.front());
  needs_th_ = std::thread([this, catalogs, signers = g_.catalog_keys, keys, versions, dir = needs_dir_, allow = allow_file_] {
    std::vector<std::vector<OriginalSource>> got(keys.size());
    std::vector<std::string> why(keys.size());
    for (size_t k = 0; k < keys.size() && !stop_.load(); ++k)
      catalog_sources(catalogs, signers, keys[k], dir, allow, [this](double) { return !stop_.load(); }, &got[k], &why[k], versions[k]);
    needs_answer_ = std::move(got), needs_why_ = std::move(why);
    needs_done_ = true;
  });
}

void Screen::needs_answered() {
  needs_asked_ = false;
  if (needs_th_.joinable()) needs_th_.join();
  queue_.clear();
  for (size_t k = 0; k < needs_rows_asked_.size() && k < needs_answer_.size(); ++k) {
    NeedRow& row = rows_[needs_rows_asked_[k]];
    row.sources = needs_answer_[k];
    row.no_source = row.sources.empty() && needs_why_[k] == kNoSourceWhy;
    if (row.sources.empty()) row.why = "not found on this computer, and it can't be downloaded now (" + needs_why_[k] + ")";
    else if (row.where.empty()) queue_.push_back(needs_rows_asked_[k]);
    say("needs: %s", g_.needs[needs_rows_asked_[k]].title + ": " + std::to_string(row.sources.size()) + " sources offered");
  }
  if (needs_then_get_) {
    queue_total_ = queue_.size();
    status_.clear();
    return queue_.empty() ? to_needs("", true) : next_need();
  }
  if (screen_ != kNeedAsk) return queue_.clear(), layout();  // NOT NOW pressed while asking: offered on RETRY
  if (queue_.empty()) return to_needs("", true);
  queue_.clear();
  layout();
  const std::string a = next_step(false);
  if (a == "download") activate(kNeedGet);
  else if (a == "later") activate(kNeedLater);
}

// The next need in the queue downloaded and installed; the queue done: the end when all are found, else the rows.
void Screen::next_need() {
  while (!queue_.empty() && !rows_[queue_.front()].where.empty()) queue_.erase(queue_.begin());
  if (queue_.empty()) {
    find_needs();
    if (needs_found()) return finish_needs();
    return to_needs("", true);
  }
  const size_t i = queue_.front();
  queue_.erase(queue_.begin());
  const Need& n = g_.needs[i];
  const OriginalSource& o = rows_[i].sources.front();
  auto w = std::make_unique<Work>();
  w->kind = Work::kNeed, w->row = i;
  w->title = "GETTING " + upper(n.title) + "'S GAME FILES";
  const size_t nth = queue_total_ - queue_.size();
  w->sub = (queue_total_ > 1 ? std::to_string(nth) + " of " + std::to_string(queue_total_) + "  \xC2\xB7  " : std::string()) +
           (o.note.empty() ? std::string("From the game's catalog") : "From " + o.note) + "  \xC2\xB7  " + detail::megabytes(o.size);
  start_work(std::move(w), [n, sources = rows_[i].sources, dir = needs_dir_, allow = allow_file_, all = o_.all_users,
                            user = g_.folder_key](const ProgressFn& f) {
    const InstallResult got = fetch_original(sources, dir, allow, [&f](const Progress& p) {
      Progress q = p;
      q.fraction = p.fraction * 0.6;
      return f(q);
    });
    if (!got.ok) {
      InstallResult r = got;
      if (!r.cancelled) r.summary = "the download failed: " + got.summary;
      return r;
    }
    std::string sha, name;
    for (const OriginalSource& s : sources)
      if (fs::path(got.install_dir).filename().string() == s.name) sha = s.sha256, name = s.name;
    InstallResult r = install_one(n, all, user, got.install_dir, sha, name, f, 0.6);
    if (r.ok && r.detail.empty()) r.detail = got.detail;  // a source left on the way, for the log
    std::error_code ec;
    fs::remove(got.install_dir, ec);  // the kit's own download, in its marked folder
    return r;
  });
}

// A picked disc, image or download (or a folder that is not that game's install) installed into that game's place.
void Screen::need_from(size_t row, const std::string& source) {
  const Need& n = g_.needs[row];
  auto w = std::make_unique<Work>();
  w->kind = Work::kNeed, w->row = row;
  w->title = "INSTALLING " + upper(n.title) + "'S GAME FILES";
  w->sub = "From " + fs::path(source).make_preferred().string();
  queue_.clear(), queue_total_ = 1;
  start_work(std::move(w), settled([n, source, all = o_.all_users, user = g_.folder_key](const ProgressFn& f) {
    return install_one(n, all, user, source, "", "", f, 0);
  }));
}

// WHAT <GAME> NEEDS in the setup window.
void Screen::to_needs(const std::string& status, bool good) {
  const bool was = small_;
  small_ = false, own_copy_ = false;
  if (was && win_) size_window();
  status_ = status, status_good_ = good;
  if (status_.empty() && !needs_found()) {
    std::vector<std::string> names;
    for (size_t i = 0; i < rows_.size(); ++i)
      if (rows_[i].where.empty()) names.push_back(g_.needs[i].title);
    status_ = "Still missing: " + names.front();
    for (size_t k = 1; k < names.size(); ++k) status_ += (k + 1 == names.size() ? " and " : ", ") + names[k];
    status_ += ". PLAY waits until " + std::string(names.size() > 1 ? "they are" : "it is") + " found.", status_good_ = false;
  }
  screen_ = kNeeds, layout();
  const std::string a = next_step(true);  // a check's next press on the rows
  if (a == "play") return activate(kNeedPlay);
  if (a.rfind("row", 0) == 0 && a.size() > 4) {
    const int i = std::atoi(a.c_str() + 3);
    const std::string act = a.substr(a.find(':') + 1);
    const int k = act == "get" ? kRowGet : act == "search" ? kRowSearch : act == "folder" ? kRowFolder : kRowFile;
    activate(kNeedRow + i * 8 + k);
  }
}

// The next REKIT_SETUP_NEEDS step for the question (download, later) or for the rows (the others); "" none.
std::string Screen::next_step(bool rows) {
  if (needs_steps_.empty()) return {};
  const std::string a = needs_steps_.front();
  const bool for_rows = a != "download" && a != "later";
  if (for_rows != rows) return {};
  needs_steps_.erase(needs_steps_.begin());
  say("needs: step %s", a);
  return a;
}

void Screen::finish_needs() {
  result_.needs.clear();
  for (const NeedRow& r : rows_) result_.needs.push_back(r.where);
  say("needs: all found");
  finish();
}

// "MechWarrior 1 Remake also needs MechWarrior 3's and Pirate's Moon's game files. Download them?"
std::string Screen::needs_question() const {
  std::vector<std::string> names;
  for (size_t i = 0; i < rows_.size(); ++i)
    if (rows_[i].where.empty() && !rows_[i].sources.empty()) names.push_back(g_.needs[i].title + "'s");
  std::string list = names.empty() ? std::string() : names.front();
  for (size_t k = 1; k < names.size(); ++k) list += (k + 1 == names.size() ? " and " : ", ") + names[k];
  return (g_.needed_by.empty() ? g_.title : g_.needed_by) + " also needs " + list + " game files. Download them?";
}

void Screen::draw_needs() {
  title_.draw(ren_, title_.fit("WHAT " + upper(g_.needed_by.empty() ? g_.title : g_.needed_by) + " NEEDS", 22, kCw), 22, t_.accent, kCx, 104, -1);
  panel(124, 58, upper(g_.title).c_str());
  body_.draw(ren_, body_.fit("Found: " + fs::path(result_.install_dir).make_preferred().string(), 14, kCw - 32), 14, t_.good, kCx + 16, 160, -1);
  for (size_t i = 0; i < rows_.size(); ++i) {
    const int y = row_y(i);
    const bool ok = !rows_[i].where.empty();
    panel(y, ok ? 58 : 104, upper(g_.needs[i].title).c_str());
    body_.draw(ren_, body_.fit(ok ? "Found: " + fs::path(rows_[i].where).make_preferred().string() : "Missing: " + rows_[i].why, 14, kCw - 32),
               14, ok ? t_.good : t_.bad,
               kCx + 16, y + 42, -1);
  }
  if (!status_.empty()) body_.draw_wrapped(ren_, status_, 14, status_good_ ? t_.good : t_.bad, kCx, row_y(rows_.size()) + 2, kCw - 160, -1);
}

int Screen::row_y(size_t row) const {
  int y = 194;
  for (size_t i = 0; i < row && i < rows_.size(); ++i) y += rows_[i].where.empty() ? 114 : 68;
  return y;
}

void Screen::size_window() {
  const int w = small_ ? kSmallW : std::max(o_.width, 640), h = small_ ? kSmallH : std::max(o_.height, 360);
  SDL_SetWindowResizable(win_, !small_);
  SDL_SetWindowSize(win_, w, h);
  SDL_SetWindowPosition(win_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
  SDL_SetRenderLogicalPresentation(ren_, lw(), lh(), SDL_LOGICAL_PRESENTATION_LETTERBOX);
  say("window %s", small_ ? "small" : "full");
}

void Screen::to_small() {
  small_ = true;
  if (win_) size_window();
}

// The first start's small window turned into the setup window, on GAME FILES, saying why.
void Screen::to_full(const std::string& status, bool good) {
  const bool was = small_;
  small_ = false, own_copy_ = false, use_found_ = false;
  if (was && win_) size_window();
  status_ = status, status_good_ = good;
  screen_ = kFiles, layout();
}

void Screen::finish_work() {
  InstallResult r;
  {
    std::lock_guard<std::mutex> g(work_->m);
    r = work_->result;
  }
  if (work_->th.joinable()) work_->th.join();
  const Work::Kind kind = work_->kind;
  const size_t work_row = work_->row;
  work_.reset();
  const bool own = own_copy_;
  if (found_ && (kind == Work::kInstall || (kind == Work::kLook && (!r.ok || own)))) found_->unpacked.reset();
  if (kind == Work::kNeed) {
    NeedRow& row = rows_[work_row];
    const std::string& title = g_.needs[work_row].title;
    if (r.ok)
      for (const std::string& w : r.warnings) result_.warnings.push_back(title + ": " + w);
    if (r.ok) row.where = r.install_dir, row.why.clear(), say("needs: %s installed at %s", title, r.install_dir + (r.detail.empty() ? "" : " (" + r.detail + ")"));
    else row.why = r.summary, say("needs: %s not installed: %s", title, r.summary + (r.detail.empty() ? "" : " (" + r.detail + ")"));
    if (!r.ok && !picked_.empty()) {  // picked from the kit's own list: back on it with the reason
      while (!r.cancelled && !r.summary.empty() && r.summary.back() == '.') r.summary.pop_back();
      return refused(r.cancelled ? r.summary : title + "'s files can't come from there: " + r.summary + ".", r.cancelled);
    }
    picked_.clear();
    if (r.cancelled || own) {
      queue_.clear();
      find_needs();
      return to_needs(own ? "Pick them yourself: a folder holding them, a disc, an image or a download." : r.summary, true);
    }
    return next_need();
  }
  const std::string pick_own = "Pick your own copy: " + what_to_pick() + ".";
  if (kind == Work::kShared) {
    if (r.ok) {
      say("original: %s", r.summary);
      return ready(r.install_dir);
    }
    if (r.cancelled || own) return to_full(own ? pick_own : r.summary, true);
    if (!r.summary.empty()) say("original: shared copy not used: %s", r.summary);
    return start_download();
  }
  if (kind == Work::kDownload) {
    if (!r.ok || own) {
      say("original: not downloaded: %s", own ? std::string("the player's own copy instead") : r.detail.empty() ? r.summary : r.detail);
      if (r.ok) downloaded_ = r.install_dir, drop_download();
      if (own) return to_full(pick_own, true);
      return to_full(r.cancelled ? r.summary : "The game files could not be downloaded: " + r.summary + ". Use your own copy instead.",
                     r.cancelled);
    }
    downloaded_ = r.install_dir;
    if (!r.detail.empty()) say("original: %s", r.detail);  // a source left for the next (too slow, too long)
    say("original: downloaded %s", r.summary);
    return picked(kFind, downloaded_);  // looked at as a pick of that file
  }
  if (!r.summary.empty()) say("%s", r.summary);
  if (kind == Work::kInstall) {
    drop_download();
    if (r.ok) return result_.warnings = r.warnings, ready(r.install_dir.empty() ? out_dir() : r.install_dir);
    return to_full(own ? pick_own : r.summary, own || r.cancelled);
  }
  const Found& f = *found_;
  const bool was_found = looking_found_;
  looking_found_ = false;
  if (!r.ok || own) {
    drop_download();
    if (was_found && !r.ok && !r.cancelled) found_here_.clear();  // not offered again
    return own ? to_full(pick_own, true) : refused(r.summary, r.cancelled);
  }
  std::error_code same;
  if (!o_.same_words.empty() && !o_.in_use.empty() && f.on_disk && fs::equivalent(f.path, o_.in_use, same))
    return refused(o_.same_words, true);
  picked_.clear();
  if (f.kind == Found::kInstall && f.on_disk && !o_.default_out.empty() && fs::equivalent(f.path, o_.default_out, same)) {
    // The game's own copy, set up already: used where it is.
    std::string why;
    detail::settle_own_file(g_, f.path, o_, &why);
    return ready(f.path);
  }
  words_ = found_words(f);
  found_name_ = fs::path(f.path).filename().string();
  if (found_name_.empty()) found_name_ = f.path;  // a drive's top
  found_sub_ = "Click to pick other files";
  say("found plate: %s (%s)", found_name_, words_);
  confirm_text();
  status_.clear();  // the files screen's ask ("Not found ... Pick it") is answered
  // A download's find, the first start's copy and USE THIS: installed at once into the default place (the choice
  // was the go; lead, 2026-11-26 and 2026-11-27), unless the copy has something to say (asks_first: files missing or
  // damaged, an unknown edition), which the confirm shows in the setup window. Another folder: a pick, then CHANGE
  // FOLDER.
  const bool asks = use_found_ && downloaded_.empty() && (g_.asks_first ? g_.asks_first(f) : f.version.empty());
  if (asks) say("found: it asks first");
  if (!downloaded_.empty() || (use_found_ && !asks)) {
    use_found_ = false;
    return activate(kGo);
  }
  use_found_ = false;
  if (small_) small_ = false, size_window();
  screen_ = kConfirm;
  if (const char* to = SDL_getenv("REKIT_SETUP_FILES_TO"); to && *to) picked(kInstallTo, to);
  if (pick_other_) {
    pick_other_ = false;
    layout();
    return activate(kPickOther);
  }
  if (auto_go_) {
    auto_go_ = false;
    layout();
    return activate(kGo);
  }
  layout();
}

void Screen::activate(int id) {
  play(click_);
  switch (id) {
    case kFind: search(); break;
    case kSearch: search_here(); break;
    case kUseFound:
      use_found_ = looking_found_ = true;
      look_at(found_here_);
      break;
    case kPickFile:
    case kPickFolder:
      if (screen_ == kLooking) {  // the search goes on, its find only offered from here on
        look_first_ = false;
        to_full("", true);
        if (!catalog_tried_) ask_catalog();
      }
      status_ = "Pick it: " + what_to_pick() + ".", status_good_ = true;
      if (id == kPickFile) ask_file(kFind);
      else ask_folder(kFind);
      layout();
      break;
    case kDownload: start_download(); break;
    case kOwnCopy:
      if (work_) {
        own_copy_ = true, work_->cancel = true;
      } else {  // asking the catalog: its answer still comes, under DOWNLOAD THEM
        download_at_once_ = false;
        to_full("Pick your own copy: " + what_to_pick() + ".", true);
      }
      break;
    case kPickOther:
      drop_download();
      status_ = "Pick the copy to use: " + what_to_pick() + ".", status_good_ = true;
      screen_ = kFiles, layout();
      ask_file(kFind);
      break;
    case kInstallTo:
      status_ = "Pick where the game goes. A folder that holds other files gets a folder of the game's own inside it.";
      status_good_ = true;
      ask_folder(kInstallTo);
      break;
    case kCopyIt:
      copy_it_ = true;
      confirm_text(), layout();
      break;
    case kGo: {
      if (!into_.empty()) {  // the game's own folder, made the game's before anything goes in
        std::string error;
        if (!claim_game_folder(into_, g_.folder_key, &error)) {
          status_ = "Nothing was copied: " + error + ".", status_good_ = false;
          say("%s", status_);
          layout();
          break;
        }
      }
      if (!g_.install && !(g_.file_in_place && confirm_in_place_)) {
        say("%s", "Nothing was copied: this game cannot install from here.");
        to_full("Nothing was copied: this game cannot install from here.", false);
        break;
      }
      auto w = std::make_unique<Work>();
      w->kind = Work::kInstall;
      w->title = "INSTALLING " + upper(g_.title);
      const auto found = found_;
      w->sub = !downloaded_.empty() ? download_sub() : "From " + found->path;
      // The same install as --serve's (setup_ops.cpp): the recipe into out_dir, then the record of the files.
      start_work(std::move(w), [found, g = g_, into = into_, o = o_, downloaded = copy_it_ || !downloaded_.empty()](const ProgressFn& f) {
        return detail::install(g, *found, into, o, f, downloaded);
      });
      break;
    }
    case kCancel:
      if (work_) work_->cancel = true;
      else if (screen_ == kAsking) download_at_once_ = false, to_full("No copy of " + g_.title + " was found on this computer.", true);
      break;
    case kListClose: close_list(); break;
    case kBack:
      if (screen_ == kList) {
        status_.clear();
        if (!list_.back()) close_list();
        else list_view(), list_shown();
      } else if (screen_ == kConfirm) {
        drop_download();
        if (found_) found_->unpacked.reset();
        into_.clear(), copy_it_ = false, status_.clear(), screen_ = kFiles, layout();
      } else if (screen_ == kLooking) {
        done_ = true;
      } else if (screen_ == kFiles) {
        if (o_.play_button && !o_.in_use.empty()) return ready(o_.in_use);
        done_ = true;
      } else if (screen_ == kNeeds) {
        done_ = true;  // cancelled: the needs not all found
      } else if (screen_ == kSaid) {
        done_ = true;
      }
      break;
    case kNeedGet:
      queue_.clear();
      for (size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].where.empty() && !rows_[i].sources.empty()) queue_.push_back(i), rows_[i].tried = true;
      queue_total_ = queue_.size();
      say("needs: downloading %s", std::to_string(queue_total_));
      next_need();
      break;
    case kNeedLater:
      for (NeedRow& r : rows_)
        if (r.where.empty()) r.tried = true, r.why = "not downloaded (NOT NOW)";
      say("needs: not now");
      to_needs("", true);
      break;
    case kSaidOk: done_ = true; break;
    case kNeedPlay:
      if (needs_found()) finish_needs();
      break;
    case kNeedLauncher:
      if (g_.open_launcher && g_.open_launcher()) {
        say("needs: the launcher started");
        result_.exit = kSetupCancelled, result_.to_launcher = true, done_ = true;
      } else {
        status_ = "The launcher could not be started.", status_good_ = false, layout();
      }
      break;
    default:
      if (id >= kNeedRow && static_cast<size_t>((id - kNeedRow) / 8) < rows_.size()) {
        const size_t i = static_cast<size_t>((id - kNeedRow) / 8);
        switch ((id - kNeedRow) % 8) {
          case kRowGet:
            rows_[i].tried = true;
            if (!rows_[i].sources.empty()) {
              queue_ = {i}, queue_total_ = 1;
              next_need();
            } else {
              ask_needs({i}, true);
              status_ = needs_asked_ ? "Asking the game's catalog..." : "", status_good_ = true;
              layout();
            }
            break;
          case kRowSearch:
            rows_[i].why.clear();
            find_needs();
            to_needs(needs_found() ? "Everything is found: PLAY to go on." : "", true);
            break;
          case kRowFolder: ask_folder(id); break;
          case kRowFile: ask_file(id); break;
          default: break;
        }
      }
      break;
  }
}

void Screen::nav(int action) {
  if (screen_ == kList) {  // 4 and 5: a page down and up; 6 and 7: its end and its top
    const int page = kListRows - 1, n = static_cast<int>(list_.rows().size());
    if (action == 2) return play(click_), list_press();
    if (action == 3) return activate(kBack);
    if (action == 0) return;
    const int was = list_.at();
    if (action == 1 || action == -1) list_.move(action);
    else list_.move(action == 4 ? page : action == 5 ? -page : action == 6 ? n : -n);
    list_view();
    if (list_.at() == was) return;
    play(hover_);
    return say("focus %s", list_.rows()[static_cast<size_t>(list_.at())].name);
  }
  if (action > 3) return;
  const int n = static_cast<int>(buttons_.size());
  const int at = focus_ >= 0 ? focus_ : hot_;
  if (n == 0) return;
  if (action == 1 || action == -1) {
    int f = at;
    for (int i = 0; i < n; ++i) {
      f = ((f < 0 ? (action > 0 ? -1 : 0) : f) + action + n) % n;
      if (buttons_[f].enabled) break;
    }
    focus_ = f;
    play(hover_);
    say("focus %s", buttons_[f].label);
  } else if (action == 2 && at >= 0 && at < n && buttons_[at].enabled) {
    activate(buttons_[at].id);
  } else if (action == 3) {
    activate(screen_ == kWorking || screen_ == kAsking ? kCancel : kBack);
  }
}

// The theme's fonts, art and sounds; what it leaves out, the kit's (the launcher's).
void Screen::load_look() {
  auto fonts = [&](detail::Text& text, bool body, const char* kit) {
    const std::string& want = body ? (t_.font_body.empty() ? t_.font : t_.font_body) : t_.font;
    std::error_code ec;
    if (!want.empty() && !fs::is_regular_file(want, ec)) say("theme: %s could not be read", want);
    const std::vector<unsigned char> bytes = theme_font(t_, body);
    const bool own = !want.empty() && fs::is_regular_file(want, ec);
    if (!text.open_memory(bytes.data(), bytes.size())) say("font %s: it could not be read, its text will be blank", own ? want : kit);
    else say("font %s", own ? want : kit);
  };
  const std::string found = detail::system_font(), system = found.empty() ? "of the system's, none found" : "the system's " + found;
  fonts(title_, false, detail::kit_font_bold().size ? "the kit's Saira Condensed Bold" : system.c_str());
  fonts(body_, true, detail::kit_font_body().size ? "the kit's Saira Condensed Medium" : system.c_str());
  auto tex = [&](const std::string& path, int* w = nullptr, int* h = nullptr) -> SDL_Texture* {
    if (path.empty()) return nullptr;
    SDL_Surface* s = detail::load_png(path);
    if (!s) {
      say("theme: %s could not be read", path);
      return nullptr;
    }
    if (w) *w = s->w;
    if (h) *h = s->h;
    SDL_Texture* t = SDL_CreateTextureFromSurface(ren_, s);
    SDL_DestroySurface(s);
    if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND), SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR);
    return t;
  };
  badge_ = tex(t_.badge), background_ = tex(t_.background), band_ = tex(t_.band), plate_ = tex(t_.plate, &plate_w_, &plate_h_);
  auto wav = [&](bool hover, Sound* s) {
    const std::string& path = hover ? t_.hover_wav : t_.click_wav;
    std::error_code ec;
    if (!path.empty() && !fs::is_regular_file(path, ec)) say("theme: %s could not be read", path);
    const std::vector<unsigned char> bytes = theme_sound(t_, hover);
    if (bytes.empty()) return;
    SDL_IOStream* io = SDL_IOFromConstMem(bytes.data(), bytes.size());
    if (!io || !SDL_LoadWAV_IO(io, true, &s->spec, &s->buf, &s->len)) say("theme: %s could not be read", path.empty() ? "a kit sound" : path);
    s->gain = hover ? 0.7f : 1.0f;  // as the launcher plays them
  };
  wav(false, &click_), wav(true, &hover_);
}

// REKIT_SETUP_PREVIEW: a state held for a review's picture, with made-up numbers (nothing read, fetched or copied).
void Screen::preview(const std::string& what) {
  say("preview %s", what);
  OriginalSource o;
  o.note = "the Internet Archive", o.size = 625000000;
  if (what == "files") {
    found_here_ = (fs::path("C:/Games") / g_.title).make_preferred().string(), searched_ = true;
    if (detail::offers_download(g_)) offer_ = {o};
    status_ = std::string("No game files are set up yet. Use the copy found here") + (offer_.empty() ? " or pick your own." : ", pick your own, or download them.");
    status_good_ = true;
    return layout();
  }
  if (what == "looking-full") return look_shown_ = 1, status_ = kLookingWords, layout();
  if (what.rfind("needs", 0) == 0 && !g_.needs.empty()) {  // needs-ask, needs-get, needs: made-up rows
    needs_on_ = true;
    rows_.assign(g_.needs.size(), NeedRow{});
    result_.install_dir = (fs::path(family().example_root) / (g_.needed_by.empty() ? g_.title : g_.needed_by) / "install").make_preferred().string();
    OriginalSource b = o;
    b.size = 323000000;
    for (size_t i = 0; i < rows_.size(); ++i) rows_[i].sources = {i == 0 ? o : b};
    if (what == "needs") {
      rows_[0].where = (fs::path(family().example_root) / g_.needs[0].folder_name / "install").make_preferred().string();
      for (size_t i = 1; i < rows_.size(); ++i) rows_[i].tried = true, rows_[i].why = "the download failed: the file arrived damaged";
      return to_needs("", true);
    }
    to_small();
    screen_ = kNeedAsk;
    if (what == "needs-ask") return layout();
    queue_ = {0}, queue_total_ = rows_.size();
    auto w = std::make_unique<Work>();
    w->kind = Work::kNeed;
    w->title = "GETTING " + upper(g_.needs[0].title) + "'S GAME FILES";
    w->sub = "1 of " + std::to_string(rows_.size()) + "  \xC2\xB7  From the Internet Archive  \xC2\xB7  " + detail::megabytes(o.size);
    const Progress p{"Downloading", 0.25, "263 of 625 MB  \xC2\xB7  4.1 MB/s"};
    w->progress = p;
    return start_work(std::move(w), [p](const ProgressFn& f) {
      while (f(p)) SDL_Delay(5);
      InstallResult r;
      r.cancelled = true, r.summary = "Stopped. Nothing was changed.";
      return r;
    });
  }
  if (what.rfind("said", 0) == 0) {
    if (what == "said") to_small();
    result_.warnings = {"Music track 3 is a WMA file, which this game can't play. It was left out."};
    if (!small_)
      result_.warnings.push_back("Music tracks 4 to 6 are in one file with other tracks (all.mp3), which the setup can't take apart. They were left out."),
          result_.warnings.push_back("Your own music files for tracks 7 and 8 were kept.");
    return finish();
  }
  to_small();
  if (what == "looking") return screen_ = kLooking, layout();
  if (what == "asking") return screen_ = kAsking, layout();
  auto w = std::make_unique<Work>();
  const bool copy = what == "copy";
  w->kind = copy ? Work::kInstall : Work::kDownload;
  w->title = copy ? "INSTALLING " + upper(g_.title) : "GETTING THE ORIGINAL GAME FILES";
  if (!copy) offer_ = {o};
  w->sub = copy ? "From " + (fs::path("C:/Games") / g_.title).make_preferred().string() : download_sub();
  const Progress p = copy ? Progress{"Copying the game files", 0.42, "data/zbd/mechlib.zbd"}
                          : Progress{"Downloading", 0.42, "263 of 625 MB  \xC2\xB7  4.1 MB/s"};
  w->progress = p;  // drawn from the first frame
  start_work(std::move(w), [p](const ProgressFn& f) {
    while (f(p)) SDL_Delay(5);
    InstallResult r;
    r.cancelled = true, r.summary = "Stopped. Nothing was changed.";
    return r;
  });
}

SetupResult Screen::run() {  // SDL's video is started (run_setup)
  say("video %s", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "(none)");
  auto_go_ = SDL_getenv("REKIT_SETUP_GO") != nullptr;
  pick_other_ = SDL_getenv("REKIT_SETUP_PICK_OTHER") != nullptr;
  auto_download_ = SDL_getenv("REKIT_SETUP_DOWNLOAD") != nullptr;
  allow_file_ = SDL_getenv("REKIT_SETUP_ALLOW_FILE") != nullptr;
  if (const char* k = SDL_getenv("REKIT_SETUP_NAV_INSTALL")) nav_install_ = k;
  if (const char* k = SDL_getenv("REKIT_SETUP_NAV_LOOK")) nav_look_ = k;
  if (const char* p = SDL_getenv("REKIT_SETUP_PREVIEW")) preview_ = p;
  if (const char* a = SDL_getenv("REKIT_SETUP_NEEDS"))
    for (std::string all = a, step; !all.empty();) {
      const size_t c = std::min(all.find(','), all.size());
      if (!(step = all.substr(0, c)).empty()) needs_steps_.push_back(step);
      all.erase(0, std::min(c + 1, all.size()));
    }
  const bool find = SDL_getenv("REKIT_SETUP_FIND") != nullptr;
  if (g_.file_in_place && (o_.program_dir.empty() || o_.user_folder.empty()))
    say("%s", "file_in_place is off: it needs SetupOptions::program_dir and user_folder, so a file is copied");
  // The player's own file gone, replaced or on a drive that is away (own_file.h): said, and asked for, not replaced by
  // whatever the search or a download finds.
  if (g_.file_in_place && o_.notice.empty() && !o_.needs_only && preview_.empty())
    if (const OwnFile f = own_file(o_.user_folder); !f.words.empty()) o_.notice = f.words, own_at_ = fs::path(f.path).make_preferred().string();
  // A fresh setup (no files in use, nothing to look at first, nothing to say about them): the automatic first start.
  const bool fresh = o_.in_use.empty() && o_.look_first.empty() && o_.notice.empty() && !find && preview_.empty();
  // Its search has kLookQuiet to end before the window opens: then the window opens on what comes next.
  if (fresh) {
    if (o_.needs_only) look_here();  // it may end with no window
    else start_search(), look_first_ = true;
    if (look_ && look_->wait(static_cast<int>(kLookQuiet / 1000000))) take_search(), look_first_ = false;
    if (!look_) say(found_here_.empty() ? "start: no copy found on this computer" : "start: a copy found at %s", found_here_);
  }
  // Only the needs (the game's own files in use and whole): none missing ends here, with no window.
  if (o_.needs_only && preview_.empty() && !g_.needs.empty()) {
    result_.install_dir = o_.in_use;
    start_needs();
    if (done_) return result_;
  }
  if (preview_.empty() && !needs_on_ && !look_) ask_catalog();
  if (!needs_on_) small_ = fresh && (look_ || !found_here_.empty() || catalog_asked_);
  SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | (small_ ? 0 : SDL_WINDOW_RESIZABLE);
  if (o_.hidden) flags |= SDL_WINDOW_HIDDEN;
  win_ = SDL_CreateWindow(g_.title.c_str(), small_ ? kSmallW : std::max(o_.width, 640), small_ ? kSmallH : std::max(o_.height, 360), flags);
  // Hidden (a check): SDL's software renderer, the same pixels everywhere and no graphics driver loaded.
  if (!win_ || !(ren_ = SDL_CreateRenderer(win_, o_.hidden ? SDL_SOFTWARE_RENDERER : nullptr))) {
    result_.exit = kSetupFailed, result_.error = std::string("no window: ") + SDL_GetError();
    return result_;
  }
  SDL_SetRenderLogicalPresentation(ren_, lw(), lh(), SDL_LOGICAL_PRESENTATION_LETTERBOX);
  say("window %s", small_ ? "small" : "full");
  if (!o_.hidden) SDL_SetRenderVSync(ren_, 1);
  load_look();
  const bool hidden_pads = o_.hidden && SDL_getenv("REKIT_SETUP_PADS") != nullptr;
  if (hidden_pads) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");  // a hidden window is never in front
  const bool pads = (!o_.hidden || hidden_pads) && SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  if (!o_.in_use.empty() && !needs_on_)
    status_ = "In use: " + o_.in_use + (o_.play_button ? ". Choose other files below, or PLAY to go on." : "."), status_good_ = true;
  const char* frames_env = SDL_getenv("REKIT_SETUP_FRAMES");
  const long frames_max = frames_env ? std::atol(frames_env) : 0;
  const char* shot = SDL_getenv("REKIT_SETUP_SHOT");
  if (!preview_.empty()) {
    preview(preview_);
  } else if (needs_on_) {
    // start_needs laid out its screen already
  } else if (!o_.look_first.empty()) {
    layout();
    look_at(o_.look_first);
  } else if (find) {
    layout();
    activate(kFind);
  } else if (look_) {  // step_search has the rest
    screen_ = kLooking, layout();
  } else if (small_ && !found_here_.empty()) {  // the first start: the copy found used at once
    use_found_ = looking_found_ = true;
    look_at(found_here_);
  } else if (small_) {  // none found: the catalog's download, once it answers
    download_at_once_ = true;
    screen_ = kAsking, layout();
  } else {
    if (fresh) status_ = "No copy of " + g_.title + " was found on this computer.", status_good_ = true;
    layout();
  }
  if (const char* nav = SDL_getenv("REKIT_SETUP_NAV")) {
    (g_.file_list.on ? nav_left_ : nav_batch_) = steps(nav);
    nav_batch();
  }
  long frames = 0;
  const bool nobody = o_.hidden && !pads && frames_max <= 0;  // a hidden run nothing presses in: the warnings are drawn once
  while (!done_) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      SDL_ConvertEventToRenderCoordinates(ren_, &e);
      if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        if (work_) work_->cancel = true;
        done_ = true;
      }
      pad_event(e);
      if (asking_) continue;
      const bool busy = screen_ == kWorking || screen_ == kAsking;
      if (busy && e.type != SDL_EVENT_MOUSE_BUTTON_UP && e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_MOUSE_MOTION &&
          e.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN)
        continue;
      if (e.type == SDL_EVENT_MOUSE_MOTION) {
        int h = -1;
        for (size_t i = 0; i < buttons_.size(); ++i) {
          const SDL_Rect& r = buttons_[i].r;
          if (e.motion.x >= r.x && e.motion.x < r.x + r.w && e.motion.y >= r.y && e.motion.y < r.y + r.h) h = static_cast<int>(i);
        }
        if (const int row = screen_ == kList ? list_row(e.motion.x, e.motion.y) : -1; row >= 0) list_.select(row);
        if (h != hot_) {
          hot_ = h, focus_ = -1;
          if (h >= 0 && buttons_[h].enabled) play(hover_);
        }
      } else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
        if (const int row = screen_ == kList ? list_row(e.button.x, e.button.y) : -1; row >= 0) list_.select(row), nav(2);
        else if (hot_ >= 0 && hot_ < static_cast<int>(buttons_.size()) && buttons_[hot_].enabled) activate(buttons_[hot_].id);
      } else if (e.type == SDL_EVENT_MOUSE_WHEEL && screen_ == kList) {
        list_top_ -= static_cast<int>(std::lround(e.wheel.y * 3));  // drawn within the rows (draw_list)
      } else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        int a = 0;
        if (e.type == SDL_EVENT_KEY_DOWN) {
          const SDL_Keycode k = e.key.key;
          if (k == SDLK_DOWN || k == SDLK_RIGHT || k == SDLK_TAB) a = 1;
          else if (k == SDLK_UP || k == SDLK_LEFT) a = -1;
          else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) a = 2;
          else if (k == SDLK_ESCAPE) a = 3;
          if (screen_ == kList) {
            if (k == SDLK_RIGHT || k == SDLK_PAGEDOWN) a = 4;
            else if (k == SDLK_LEFT || k == SDLK_PAGEUP) a = 5;
            else if (k == SDLK_END) a = 6;
            else if (k == SDLK_HOME) a = 7;
            else if (k == SDLK_BACKSPACE) a = 3;
            if (e.key.repeat && (a == 2 || a == 3)) a = 0;  // one press opens one folder
          }
        } else {
          const int b = e.gbutton.button;
          const PadPress ab = pad_press(e.gbutton.which, b);
          if (b == SDL_GAMEPAD_BUTTON_DPAD_DOWN || b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) a = 1;
          else if (b == SDL_GAMEPAD_BUTTON_DPAD_UP || b == SDL_GAMEPAD_BUTTON_DPAD_LEFT) a = -1;
          else if (ab == PadPress::kAccept || b == SDL_GAMEPAD_BUTTON_START) a = 2;
          else if (ab == PadPress::kBack || b == SDL_GAMEPAD_BUTTON_BACK) a = 3;
          if (screen_ == kList) {
            if (b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT || b == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) a = 4;
            else if (b == SDL_GAMEPAD_BUTTON_DPAD_LEFT || b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) a = 5;
          }
        }
        nav(a);
      }
    }
    if (done_) break;
    step_nav();
    if (screen_ == kList) {
      if (list_.tick()) list_shown();
      if (held_ != 0 && SDL_GetTicksNS() >= held_next_) held_next_ = SDL_GetTicksNS() + kHoldNext, nav(held_);
    }
    step_search();
    nav_batch();
    if (done_) break;
    if (asking_ && !ask_pending_) {
      int what = 0;
      std::string path;
      bool answered = false, cancelled = false, failed = false;
      {
        std::lock_guard<std::mutex> g(pick_.m);
        answered = pick_.answered, cancelled = pick_.cancelled, failed = pick_.failed, what = pick_.what, path = pick_.path;
      }
      if (answered) {
        asking_ = false;
        say("the picker answered (%s) %s ms after it was asked for", failed ? "failed" : cancelled ? "cancelled" : "a pick",
            std::to_string(static_cast<long>((SDL_GetTicksNS() - ask_at_) / 1000000)));
        if (failed && g_.file_list.on) no_picker_ = true, open_list("The system's own file window can't open here, so pick it in this list.");
        else if (!cancelled) picked(what, path);
        else if (what == kInstallTo) status_.clear(), layout();
      }
    }
    if (work_ && work_->done) finish_work();
    if (catalog_asked_ && catalog_done_) offer_download();
    if (needs_asked_ && needs_done_) needs_answered();
    if (done_) break;
    draw();
    // A preview's frames count while its made-up work holds; else only those drawn with nothing at work.
    const bool counting = !preview_.empty() || (!work_ && !look_ && !catalog_asked_ && !needs_asked_ && nav_left_.empty() && !(screen_ == kList && list_.waiting()));
    const bool last = (frames_max <= 0 && !look_) || (counting && frames + 1 >= frames_max);
    if (shot && *shot && last) {  // the frame as drawn, then the end (a review's picture; never committed)
      if (SDL_Surface* s = SDL_RenderReadPixels(ren_, nullptr)) {
        SDL_SaveBMP(s, shot);
        SDL_DestroySurface(s);
        say("shot %s", shot);
      }
      done_ = true;
    }
    SDL_RenderPresent(ren_);
    if (nobody && screen_ == kSaid && nav_left_.empty()) done_ = true;
    if (asking_ && ask_pending_) open_picker();  // once the frame with its notice is on screen
    // A fixed count of the frames drawn with nothing at work, so a check's count ends at the same place however
    // long a look or an install takes.
    if (counting) ++frames;
    if (o_.hidden && (!counting || pads)) SDL_Delay(1);
    if (frames_max > 0 && frames >= frames_max) {
      say("frames %s: ended", std::to_string(frames));
      if (work_) work_->cancel = true;
      done_ = true;
    }
    if (!o_.hidden && !work_ && !look_ && !asking_ && !catalog_asked_ && !needs_asked_) SDL_WaitEventTimeout(nullptr, 16);
    else if (!o_.hidden) SDL_Delay(16);
  }
  work_.reset();
  if (pads) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
  if (hidden_pads) SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
  return result_;
}

}  // namespace

SetupResult run_setup(const Game& game, const Theme& theme, const SetupOptions& options) {
  SetupResult r;
  // CHANGE's setup (relaunch_for_setup): the game that started it closes first, so its working folder and the files it
  // holds open in the game folder are let go before anything there is replaced (Windows won't swap a folder in use).
  if (const std::string waited = wait_for_starting_game(15000); !waited.empty()) {
    if (options.log) options.log(waited);
    else std::printf("%s%s\n", options.log_prefix.c_str(), waited.c_str());
  }
  load_kit_settings(options.program_dir.empty() ? std::string(SDL_GetBasePath() ? SDL_GetBasePath() : "") : options.program_dir,
                    options.user_folder, nullptr);  // the download limits (rekit/settings.h)
  if (!game.rules.reader_extensions.empty()) clear_unpacked(game.rules.temp_dir);  // what a crash left
  // Hidden, with video not started and no driver asked for: SDL's dummy driver (a window and the software renderer
  // with no display: ssh, CI; offscreen needs GL on a Mac). A default-priority hint, so SDL_VIDEO_DRIVER still wins,
  // and reset afterwards, so the game's own start is untouched.
  const bool dummy = options.hidden && !SDL_WasInit(SDL_INIT_VIDEO) && !SDL_GetHint(SDL_HINT_VIDEO_DRIVER);
  if (dummy) SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_DEFAULT);
  const bool up = SDL_InitSubSystem(SDL_INIT_VIDEO);
  if (dummy) SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
  if (!up) {
    r.exit = kSetupFailed, r.error = std::string("SDL could not start: ") + SDL_GetError();
    return r;
  }
  {
    std::string dropped;
    const Theme look = one_look(theme, &dropped);  // one look in every game (2026-11-28)
    Screen s(game, look, options);  // its window and renderer gone before video stops
    if (!dropped.empty()) s.note("theme: the kit's look in every game; this game's %s not used", dropped);
    r = s.run();
  }
  SDL_QuitSubSystem(SDL_INIT_VIDEO);
  // A fresh setup ended ready: the next start counts the install once (docs/counts.md).
  if (r.exit == kSetupReady && !r.install_dir.empty() && options.in_use.empty()) note_first_setup(options.user_folder);
  return r;
}

}  // namespace rekit::sdl
