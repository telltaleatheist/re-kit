// The launcher's logic with everything it holds, and no screen (docs/plan-launcher-core.md, step 14): what is installed,
// the work, the questions, the state a page reads, the actions it asks for. The screens are a class of their own over
// it, frontend/sdl/launcher.cpp's today. SDL is here for its clock, its processes and its files, never for a window.
#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/came_in.h"
#include "core/controllers.h"
#include "core/counts.h"
#include "core/data_move.h"
#include "core/finder.h"
#include "core/games.h"
#include "core/group.h"
#include "core/installs.h"
#include "core/jobs.h"
#include "core/kept_version.h"
#include "core/newest.h"
#include "core/notes.h"
#include "core/own_update.h"
#include "core/banner_hidden.h"
#include "core/played.h"
#include "core/questions.h"
#include "core/runs.h"
#include "core/store.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/family_games.h"
#include "frontend/sdl/file_work.h"
#include "frontend/sdl/game_setup.h"
#include "frontend/sdl/launcher.h"
#include "frontend/sdl/launcher_folder.h"
#include "frontend/sdl/launcher_job.h"
#include "frontend/sdl/launcher_own.h"
#include "frontend/sdl/launcher_settings.h"
#include "frontend/sdl/launcher_state.h"
#include "frontend/sdl/sdl_catalog.h"
#include "frontend/sdl/sdl_games.h"
#include "frontend/sdl/sdl_update.h"
#include "frontend/sdl/settings_list.h"
#include "frontend/sdl/vulkan_check.h"
#include "pages/fetch.h"
#include "pages/keeper.h"
#include "platform/pointer_hands_off.h"
#include "rekit/controls_file.h"
#include "rekit/name_kept.h"
#include "rekit/portable.h"
#include "upgrades/update/games.h"
#include "upgrades/update/sources.h"
#include "upgrades/update/whats_new.h"

namespace sdlfe::app {

namespace fs = std::filesystem;

// The core's clock (core/clock.h): MW3_REPORT_TODAY=YYYY-MM-DD (checks) stands in for the date.
inline core::Clock real_clock() {
  return {[] { return SDL_GetTicks(); },
          [] {
            const char* s = sdlfe::family::env("REPORT_TODAY");
            report::Date d;
            return s && report::parse_date(s, &d) ? d : report::utc_date();
          }};
}

enum Id {
  kMw3 = 1, kPm, kQuit, kMw1,
  kFind = 10, kPoint, kBack,
  kAddDisc = 20,
  kGo = 30, kCancel, kNotesOk, kPickOther,
  kPickFile, kPickFolder, kPlayNoMusic,  // ours: PICK A FILE; PICK A FOLDER; the no-music dialog's PLAY WITHOUT MUSIC (2026-11-24)
  kInstallTo, kPlaceGo,  // ours: CHANGE FOLDER (the game's folder, picked) and the card INSTALL's go once asked where
  kNeedsGo,              // ours (2.0.1): INSTALL ALL, a DOWNLOAD's games it needs first
  kData = 40, kDataPick, kDataUsual, kMoveGo, kRemoveOld, kKeepOld,
  kUpdates = 49,
  kSettings = 60,     // the top bar's gear: the launcher's settings dropped down over the games, or put away (BT-152)
  kSettingsRow = 61,  // + the row: a switch (settings_list.h), flipped and saved
  kUpdateLauncher = 78, kUpdateAll,  // UPDATE ALL's box (2026-11-30): UPDATE LAUNCHER after a failure; UPDATE ALL
  kUpdateCancel = 82, kUpdateClose,  // UPDATE ALL's box: CANCEL (asking: closed; at work: the download stopped), CLOSE
  kVulkanAgain = 90,  // ours: the Vulkan check again (docs/linux.md)
  kInstallFile = 130, kInstallFileGo,  // INSTALL FROM A DOWNLOADED FILE; its ADD ANYWAY for a file without SHA256SUMS
  kCopy = 160,      // + the row (up to kCopyRows): GAME FILES' list of the copies on this computer (2026-11-24), one taken
  kCopyPick = 168,  // its PICK A FILE: the one picker (1.3.4 had it at kCopy + 1, the second row's id: that row opened the picker)
  kPageTabGame = 200, kPageTabNotes,  // a game's page's tabs (2.2.0): SETTINGS, WHAT'S NEW
  kGameLink = 180,   // the page's LINK AN INSTALL (a picker), UNLINK, UNINSTALL, BACK
  kGameUnlink, kGameUninstall,
  kGameLocate,  // the rebuild row's LOCATE (BT-117): a copy already installed (linked), or a release's file (installed)
  kGameControls = 320,  // a game's page's CONTROLLERS (BT-164): a kit game whose status says `controls`
  kQuitStay = 360, kQuitStop,  // the box on every way out while something installs (BT-196): KEEP GOING, QUIT AND STOP
  kGameConfigure = 321, // a game's page's CONFIGURE (BT-133): a kit game whose status says `configure`
  kCtlSetUp = 330,      // + the device (0 the keyboard, then each controller): CONTROLLERS' SET UP
  kCtlCancel = 352,     // its CANCEL while one is set up
  kGetOriginal = 240,  // the files screen's DOWNLOAD THE GAME FILES (RETRY THE DOWNLOAD after a failure)
  kUninstallGo, kUninstallAll, kUninstallBack,  // UNINSTALL's confirm: the program, the program and its game files, KEEP IT
  // One for each game: + the game (upgrades::update::Game). Room for a million of each, more than any list holds.
  kEach = 1 << 20,
  kGameInstall = 1 * kEach,  // ours, games on demand (sdl_games.h): INSTALL
  kGameUpdate = 2 * kEach,   // UPDATE
  kKitPlay = 3 * kEach,   // PLAY for a game on the setup kit's contract (MW1 Rebuild, Inception's two)
  kGear = 4 * kEach,      // a panel's gear, its game's page (2026-11-24, docs/launcher.md, A game's page)
  kFixGet = 5 * kEach,    // + the needed game: a blocked card's GET <GAME> (2026-11-28): its DOWNLOAD, the needs question first
  kFixSetUp = 6 * kEach,  // + the needed game: SET UP <GAME>, its files screen (its game files are not set up)
  kFixFiles = 7 * kEach,  // GET GAME FILES, its catalog's original files fetched now (after a failure: its files screen)
  kFixEnd = 8 * kEach,
  kPageFiles = 8 * kEach,  // a page's GAME FILES row's FIND YOUR COPY / CHANGE (BT-112): that game's find screen, back here
  kPageOpen = 9 * kEach,   // a needed game's row's OPEN ITS PAGE (BT-112): that game not installed
  kCover = 10 * kEach,     // its cover on the main screen (2.5.0, BT-102): shown in the banner; double-clicked, its button
  kUpdateTick = 11 * kEach,  // + the row: UPDATE ALL's box, a row ticked or unticked
};

constexpr int kCopyRows = 4;  // GAME FILES' list: the copies shown (the rest by PICK A FILE)

// A copy of a game's files on this computer, as GAME FILES lists them (2026-11-24: "the user should be able to pick
// what's used. Some copies have music and some don't"): where, its data's version, whether it is the one in use, and
// what the game would lack with it (the music and movies the user folder holds count for every copy).
using core::Copy;

struct Install {
  bool ok = false;
  std::string dir, version, summary;
  // Found by the search (the installer's places, a drop-in), not set up yet: MECHWARRIOR 3 offers to copy it in
  // first (2026-11-21: once found, the original may be deleted).
  bool elsewhere = false;
};

class App {
 public:
  explicit App(const LauncherOptions& o) : o_(o), locks_(o.locks ? o.locks : std::make_shared<core::Locks>()) {
    jobs_.share(locks_.get(), [](int i) { return core::Jobs::Named{game_key(i), upgrades::update::game_info(upgrades::update::game_at(i)).name}; });
    o_.bins.resize(std::max(o_.bins.size(), sdlfe::family::known_games().size()));  // one a known game, by place
    sdlfe::stop_asking(false);  // an earlier one's quit set it
    for (const std::string& n : installs_.missing()) std::printf(REKIT_LOG "launcher: games: nothing can be installed or removed: %s is not set\n", n.c_str());
  }
  virtual ~App() {
    stop();
    counts_.stop();  // its curls stopped by stop_asking above: at once
    // Work still going, told to stop: done all the same when that came too late. What it did is kept (BT-212); its count
    // isn't sent: a quit never waits on the network. The window is gone: a Setup's end may take a while.
    finder_.end(), controllers_.end();
    jobs_.close();
    locks_->write_kept_at_end();
  }
  App(const App&) = delete;
  App& operator=(const App&) = delete;
  // The games catalog while open (2026-11-27): where its fetches write, and whether this is a check run (hidden, a
  // shot; catalog::may_fetch).
  void set_catalog(const catalog::Here& h, bool check_run) { here_ = h, check_run_ = check_run; }

  // A player's start, in order: the games' programs asked, then what they said and the rest, then the first screen's notes.
  void begin();
  void look(bool wait_for_all);  // wait_for_all (checks, shots): every status is in when it returns
  bool first_notes();            // true: a first start with something to say before PLAY
  // Then again and again: the games' answers, then what goes on by itself. Between the two the screens take their input.
  void answers();
  void step();
  // After step(): how long nothing here is due, for a loop that sleeps. Short while a program, a thread or a server is
  // waited for; else until another launcher's changes are looked at again (once a second), by when all else due is too.
  int idle_ms() const;
  void leave(const std::function<void()>& waiting);  // before the end; `waiting`: a game started from this AppImage runs on
  bool done() const { return done_; }

  // ---- by name: what a page and a terminal ask for (docs/plan-launcher-pages.md, 2.3 and 2.4; actions.cpp) ----
  // Every action is answered once, by JSON: at once, or when what it asked the player is answered. The first one says
  // that no screen of ours is open: what is left open then goes back to the games by itself.
  using Give = std::function<void(const std::string& answer)>;
  void act(const std::string& name, const std::string& input, Give give);
  std::optional<state::Question> question();
  bool answer(const std::string& question, const std::string& choice);  // false: it isn't the one open, or has no such choice
  static constexpr const char* kChangeFolder = "change_folder";         // a choice of every question that names a folder
  state::State fill();
  static int button_of(const std::string& question, const std::string& choice);  // kBack: a plain way back

 protected:
  void stop();  // a quit never waits on the network

  // ---- what the screens do ----
  // The launcher's logic tells and asks these. As they are here nobody looks: it runs with no window at all.
  virtual void changed() {}               // something to show is new
  virtual void activate(int id);          // a button pressed (Id)
  virtual void open_game_page(int i);
  virtual bool in_sight() const { return true; }  // the player could see a game start
  virtual void come_back() {}             // the last game has ended
  virtual void quit_opens() {}            // the question on the way out is about to be put
  virtual void quit_asked() {}            // ... and is there: to be seen
  virtual void folder_changed() {}        // CHANGE FOLDER's: the question is shown afresh
  enum class Picks { kAny, kGameFiles, kDownload, kDisc };
  virtual void pick_file(int what, Picks) { (void)what; }  // the system's file window; picked() with what comes of it
  virtual void pick_folder(int what) { (void)what; }
  virtual bool picking() const { return false; }  // one is open, or about to be
  virtual std::string picking_what() const { return {}; }  // "file" or "folder"
  virtual std::optional<state::Input> input() const { return {}; }
  virtual std::string fitted(const std::string& s, int size, int width) const { return (void)size, (void)width, s; }  // a path or name with its middle cut out
  virtual std::vector<std::string> wrapped(const std::string& s) const { return {s}; }  // an update's notes, a log line each
  virtual bool let_to_front(SDL_Process* game) { return (void)game, false; }  // over the launcher's window
  virtual void open(const std::string& target) { (void)target; }  // a folder, or an address in the player's browser
  virtual void crash_box(const std::string& title, const std::string& words) { (void)title, (void)words; }
  struct Window { bool front = false, hidden = true; };
  virtual Window window() const { return {}; }
  // CONTROLLERS: the devices are the screens' to read.
  virtual std::string pad_back_words() const { return "B"; }
  virtual void controls_opened(const rekit::Toml& settings) { (void)settings, status_.clear(), screen_ = kControls, changed(); }
  virtual void controls_starts(int device) { (void)device, status_.clear(), changed(); }
  virtual core::ControllersEvents::Learnt controls_learn(size_t n, const std::string& mapping) { return (void)n, (void)mapping, core::ControllersEvents::kRefused; }
  virtual void controls_asks() {}
  virtual void controls_ended(int device) { (void)device, changed(); }
  // The checks' presses, each right after what it answers (launcher_checks.inl). A player's start does nothing here.
  virtual void check_presses() {}
  virtual void check_game_install() {}
  virtual void check_cancel_at(int phase) { (void)phase; }
  virtual void check_needs() {}
  virtual void check_place() {}
  virtual void check_file_place() {}
  virtual void check_files_place() {}
  virtual void check_files_to() {}
  virtual void check_go_ahead(bool notes_too = true) { (void)notes_too; }
  virtual bool check_go() { return false; }
  virtual bool check_pick_other() { return false; }
  virtual void check_notes_ok() {}
  virtual void check_play(int id) { (void)id; }
  virtual void check_move_old() {}
  virtual void check_install_anyway() {}
  virtual void check_dialog_keys() {}

  // ---- the launcher ----
  void start_catalog_fetch(const char* why);
  // The counts and the reports (core/counts.h).
  core::Counts counts_{sdlfe::family::get().report_name, sdlfe::own_version(), real_clock(), [](const std::string& url, int seconds, std::string* error) {
                         std::string body;
                         return sdlfe::curl_get(url, seconds, &body, error, false);
                       }};
  core::CountsTo counts_to() const;
  report::Game report_game(int i) const;
  void counts_start(bool final);  // what the start has to send, once the catalog in use names where, or at `final`
  // What an install or update takes to its end (install_game_now, install_file_go).
  job::Part game_part(int i, const char* words) const;
  bool by_setup(int i) const;
  bool in_own_place(int i) const;
  const upgrades::update::Asset* update_asset(int i) const;
  void add_original_parts(int i, std::vector<job::Part>* parts) const;
  void start_job(const std::string& name, std::vector<job::Part> parts);
  void job_drop(int i, const std::string& why);
  void job_tick();
  bool can_cancel() const;
  void take_catalog();
  const char* catalog_waits_for() const;
  void find_install();
  void find_install_older();  // the older programs' path (b2): below
  void find_mw1();
  void mw1_follow();  // the 1989 game's folder, as the Remake says it now
  void run_mw1_remake();          // MW1: the remake's start
  std::string mw1_needs() const;  // MW1: what it still needs, "" when nothing
  void mw1_others(bool* mw3, bool* pm) const;  // MW1: whether it has MechWarrior 3 and Pirate's Moon
  void start_game(bool pm = false);
  void start_pm();
  bool mw3_ready();
  void mw3_notes_seen();
  bool notes_once(const std::vector<std::string>& notes, std::string* crc_kept, const char* key);
  void find_pm();
  void find_pm_older();
  bool mw1_served() const { return kMw1At >= 0 && games_[kMw1At].known && games_[kMw1At].status.setup >= rekit::kServedSetup; }  // b5: its own setup
  std::vector<std::string> with_args(int i);  // --with <id>=<where> for each game game i needs (b5)
  void mw1_too_old();                         // an older Remake without its MechWarrior (1989): its update offered
  void older_game(int i, int play = 0);       // b6: MechWarrior 3 or Pirate's Moon without a served setup: the same
  // GAME FILES on Pirate's Moon (files_pm_): its settings folder as mw3pm
  // finds it, its usual one ("BattleTech/Pirate's Moon", made by mw3pm, not
  // here), what it lacks, and the folder in use.
  std::string pm_usual() const;
  std::string pm_wd();
  std::string files_wd() { return files_pm_ ? pm_wd() : o_.write_dir; }
  // Each game's music and converted movies: its own folder's when it has one, else the user folder (media_dir).
  std::string media() const { return own::media_dir(install_.ok ? install_.dir : std::string(), o_.write_dir); }
  std::string pm_media() { return own::media_dir(pm_dir_, pm_wd()); }
  std::string files_usual() const { return files_pm_ ? pm_usual() : own::usual_folder(); }
  void pm_refresh();
  void pm_refresh_older();
  std::string pm_in_use() const;
  void use_pm(const std::string& dir, const std::string& summary);
  std::vector<std::string> pm_notes(own::Result* check = nullptr);
  std::vector<int> shown_games() const;
  std::string featured_game() const;  // its key, "" none
  static bool featured_new(const std::string& key);
  std::string kept_words(int width) const;
  std::string original_line();  // a card fetching its game files: the stage it is at
  // Everything the screens show, as data (BT-195, launcher_state.h; state.cpp): fill()'s parts.
  std::vector<state::Can> offers(int i, const state::Game& g, const std::string& missing);
  static std::string own_version();
  state::Game fill_game(int i, const std::string& featured);
  void fill_jobs(state::State* s);
  static std::vector<const rekit::LauncherBanner*> banner_items();  // the list's, less those past their last day
  // Under launcher://art/: a picture that changes gets another address, so no page keeps the old one.
  static std::string banner_art(const rekit::LauncherBanner& b, const rekit::LauncherBanner::Picture& p) { return "banner/" + b.key + "/" + p.name + "-" + p.sha256.substr(0, 8); }
  std::optional<state::Finder> fill_finder();
  std::optional<state::Controls> fill_controls();
  std::string ctl_stop_words() const {  // what stops a device's setup, by the letter printed (BT-198)
    const rekit::Capture* cap = controllers_.capture();
    const bool combo = cap && !cap->done() && cap->steps()[cap->at()].combo;  // BT-303
    return controllers_.device() ? std::string(combo ? "It can be two buttons: hold one and press another. " : "") + "Esc on the keyboard stops it." : "Every key is the game's here: CANCEL with the mouse or a controller's " + pad_back_words() + ".";
  }
  bool disc_adds() const { return files_pm_ ? pm_lacks_music_ || pm_lacks_sounds_ : lacks_music_ || lacks_movies_; }  // ADD FROM MY DISC is offered
  bool asking() const;  // question() has one
  std::optional<state::Notes> notes_answer() const;
  state::Notes notes_of(int i) const;
  void keep_message();
  void add_message(const std::string& kind, const std::string& code, const std::string& words);
  std::vector<state::Message> messages_;  // the last five status lines
  int message_ = 0;                       // the last one's id
  // An action asked for by name that is not answered yet (actions.cpp). One at a time asks the player anything.
  struct Actions;
  struct Wanted {
    std::string name, input;
    int game = -1;
    std::vector<Give> gives;   // asked for again meanwhile: the same answer
    int job = 0;               // the last job when it began: a later one is its own
    std::string status;        // the status line then
    bool picks = false;        // the system's file window is open for it
    bool said_no = false, held = false;
    bool asks_first = false;   // its game's answer is needed before it begins
  };
  std::optional<Wanted> wanted_;
  std::vector<Give> checks_wanted_, quits_wanted_;
  std::vector<std::pair<int, Give>> notes_wanted_;
  bool by_name_ = false;
  std::string refusal_;  // the name of the last refusal said
  void settle();         // what has come to its end is answered
  bool still_open() const;
  std::string refused(const std::string& code, const std::string& words);  // the answer, and its message
  void leave_screens();
  bool box_open() const { return upd_box_ != kNoBox && !(by_name_ && upd_box_ == kEndBox); }  // by name its rows stay, over nothing
  core::Store store_;
  core::BannerHidden banner_hidden_;
  std::pair<std::string, std::string> status_code_;  // a status line and the interface's name for it
  std::string state_said_, state_saved_;  // the status line as last filled; the last line written
  int header_game() const;
  void dropped(const std::string& path);
  void picked(int what, const std::string& path);
  void look_at(const std::string& path);
  void search();
  void use_install(const std::string& dir, const std::string& version, const std::string& summary);
  bool data_elsewhere();
  void ask_move(const std::string& to);
  void moved(const core::DataMoved& m, bool closing);
  core::DataMoveEvents data_events();
  // The web pages updated on their own (docs/plan-launcher-pages.md, 3.8), for a launcher whose screens they are: nothing
  // is kept or fetched without use_pages().
  struct PagesFrom {
    std::string own;       // the folder of those it came with
    int interface_no = 1;  // the newest it has
    std::vector<std::string> keys = upgrades::update::signing_keys();
    rekit::pages::Fetch::Get get = sdlfe::curl_get_pages;
  };
  void use_pages(PagesFrom from);
  std::vector<rekit::pages::Keeper::Set> page_sets() { return pages_->order(); }  // for the window, best first
  void pages_up(size_t n);  // what the window says of the n-th
  void pages_passed(size_t n, const std::string& code, const std::string& words);
  std::string pages_said() const { return pages_ ? own_version() + ", " + pages_->said() : std::string(); }  // "3.0.0, pages 13; passed over 14: ..."
  void list_pages(std::vector<rekit::LauncherPages> entries);  // what the games list in use offers
  bool pages_offered() const { return fetch_ && (fetch_->asking() || fetch_->offered() > 0); }
  bool ask_pages();  // the player did; false: there are none
  void take_pages();
  void play();
  void convert_movies(std::function<void()> then);
  void show_vulkan(const std::string& game);  // ours: what to install for Vulkan so `game` starts, TRY AGAIN and BACK
  bool needs_vulkan(int i) const;             // a kit game whose status says it, on this computer
  void notes_refresh();
  void notes_refresh_older();
  std::string in_use() const;
  std::optional<std::string> files_in_use(int i) const;  // the find screen's line: none when none is in use
  void add_disc(const std::string& source);
  // BT-196 (docs/launcher.md, Quitting while something installs): every way out but the computer's own. Asked while
  // work the player would lose goes on; it goes on behind the box, which closes by itself when that work ends.
  void ask_quit(const char* how);
  bool quit_loses_work() const;
  bool goes_on_by_itself() const;
  std::string quit_words();
  void close_quit_box(const char* why);
  bool quit_box_ = false, quit_by_itself_ = false;  // quit_by_itself_: as its buttons were laid out

  LauncherOptions o_;
  enum Screen { kMain, kSetupScreen, kConfirm, kWorking, kNotes, kDataScreen, kCopies, kGamePage, kControls } screen_ = kMain;
  std::vector<std::string> notes_;  // the first start's (launcher_notes)
  Install install_;
  std::string pm_dir_;  // Pirate's Moon's folder, kept as pm_install= in mw3.cfg
  std::string pm_found_;  // the search's Pirate's Moon, not taken: offered when PIRATE'S MOON is chosen
  bool files_pm_ = false;  // GAME FILES' screens are Pirate's Moon's 
  bool pm_lacks_music_ = false, pm_lacks_sounds_ = false;  // pm_refresh
  void log_update_notes(const upgrades::update::Verdict& v);
  // Ours, games on demand (docs/launcher.md, Games on demand): each game's program beside this one (a package or
  // build that carries it), else the one the launcher installed under games_root_; each repo's answer on its card.
  void resolve_games();
  void start_games_check();
  // CHECK FOR UPDATES (2026-11-24): both start checks asked again, the home screen staying; their answers said, and
  // the button turned to UPDATE ALL (N) when any has one.
  void recheck();
  void recheck_done();
  bool rechecking_ = false;
  // UPDATE ALL (2026-11-30, the owner: "if there are any updates available, even one, it says update. you click it, it
  // pops up the question"; docs/launcher.md, Update all): a box over the games lists each update, ticked (a running
  // game's not: it can't be), runs the ticked ones one after another as their own UPDATE would (counted the same), the
  // launcher last as it restarts, and says how each went. A failure doesn't stop the rest; after one the launcher waits
  // for UPDATE LAUNCHER, so the player sees it before the restart.
  struct UpdateRow {
    int game = -1;  // -1: the launcher
    std::string name, from, to;
    bool ticked = true, running = false;
    bool alone = false;  // its all-users Setup asks for Windows' permission: only by its own UPDATE (BT-223)
    bool can_tick() const { return !running && !alone; }
  };
  enum UpdateBox { kNoBox, kAskBox, kRunBox, kEndBox } upd_box_ = kNoBox;
  std::vector<UpdateRow> upd_rows_;
  bool upd_launcher_go_ = false;  // UPDATE LAUNCHER pressed after a failure
  bool upd_open_after_check_ = false;  // a shot's box
  int update_count() const;  // UPDATE ALL (N)'s N: the games with an update, and the launcher
  void open_update_box();
  void update_all_go();
  // The press's group (core/group.h): UPDATE ALL's ticked rows, or a DOWNLOAD's needs and the game after them.
  core::GroupRun::On group_events();
  core::GroupRun group_{group_events()};
  using Item = core::Group::Item;
  const Item* row_item(const UpdateRow& r) const;  // null: not in it (still asked, or left for now)
  bool row_is(const UpdateRow& r, core::Group::State s) const { return row_item(r) && row_item(r)->state == s; }
  void update_row_said(const Item& i);
  std::string update_words(const UpdateRow& r) const;
  const char* update_kind(const UpdateRow& r) const;
  // Offline (2026-11-27, checks_.offline()): every game's repo asked and none answered (a check run's unasked ones never
  // count; MW3_LAUNCHER_OFFLINE in checks). Only the installed games and those coming are listed; with none, the status says what to do.
  std::string empty_words_;  // the list's place, when it has no panel
  void offline_words();
  std::vector<int> game_updates() const;  // the games whose UPDATE is there
  // A DOWNLOAD whose game needs others not installed (2.0.1, docs/launcher.md, A game's needs): asked once
  // (core::Needs), then each need installed as its own DOWNLOAD would be, then the game, one group with one bar.
  int needed_by(int i) const;
  std::string need_where(int n) const;  // the game files of a needed game in use ("" none known): --with's
  bool ask_needs(int i, bool play = false);  // false: nothing missing; `play`: a card's GET <GAME>, i itself kept
  bool needs_asking(int i);             // a game i needs is not installed and its check has not answered
  std::vector<job::Part> needs_parts(const core::Needs& n) const;  // the job's parts: each need, its original files unless found, then the game
  void needs_go();
  void take_games_check();
  void install_game(int i);
  void install_game_now(int i, const std::optional<core::Where>& placed = {});  // `placed`: the question's answer
  // The confirm screen's question (core/questions.h). It stays as asked while its answer works, until the next one.
  core::Open asked_;
  template <class Q>
  const Q* asked() const { return screen_ == kConfirm ? std::get_if<Q>(&asked_) : nullptr; }
  void ask(core::Open q) { asked_ = std::move(q), screen_ = kConfirm; }
  void ask_back();
  std::optional<state::Question> confirm_question() const;
  core::Uninstall uninstall_asked(int width);  // the page's; the files that stay fitted to `width`, 0 whole
  core::Where where_for(core::Where::What what, int i, const std::string& folder, const core::FilePicked& file = {}) const;
  void ask_where(core::Where::What what, int i, const std::string& folder, const core::FilePicked& file = {});
  void ask_place(int i);
  void fetch_files(int i);  // a files row's DOWNLOAD, its folder known
  std::string files_out();   // where "Use these game files?" puts them: the finder's folder()/install, else the user folder's
  void ask_use_files(const std::string& path, const std::string& words);
  void files_into_changed(core::UseFiles* f);
  void install_file_go(core::FilePicked file, std::optional<core::Where> placed = {});
  void file_checked(const core::FilePicked& file, const sdlfe::games::FileCheck& check);
  bool began(const core::Started& s);  // false: refused, or it waits for its game; said
  void game_installed(const sdlfe::games::Done& d, const std::optional<core::Where>& placed, bool from_file, bool closing = false);
  bool get_original(int i);  // after its DOWNLOAD: its original files from its catalog entry, when it lacks them
  void got_original(const core::Job::Ended& e, int i, const sdlfe::games::Done& d);
  // 2026-11-28 (a player's Remake never got its MechWarrior (1989)): a game whose status says its original files are
  // missing gets them from its catalog's source without a press, once for each state (docs/launcher.md, Original files
  // on their own). A failure is kept until the player acts or the next start; never tried again in a loop.
  bool auto_original();
  core::PerGame<bool> original_tried_;
  core::PerGame<std::string> original_failed_;
  bool original_auto_ = false;  // the kOriginal work is shown on its card (no DOWNLOAD screen around it)
  std::optional<core::Refused> original_no_;  // another launcher was at it
  bool original_asked_ = false;  // get_original goes on with the answer it asked for (by name)
  int original_panel_ = -1;     // that card's place in panels_ (its progress line, model())
  bool can_fetch_original(int i) const;  // its catalog lists a source for the version it is
  void original_state_changed(int i);   // a link, an update, an install: tried again
  // What keeps game i from playing (2026-11-28; before, a grayed PLAY that said nothing): the first thing missing as its button
  // (needed games in the catalog's order, then its own files), and all of them for the tip; id 0 when nothing.
  struct Blocked {
    int id = 0;
    std::string label, tip;
    std::vector<std::string> missing;
  };
  Blocked blocked(int i);
  int setup_game() const;
  core::PerGame<std::string> card_logged_;  // each card's button as last logged (the checks read it)
  int needs_wait_ = -1;      // a press whose needs' checks are still asking: asked again once they answer
  bool needs_wait_play_ = false;
  std::string game_words(int i) const;  // a card's line for a game not installed
  bool has(int i) const { return i >= 0 && !game_bin(i).empty(); }  // a game this family has, with a program to start
  const std::string& game_bin(int i) const { return games_[i].bin; }
  // The games on the setup kit's contract (re-setup-kit, rekit/status.h): MW1 Rebuild and Inception's two. Their
  // --status read at the start and after each run or install; PLAY starts them plain (their own setup opens when
  // their game files are missing).
  static bool own_path(int i) { return i >= 0 && (i == kMw3At || i == kPmAt); }  // MechWarrior 3 and Pirate's Moon
  static bool kit_game(int i) { return i >= 0 && !own_path(i) && i != kMw1At; }  // a fetched catalog's new games too: the kit's contract only
  // Removed from the catalog and not on this computer: its repo is not asked, its panel not shown (b7).
  bool removed_away(int i) {
    return upgrades::update::catalog_game(upgrades::update::game_at(i)).state == upgrades::update::CatalogGame::kRemoved && game_bin(i).empty();
  }
  // Marked as coming, not here and no release of it found: nothing about it waits for a server (BT-253).
  bool coming(int i) const {
    using GC = upgrades::update::GameCheck;
    return upgrades::update::catalog_game(upgrades::update::game_at(i)).state == upgrades::update::CatalogGame::kComingSoon && game_bin(i).empty() &&
           checks_[i].kind != GC::kNewer && checks_[i].kind != GC::kUpToDate;
  }
  static bool no_downloads(int i) { return upgrades::update::no_downloads(upgrades::update::catalog_game(upgrades::update::game_at(i))); }
  void run_kit(int i, bool set_up = false);
  void kit_unreadable(int i);
  // The setup of one that serves it (rekit/sdl/setup_serve.h), on the find screens as MW3's: its words, its search, its
  // look at a pick, its install; the recipe is the game's (2026-11-24).
  bool kit_set_up(int i) const;  // its game files are ready, and its setup has been through
  bool kit_serves(int i) const {  // MechWarrior 1 Remake's too (b5)
    return i >= 0 && !own_path(i) && games_[i].known && games_[i].status.setup >= rekit::kServedSetup;
  }
  void open_kit_files(int i, bool play, bool wait);
  void open_kit_files(int i, bool play) { open_kit_files(i, play, !by_name_); }
  void kit_ready(int i, bool play, const std::string& summary);
  // The games here, and what each program says of itself (core/games.h): MechWarrior 3's and Pirate's Moon's too, for
  // their panels (b2, docs/launcher-split.md). Always asked on a thread; asks_collect takes the answers each frame. At
  // the start (starting_) all at once, waited for before the first frame.
  // Another launcher or a command on this data folder (core/locks.h). What this one saves goes through save(): written at
  // once, or kept and written when the other lets go.
  static constexpr const char* kMovingElsewhere = "Another launcher is moving your data folder. Open this one again when that has ended.";
  std::shared_ptr<core::Locks> locks_;
  Uint64 others_at_ = 0;
  std::set<int> others_did_;  // the games to read again, once nothing here is at them
  bool kept_said_ = false;
  void look_at_others();
  void mend_game(int i);
  void save(std::function<void()> write);
  void keep(const std::string& key, const std::string& value, const std::string& in = {});  // in the settings file, `in` another folder's
  void mark_seen(int i);
  bool save_setting(settings::Id id, double value, std::vector<std::string>* lines);
  core::PerGame<core::LockHold> plays_;  // each running game's, shared with the other launchers it runs from
  core::Games games_{[](const core::Question& q, const std::atomic<bool>& stop) {
    core::Answer a;
    a.ok = sdlfe::games::kit_status(q.bin, &a.said, q.args, q.seconds, &a.why, &stop, &a.see_out);
    return a;
  }};
  bool starting_ = false;
  Uint64 looked_ns_ = 0;  // when look() had what the first frame shows
  std::vector<std::string> status_args(int i);
  void status_collect();
  // What a game's answer is followed by: its copy found again, its notes and what it lacks read again; kThenRemake: an ask of
  // ask_later's, after which the Remake is asked too (it is given that game's copy).
  enum After { kNoMore = 0, kFindCopy = 1, kReadNotes = 2, kThenRemake = 4 };
  std::map<int, int> after_;
  std::map<int, std::function<void()>> then_;  // and by this, once
  core::Question question(int i, settings::Id seconds = settings::kStatusSecondsStart);
  void kit_ask(int i, int after = kNoMore);   // its copy or its files changed
  void after_answer(int i);
  void take_answer(int i);
  void ask_now(int i);                         // waited for, the picture still (a search's: BT-215)
  void needs_follow();                         // a needed game's copy moved: who is given it (--with) asked again
  std::map<int, std::string> need_was_;
  // A status unknown is never an older program (mech1-remake-re #2, 2026-11-26): it is asked again, "Checking ..."
  // meanwhile (the Remake's at the start too), and a PLAY pressed is pressed again once it answers (core::PlayWait);
  // one that still gives none is said, its reason in the log.
  core::PlayWait wait_;
  bool wait_said_ = false;  // that press asked for the ask: no answer is said
  bool play_waits(int i, int id);
  void end_wait(int id);
  bool checking(int i) const { return games_[i].checking; }
  bool answers_soon(int i) const { return by_name_ && games_[i].checking && games_.asking(i); }  // waited for in turns
  std::string work_stuck(int i) const;  // its program would not end: nothing done
  core::Ending hold_for_work(int i) { return games_.hold(work()->holds = i); }
  static constexpr int kAskEndMs = 6000;  // a stopped ask's program, given this long to end (run_program's own 5 s)
  bool may_ask(int i);
  bool ask_later(int i);
  void asks_collect(bool lay = true);
  void asks_wait();
  void not_answered(int i, int play);
  void log_status(int i);
  std::string asked_name(int i) const;
  std::string program_tag(int i);
  // MechWarrior 3's or Pirate's Moon's program answers for its files ("setup": 1) about the copy in use (`dir`, ""
  // any). Else, an older program or the game's own find screen (no program of its own to ask), the launcher checks
  // the files itself as before: the older programs' path, which ends at b6 (docs/launcher-split.md).
  bool status_for(int i, const std::string& dir = {}) const;
  // GAME FILES' operations (b3): through the game's served setup when its program answers for its files (the
  // screens stay MechWarrior 3's and Pirate's Moon's own); else the older path, in this program (ends at b6).
  int kit_files() const { return finder_.game() >= 0 && !own_path(finder_.game()) ? finder_.game() : -1; }  // -1: MW3's or Pirate's Moon's
  int files_game() const { return kit_files() >= 0 ? kit_files() : own_files_game(); }  // the game the find screens are for
  int own_files_game() const { return files_pm_ ? kPmAt : kMw3At; }  // -1: a family without them
  // --copies, --add and --first-run came with the status's play (re-setup-kit 78e1a76): a game whose status lacks it
  // (mech3-re 1.4.0 to 1.5.2, pm-v1.2.9 and 1.2.10) would open its setup screen on them, so it is never asked.
  bool serves_extras(int i) const { return status_for(i) && games_[i].status.play >= rekit::kPlayOptions; }
  // The search itself is core::Finder's (BT-214); this is what these screens give it and make of what it says.
  core::SetupWork setup_work();
  core::FinderEvents finder_events();
  core::FinderGame finder_game(int i);
  rekit::SetupMessage find_words(int i) const;  // the find screen's
  core::Here known_copy(int i);   // what this launcher knows of its files, before its program searches
  void told(const std::optional<core::Refused>& no);
  void served_installed(const core::Job::Ended& e, bool pm);
  void disc_added(const core::Job::Ended& e, bool pm, bool music);
  bool movies_pending();  // b4: the movies to convert before the game (its status's pending step)
  std::string games_root_;
  // Ours (2026-11-22): each game's own folder, picked: its program and its game files there, the user folder
  // keeping pilots, saves, settings and mods. mw3.cfg's games_<key>=; empty: the games folder (program) and the
  // user folder (game files), as before.
  // Where a page's files DOWNLOAD put game i's original files (BT-117, mw3.cfg files_<key>=): the kit's --folder L, its
  // install/ in it; "" the game's own folder.
  // The game's folder L in the family folder (2026-11-28, sdl_games::family_place): where a new copy goes; `why` its
  // fallback (shown on INSTALL TO). An older launcher's copy in games_root_/<key> is used and updated there only while
  // L can't take it, and moved into L at its next UPDATE.
  // Where the launcher's copy of game i is: its picked folder, else L when the copy is there, else the games folder
  // when an older launcher's is, else L.
  std::string game_root(int i) const {
    const upgrades::update::Game g = upgrades::update::game_at(i);
    if (!games_[i].place.empty()) return games_[i].place;
    if (games_[i].family.empty() || sdlfe::games::installed(games_[i].family, g, nullptr, nullptr)) return games_[i].family.empty() ? games_root_ : games_[i].family;
    return sdlfe::games::installed(games_root_, g, nullptr, nullptr) ? games_root_ : games_[i].family;
  }
  std::string new_place(int i) const { return games_[i].place.empty() ? games_[i].family : games_[i].place; }  // where an install goes
  void finish_move(int i, const sdlfe::games::Moved& m);
  void move_older(int i, const std::string& to, const std::string& older);
  sdlfe::games::Repoint repoint(int i);
  // Which copy PLAY starts (core::Game::Source): the linked one from mw3.cfg link_<key>=, found at the start or picked
  // on the game's page; unlinked_<key>= keeps one the player unlinked from being linked again.
  static constexpr auto kNoCopy = core::Game::kNoCopy, kBeside = core::Game::kBeside, kOwnCopy = core::Game::kOwnCopy, kLinked = core::Game::kLinked;
  std::string tag_of(int i) const { return games_[i].tag(); }
  // Game i's RE_UPDATE_AVAILABLE (2026-11-29): the newer release this run's check found for the copy it installed
  // (the card's UPDATE), its full tag. "" for one up to date, one whose check failed or was not made, one beside this
  // launcher (not its to update), and one with no release tag (a build of its own).
  // The same, logged as it is given to the game's start.
  std::string say_update(int i) const {
    const std::string tag = update_available(i);
    if (!tag.empty()) std::printf(REKIT_LOG "launcher: %s=%s for its start\n", sdlfe::kUpdateAvailableEnv, tag.c_str());
    return tag;
  }
  std::string update_available(int i) const {
    if (games_[i].beside || tag_of(i).empty()) return {};
    if (checks_[i].kind != upgrades::update::GameCheck::kNewer || checks_[i].release.tag.empty()) return {};
    return checks_[i].release.tag;
  }
  std::string record_folder(int i);  // where game i's program records itself (sdl_games.h kProgramRecord); "" not known
  core::FoundCopy find_link(int i);
  void link_picked(const std::string& path);
  void unlink_game();
  void uninstall_go(bool files);
  int page_game_ = -1;           // kGamePage's game
  bool page_confirm_ = false;    // its UNINSTALL asked: the confirm in its place
  rekit::InstallFiles own_rest_;  // what in its game files is not the game's, for that question
  core::PerGame<sdlfe::games::SetupCopy> setup_copy_;  // the linked copy's Setup install (BT-223)
  core::PerGame<sdlfe::games::Removal> removal_;  // why the linked copy is not the launcher's to remove (its row)
  bool page_notes_ = false;  // the page's tab: WHAT'S NEW (2.2.0, docs/launcher.md, A game's page)
  core::Notes whats_new_;    // each game's notes, and which were seen
  void keep_notes(int i, const core::Notes::List& n, bool merge) { whats_new_.keep(o_.write_dir, game_key(i), n, merge); }
  static std::string game_key(int i) { return upgrades::update::game_info(upgrades::update::game_at(i)).key; }
  // A page's WHAT'S NEW notes asked of the game's lists (BT-97): when the catalog judged it and an update waits,
  // once a game a session, on the page's opening, never at a start.
  struct NotesAsk {
    std::thread th;
    std::atomic<bool> done{false};
    int game = -1;
    std::vector<upgrades::update::Notes> notes;
    ~NotesAsk() {
      if (th.joinable()) th.join();
    }
  };
  std::unique_ptr<NotesAsk> notes_ask_;
  core::PerGame<bool> notes_asked_;
  void start_notes_ask(int i);
  void take_notes_ask();
  std::vector<upgrades::update::Notes> notes_shown(int i, std::string* none) const;  // none: said when there are none
  // A key's or the d-pad's scroll of WHAT'S NEW in lines (a page 8, Home and End all the way); 0 none.
  bool notes_shown() const { return screen_ == kGamePage && page_notes_ && !page_confirm_; }
  int files_page_ = -1;          // the game page whose GAME FILES opened the find screen: its BACK
  bool can_open_files(int i) const;
  void open_files(int i);
  struct FilesRow {
    state::FileSet set;
    bool linked = false, downloads = false;           // downloads: its catalog lists a source
    bool finds = false, opens_page = false, can_download = false;  // LOCATE on its find screen, or its page; DOWNLOAD
  };
  FilesRow files_row(int g, bool own) const;
  bool back_to_files_page();    // a find screen done: the page that opened it (BT-112)
  // Where a game's files were downloaded from (BT-112): <write dir>/files-from/<key>.txt, "<source>\t<folder>", kept
  // while that folder is the one in use.
  void save_files_from(const std::string& key, const std::string& from, const std::string& where);
  std::string files_from(const std::string& key, const std::string& where) const;
  core::ControllersWork controllers_work();
  core::ControllersEvents controllers_events();
  bool ctl_offered(int i);
  bool cfg_offered(int i);
  void configure_game(int i);
  std::string output_file(int i, const char* end) const;  // for what a game prints: in the data folder, its key first
  void open_controls(int i);
  void resolve_game(int i, bool refresh);
  void read_places(int i);
  bool gone(int i);
  void clear_old_files(const std::string& own, const char* what);
  void read_own_rest();          // own_rest_, for the page's game
  std::string own_files(int i);  // the game files UNINSTALL may remove with the program (see its definition)
  core::Newest checks_;
  // The catalog fetched while open (2026-11-27, docs/launcher.md, A catalog fetched while open): one fetch at a time on
  // its thread; what it cached put in use at the next idle moment (catalog_waits_for), never one start later.
  catalog::Here here_;
  bool check_run_ = false;
  core::CatalogFetch catalog_;
  // One bar for a press (2026-11-27, docs/launcher.md, One bar for a press): DOWNLOAD (the game, its original files,
  // their setup), UPDATE, UPDATE ALL, the launcher's own update; its parts' bytes one total.
  std::unique_ptr<job::Job> job_;
  int job_count_ = 0;        // the presses so far: its group's id in the state
  std::string job_said_;     // its last logged part line
  bool goes_in_ = false;     // the work's files go in, as last seen (Job::goes_in)
  Uint64 job_logged_ms_ = 0;
  // BT-136: one game's update downloaded in the background while PLAY stays live, put in place once the game isn't
  // running (core::Installs::update_by_itself). Tried once for each game, again after work that stopped it.
  core::PerGame<bool> auto_tried_;
  core::PerGame<std::string> kept_at_;  // the version the player put it back to (core/kept_version.h), the settings' kept_<key>=
  core::PerGame<bool> held_logged_;       // that it is held back, in the log
  // What a page shows of them (BT-266, docs/plan-launcher-pages.md, "Updates by themselves"). One that failed, until it is
  // in or a newer one is known; what came in, until the player has seen it.
  struct NotIn {
    std::string to, words, code = {};
  };
  core::PerGame<NotIn> auto_failed_;
  NotIn own_failed_;
  core::CameIn came_in_;
  bool shown_ = false;  // the state went to a page in front
  bool auto_games() const;     // they are updated in the background at all
  struct ByHand {
    const char* code;  // needs_permission | needs_player | kept_version
    std::string words, log;
  };
  void set_kept(int i, const std::string& kept);
  std::string kept_line(int i) const;  // "" when nothing holds it back
  std::optional<ByHand> needs_player(int i) const;  // why this one's newer version isn't put in without the player
  std::optional<ByHand> own_needs_player() const;
  void fill_quiet_jobs(state::State* s);
  void see_updates();
  Uint64 auto_at_ = 0;  // not before then: another launcher was at it
  void auto_update_games();
  // The launcher's own newer version, asked for at every start (core/own_update.h).
  void start_self_check();
  void take_self_check();
  core::OwnUpdateWork own_work();
  core::OwnUpdateEvents own_events();
  std::string pm_data_;                  // ... its data's version ("1.0", "unknown", "incomplete")
  std::vector<std::string> mw3_check_notes_;  // start_check's for MW3, part of notes_ (notes_refresh)
  std::string mw3_program_, pm_program_, mw1_program_;  // each game's program's version (--version), once at the start
  bool entries_logged_ = false;
  // The games running, one a game (2026-11-26: the launcher stays open beside them, docs/launcher.md, While a game
  // runs). MechWarrior 3 and Pirate's Moon say their first frame through the ready file; a kit game is
  // counted up from its start.
  // The games that run (core/runs.h, BT-214).
  core::Runs runs_{sdlfe::family::get().program, run_programs(), run_events()};
  core::Programs run_programs();
  core::RunEvents run_events();
  bool begin_run(core::RunAsk ask);  // started, and counted as a play unless it is its settings
  void game_ended(const core::RunEnd& e);
  bool running(int i) const { return runs_.running(i); }
  core::Played played_;
  bool mw1_logged_ = false;  // MW1: its entry's line said once
  bool mw1_remake_ = false;  // MechWarrior 1 Remake's mw1 beside ours
  // MechWarrior 1 Remake's program; its MechWarrior (1989) folder: its status's where (b5), an older one's mw1_game=
  std::string mw1_exe_, mw1_game_;
  // The covers (2.5.0, BT-102): the game a cover picked (its key; "" none yet: the featured one), its panel in panels_,
  // each cover's game by its log name (MW3_LAUNCHER_PRESS picks a game whose buttons are not shown yet), the logged.
  std::string picked_, featured_logged_ = "-", picked_logged_;
  std::string status_;
  bool status_good_ = true;
  Vulkan vulkan_ = Vulkan::kOk;  // ours (docs/linux.md, Vulkan): what the last check found
  core::Jobs jobs_{&games_, [this](int i) { kit_ask(i); }, [this](const core::Job& j, const own::Result& r) {
                     if (!job_ || !r.ok) return;  // its parts of the bar done, though it ended between two frames
                     if (!j.job_key.empty()) job_->done(j.job_key);
                     if (!j.setup_key.empty()) job_->done(j.setup_key);
                   }};
  core::Job* work() const { return jobs_.now(); }
  core::About about(int i);
  core::InstallEvents install_events();
  core::Installs installs_{&games_, &jobs_, sdlfe::games::file_work(), install_events()};
  core::Finder finder_{&jobs_, setup_work(), finder_events()};
  core::Controllers controllers_{&jobs_, controllers_work(), controllers_events()};
  core::OwnUpdate own_update_{&jobs_, sdlfe::family::get().product, own_work(), own_events()};
  core::DataMove data_move_{&games_, &jobs_, own::data_game(), data_events()};
  std::string shot_words_, shot_ask_;  // MW3_LAUNCHER_SHOT_WORDS (checks): a screen's, a question's
  bool play_after_notes_ = false;  // the notes after an install: their OK starts the game
  bool pm_after_notes_ = false;    // ... Pirate's Moon (its notes, start_pm)
  bool from_files_ = false;        // the find screen opened by GAME FILES: a new pick goes back to the games
  bool converted_ = false;               // tried once this start (a failure is not retried before the game)
  int disc_back_ = 0;              // the screen ADD FROM MY DISC returns to (Screen)
  bool lacks_music_ = false, lacks_movies_ = false;
  LauncherChoice choice_;
  bool done_ = false;
  std::unique_ptr<rekit::pages::Keeper> pages_;
  std::unique_ptr<rekit::pages::Fetch> fetch_;  // ends before its keeper
  bool pages_asked_ = false;                    // by the player, who is told what came of it
};

}  // namespace sdlfe::app
