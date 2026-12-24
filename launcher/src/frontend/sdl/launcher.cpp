#include "frontend/sdl/system_pickers.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/family_games.h"
#include "frontend/sdl/vulkan_check.h"
#include "frontend/sdl/launcher.h"
#include "frontend/sdl/launcher_ui.h"
#include "frontend/sdl/launcher_settings.h"
#include "frontend/sdl/settings_list.h"
#include "frontend/sdl/log_start.h"
#include "frontend/sdl/sdl_focus.h"
#include "frontend/sdl/launcher_folder.h"
#include "frontend/sdl/launcher_pick_start.h"
#include "frontend/sdl/font_search.h"
#include "frontend/sdl/text_fit.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <thread>

#include "frontend/sdl/launcher_own.h"
#include "rekit/portable.h"
#include "frontend/sdl/sdl_update.h"
#include "frontend/sdl/sdl_quit.h"
#include "frontend/sdl/sdl_report.h"
#include "frontend/sdl/sdl_catalog.h"
#include "frontend/sdl/launcher_job.h"
#include "frontend/sdl/sdl_games.h"
#include "rekit/sdl/controls_input.h"
#include "upgrades/update/games.h"
#include "upgrades/update/whats_new.h"

namespace sdlfe {

namespace {
// A game's series line (BT-110): the catalog's "series", else its section (a catalog before revision 20).
std::string caps(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}
std::string series_of(const upgrades::update::CatalogGame& e) { return e.series.empty() ? e.section : e.series; }

// How long the launcher waits for the game's first frame before it says so
// on its status line: the settings' (20 s), MW3_LAUNCHER_READY_MS for the checks.
double ready_wait_ms() {
  const char* e = sdlfe::family::sdl_env("LAUNCHER_READY_MS");
  return e ? std::atof(e) : settings::get(settings::kFirstFrameSeconds) * 1000.0;
}
namespace fs = std::filesystem;
// 16:9 (2026-11-08): a shot's size, and the layout's units (launcher_ui.h).
constexpr int W = 854, H = 480;
// ADD FROM MY DISC's line under its name: short enough for the plate at its font (it was cut in the middle).
constexpr char kAddDiscSub[] = "A disc in a drive, its image, a download (.zip) or any file of it";
// The setup screens' game names, by header_game(): the header of a game's own start (2026-11-22); in the launcher
// the line under BATTLETECH (2026-11-24).
// A screen's game under BATTLETECH, by upgrades::update::Game: its catalog entry's heading (games.json).
const char* header_name(int game) { return upgrades::update::catalog_game(upgrades::update::game_at(game)).heading.c_str(); }
constexpr int kCopyRows = 4;  // GAME FILES' list: the copies shown (the rest by PICK A FILE)
// A panel's words' width (assets/launcher/ui/launcher.rcss, .panel .about), its lines chosen by it.
constexpr int kRowWidth = 640 - 2 - 28 - 2 * 112;  // a game page's row: its words beside two buttons
constexpr int kAboutWidth = 752 - 2 - 12 - 76 - 16 - 16 - 224 - 14;
// The launcher's name in its header and window (2026-11-22: "Battletech" at the top, for the whole family).


// ---- art ----

std::string assets_dir() {
  std::error_code ec;
  if (const char* base = SDL_GetBasePath()) {
    const fs::path p = fs::path(base) / "assets" / "launcher";
    if (fs::is_directory(p, ec)) return p.string();
  }
#ifdef REKIT_LAUNCHER_ASSETS_DIR
  const fs::path p = fs::path(REKIT_LAUNCHER_ASSETS_DIR) / "launcher";
  if (fs::is_directory(p, ec)) return p.string();
#endif
  return {};
}
// The font: assets/launcher/font.ttf, which every package carries, else a
// condensed system face (launcher.md, Open), else on Linux whatever a walk of
// the font folders finds (an install without the fonts at these places).
std::string font_path(const std::string& dir) {
  std::error_code ec;
  std::vector<std::string> tries;
  if (!dir.empty()) tries.push_back((fs::path(dir) / "font.ttf").string());
  tries.insert(tries.end(), {"C:/Windows/Fonts/bahnschrift.ttf", "C:/Windows/Fonts/arialbd.ttf",
                             "/System/Library/Fonts/Supplemental/DIN Condensed Bold.ttf",
                             "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                             // Linux (docs/linux.md): a narrow face first, at Debian/Ubuntu's,
                             // Fedora's and Arch's places, then a plain bold one.
                             "/usr/share/fonts/truetype/liberation/LiberationSansNarrow-Bold.ttf",
                             "/usr/share/fonts/liberation-narrow/LiberationSansNarrow-Bold.ttf",
                             "/usr/share/fonts/liberation/LiberationSansNarrow-Bold.ttf",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf",
                             "/usr/share/fonts/dejavu-sans-fonts/DejaVuSansCondensed-Bold.ttf",
                             "/usr/share/fonts/TTF/DejaVuSansCondensed-Bold.ttf",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                             "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf",
                             "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
                             "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"});
  for (const std::string& t : tries)
    if (fs::exists(t, ec)) return t;
#if !defined(_WIN32) && !defined(__APPLE__)
  return sdlfe::pick_font(sdlfe::scan_fonts(sdlfe::font_folders()),
                          {"LiberationSansNarrow-Bold.ttf", "DejaVuSansCondensed-Bold.ttf", "NotoSans-CondensedBold.ttf",
                           "LiberationSans-Bold.ttf", "DejaVuSans-Bold.ttf", "NotoSans-Bold.ttf"}, sdlfe::has_latin);
#else
  return {};
#endif
}

// The panels' small lines (2026-11-24): assets/launcher/font_body.ttf (Saira Condensed Medium), else the lettering's.
std::string body_font_path(const std::string& dir) {
  std::error_code ec;
  if (!dir.empty() && fs::exists(fs::path(dir) / "font_body.ttf", ec)) return (fs::path(dir) / "font_body.ttf").string();
  return font_path(dir);
}

// A card's status from a ready line ("Ready, official: data 1.2, program v1.1.3, ") and the folder: the verdict,
// the versions, the folder, a line each.
std::vector<std::string> status_lines(const std::string& ready, const std::string& dir) {
  std::string r = ready;
  while (!r.empty() && (r.back() == ' ' || r.back() == ',')) r.pop_back();
  const size_t colon = r.find(": ");
  if (colon == std::string::npos) return {r, dir};
  return {r.substr(0, colon), r.substr(colon + 2), dir};
}
// ---- text ----

// Words measured as the screens draw them (launcher_ui.h), in the layout's units.
struct Text {
  LauncherUi* ui = nullptr;
  bool body = false;  // the panels' small lines' font
  int width(const std::string& s, int size) const { return ui->width(s, size, body); }  // a narrow space as it is drawn
  int line_skip(int size) const { return ui->line_skip(size, body); }
  // `s` shortened from the middle with "..." until it is `width` across; its
  // first `keep` characters stay whole (a folder's start and end both show).
  std::string fit(const std::string& s, int size, int width, size_t keep = 0) const {
    return fit_middle(s, keep, width, [&](const std::string& t) { return this->width(t, size); });
  }
  // `s` as lines no wider than `width` (its own '\n's kept).
  std::vector<std::string> wrap(const std::string& s, int size, int width) const {
    std::vector<std::string> lines;
    std::string line, word;
    auto flush_word = [&] {
      if (word.empty()) return;
      const std::string tryl = line.empty() ? word : line + " " + word;
      if (!line.empty() && this->width(tryl, size) > width) lines.push_back(line), line = word;
      else line = tryl;
      word.clear();
    };
    for (char ch : s) {
      if (ch == '\n') flush_word(), lines.push_back(line), line.clear();
      else if (ch == ' ') flush_word();
      else word += ch;
    }
    flush_word();
    if (!line.empty()) lines.push_back(line);
    return lines;
  }
};



// The pickers' filters: every file shown (2026-11-24: a filter hid the downloads, or every zip from ADD FROM
// MY DISC); what a pick is comes from its content.
// The first shows every file and is the one a picker opens with; the others narrow a full folder.
const SDL_DialogFileFilter kGameFiles[] = {{"All files", "*"},
                                           {"Downloads (.zip .7z .rar)", "zip;7z;rar;tar;gz;tgz;xz"},
                                           {"Disc and disk images (.iso .cue .adf)", "iso;cue;bin;img;adf;ima;dsk"},
                                           {"Programs (.exe)", "exe"}};
constexpr int kGameFilesCount = 4;
// INSTALL FROM A DOWNLOADED FILE's: a game's own download for this computer (sdl_games.h).
const SDL_DialogFileFilter kPackageFiles[] = {{"A game's download (.zip, .dmg, .AppImage)", "*"}};
const SDL_DialogFileFilter kDiscFiles[] = {{"All files", "*"},
                                           {"Downloads (.zip .7z .rar)", "zip;7z;rar;tar;gz;tgz;xz"},
                                           {"Disc images (.cue .iso)", "cue;iso;bin;img"}};
constexpr int kDiscFilesCount = 3;

// The find screen's words (2026-11-02): what the game needs, and that
// nothing of the player's is changed.
const char* const kFindWords =
    "MechWarrior 3 needs your own copy of the game. Show us your disc, a disc image or download (.iso, .cue, .zip), "
    "or a folder where it's installed. We copy what the game needs into your user folder; your disc and any "
    "installed copy are left untouched.";
const char* const kFindWordsPm =
    "Pirate's Moon needs your own copy of the game. Show us its disc, a disc image or download (.iso, .cue, .zip), "
    "or a folder where it's installed. We copy what the game needs into its own user folder; your disc and any "
    "installed copy are left untouched.";

// ---- the screens ----

struct Button {
  int id = 0;
  std::string group;  // where the document has it (<x buttons="group">, assets/launcher/ui/launcher.rml)
  std::string label, sub;
  bool enabled = true;
  size_t sub_keep = 0;  // the sub's start kept whole when it is shortened to fit
  std::string kind = "plate";  // plate (the other screens' steel), amber, flat (the bottom row), gear (a panel's, a
                               // cog), seg (a split button's end, 2026-11-22: a game's UPDATE joined to its PLAY)
  std::string name;  // what the log and the checks call it ("" the label): a panel's PLAY by its game
  std::string tip;   // said on the status line while it is under the mouse or focused (a blocked card's list of what is missing)
  std::string right;  // a tick row's words at its right end (UPDATE ALL's box); a cover's action word
  std::string img, tag, act;  // a cover's (2.5.0): its picture, its tag, its action word's class
  const std::string& log_name() const { return name.empty() ? label : name; }
};

enum Id {
  kMw3 = 1, kPm, kQuit, kMw1,
  kFind = 10, kPoint, kBack,
  kPatch,  // the 1.2 patch's zip: unreachable since the patch is built in (patch12.h), its code kept
  kAddDisc = 20,
  kGo = 30, kCancel, kNotesOk, kPickOther,
  kPickFile, kPickFolder, kPlayNoMusic,  // ours: PICK A FILE; PICK A FOLDER; the no-music dialog's PLAY WITHOUT MUSIC (2026-11-24)
  kInstallTo, kPlaceGo,  // ours: CHANGE FOLDER (the game's folder, picked) and the card INSTALL's go once asked where
  kNeedsGo,              // ours (2.0.1): INSTALL ALL, a DOWNLOAD's games it needs first (confirm 9)
  kData = 40, kDataPick, kDataUsual, kMoveGo, kRemoveOld, kKeepOld,
  kUpdates = 49,
  kSelfUpdate = 50,  // the update's notes and question (a shot's; UPDATE ALL's box replaced its press, 2026-11-30)
  kSettings = 60,     // the top bar's gear: the launcher's settings dropped down over the games, or put away (BT-152)
  kSettingsRow = 61,  // + the row: a switch (settings_list.h), flipped and saved
  kUpdateLauncher = 78, kUpdateAll,  // UPDATE ALL's box (2026-11-30): UPDATE LAUNCHER after a failure; UPDATE ALL
  kUpdateGo = 80, kUpdateNotNow,  // the UPDATE screen: UPDATE and BACK (2026-11-23: no paging arrows)
  kUpdateCancel = 82, kUpdateClose,  // UPDATE ALL's box: CANCEL (asking: closed; at work: the download stopped), CLOSE
  kVulkanAgain = 90,  // ours: the Vulkan check again (docs/linux.md)
  kGameInstall = 110,  // ours, games on demand (sdl_games.h): + the game (upgrades::update::Game), INSTALL
  kGameUpdate = 120,   // + the game: UPDATE
  kInstallFile = 130, kInstallFileGo,  // INSTALL FROM A DOWNLOADED FILE; its ADD ANYWAY for a file without SHA256SUMS
  kKitPlay = 150,  // + the game: PLAY for a game on the setup kit's contract (MW1 Rebuild, Inception's two)
  kCopy = 160,      // + the row (up to kCopyRows): GAME FILES' list of the copies on this computer (2026-11-24), one taken
  kCopyPick = 168,
  kPageTabGame = 200, kPageTabNotes,  // a game's page's tabs (2.2.0): SETTINGS, WHAT'S NEW
  kGear = 170,       // + the game: a panel's gear, its game's page (2026-11-24, docs/launcher.md, A game's page)
  kGameLink = 180,   // the page's LINK AN INSTALL (a picker), UNLINK, UNINSTALL, BACK
  kGameUnlink, kGameUninstall, kGameBack,
  kGameRemove,  // UNINSTALL of the linked copy (2026-11-24)
  kGameLocate,  // the rebuild row's LOCATE (BT-117): a copy already installed (linked), or a release's file (installed)
  kFixGet = 210,     // + the needed game: a blocked card's GET <GAME> (2026-11-28): its DOWNLOAD, the needs question first
  kFixSetUp = 220,   // + the needed game: SET UP <GAME>, its files screen (its game files are not set up)
  kFixFiles = 230,   // + the game: GET GAME FILES, its catalog's original files fetched now (after a failure: its files screen)
  kPageFiles = 300,  // + the game: a page's GAME FILES row's FIND YOUR COPY / CHANGE (BT-112): that game's find screen, back here
  kGameControls = 320,  // a game's page's CONTROLLERS (BT-164): a kit game whose status says `controls`
  kQuitStay = 360, kQuitStop,  // the box on every way out while something installs (BT-196): KEEP GOING, QUIT AND STOP
  kGameConfigure = 321, // a game's page's CONFIGURE (BT-133): a kit game whose status says `configure`
  kCtlSetUp = 330,      // + the device (0 the keyboard, then each controller): CONTROLLERS' SET UP
  kCtlCancel = 352,     // its CANCEL while one is set up
  kPageOpen = 310,   // + the game: a needed game's row's OPEN ITS PAGE (BT-112): that game not installed
  kGetOriginal = 240,  // the files screen's DOWNLOAD THE GAME FILES (RETRY THE DOWNLOAD after a failure)
  kUninstallGo, kUninstallAll, kUninstallBack,
  kCover = 260,  // + the game: its cover on the main screen (2.5.0, BT-102): shown in the banner; double-clicked, its button
  kUpdateTick = 250,  // + the row: UPDATE ALL's box, a row ticked or unticked (up to kMaxGames + 1 rows)  // UNINSTALL's confirm: the program, the program and its game files, KEEP IT  // its PICK A FILE: the one picker (1.3.4 had it at kCopy + 1, the second row's id: that row opened the picker)
};

// A copy of a game's files on this computer, as GAME FILES lists them (2026-11-24: "the user should be able to pick
// what's used. Some copies have music and some don't"): where, its data's version, whether it is the one in use, and
// what the game would lack with it (the music and movies the user folder holds count for every copy).
struct Copy {
  std::string path, version;
  bool in_use = false;
  std::vector<std::string> missing;
};

struct Install {
  bool ok = false;
  std::string dir, version, summary;
  // Found by the search (the installer's places, a drop-in), not set up yet: MECHWARRIOR 3 offers to copy it in
  // first (2026-11-21: once found, the original may be deleted).
  bool elsewhere = false;
};

// An operation on a worker thread (MW3's setup calls, launcher_mw3_setup.h, run on the caller's).
struct Work {
  std::thread th;
  std::mutex m;
  own::Progress progress;
  own::Result result;
  std::atomic<bool> cancel{false}, done{false};
  std::string title;
  // Its share of the press's one bar (launcher_job.h): the parts it fills, its download's bytes, and its phase (0 not
  // yet, 1 the bytes coming, 2 past them, 3 the game's setup).
  std::string job_key, setup_key;
  std::atomic<uint64_t> got{0};
  std::atomic<int> phase{0};
  sdlfe::games::Meter meter() {
    return {[this](uint64_t g) { got = g, phase = 1; }, [this] { phase = 2; }, [this] { phase = 3; }};
  }
  enum Kind { kOther, kLook, kInstallIt, kAddDisc, kConvert, kMoveData, kRemoveData, kUpdateDownload, kGameInstall, kGameFileCheck, kUninstall, kKitLook, kKitInstall, kOriginal } kind = kOther;  // a look, an install, ADD FROM MY DISC, the movies
  ~Work() {
    cancel = true;
    if (th.joinable()) th.join();
  }
  void start(std::string t, std::function<own::Result(const own::ProgressFn&)> op) {
    title = std::move(t);
    std::printf("mw3: launcher: work: %s\n", title.c_str());  // the checks follow it
    th = std::thread([this, op] {
      own::Result r = op([this](const own::Progress& p) {
        std::lock_guard<std::mutex> g(m);
        if (p.stage != progress.stage) std::printf("mw3: launcher: work stage: %s\n", p.stage.c_str());  // the checks: its words
        progress = p;
        return !cancel.load();
      });
      std::lock_guard<std::mutex> g(m);
      result = std::move(r);
      done = true;
    });
  }
};

// A picked file or folder from SDL's dialogs (their answers come through a
// callback, on another thread on some systems).
struct Pick {
  std::mutex m;
  int what = 0;  // the button that asked
  std::string path;
  bool answered = false, cancelled = false;
  static void SDLCALL done(void* user, const char* const* list, int) {
    auto* p = static_cast<Pick*>(user);
    std::lock_guard<std::mutex> g(p->m);
    p->answered = true;
    if (list && list[0]) p->path = list[0];
    else p->cancelled = true;
  }
};

class Launcher {
 public:
  explicit Launcher(const LauncherOptions& o) : o_(o) {
    o_.bins.resize(std::max(o_.bins.size(), sdlfe::family::known_games().size()));  // one a known game, by place
    sdlfe::stop_asking(false);  // an earlier one's quit set it
  }
  ~Launcher() {
    // A quit never waits on the network (lead 2026-11-23): the checks' curls stopped before their threads are
    // joined (games_check_, self_check_), else a home that hangs held the quit for its timeouts.
    sdlfe::stop_asking();
    if (catalog_th_.joinable()) catalog_th_.join();  // its curl stopped above: at once
    // A status still being asked on its thread (asks_collect): its program stopped by stop_asking in moments, not
    // left running past the launcher; never waited for longer than a second.
    for (int n = 0; n < 100 && std::any_of(std::begin(later_), std::end(later_), [](const auto& a) { return a && !a->done; }); ++n)
      SDL_Delay(10);
    games_check_.reset();
    self_check_.reset();
    bg_stage_.reset();  // its download stopped above (stop_asking) or by its own flag
    bg_game_.reset();   // the same; one waiting for its game to close stops waiting
    SDL_RemoveEventWatch(&Launcher::exposed, this);
    ui_.detach();
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
    for (std::thread& t : status_ask_)
      if (t.joinable()) t.join();
    for (std::thread& t : counts_th_)  // its curl stopped by stop_asking above: at once
      if (t.joinable()) t.join();
  }
  LauncherChoice run();
  // The games catalog while open (2026-11-27): where its fetches write, and whether this is a check run (hidden, a
  // shot; catalog::may_fetch).
  void set_catalog(const catalog::Here& h, bool check_run) { here_ = h, check_run_ = check_run; }

 private:
  void start_catalog_fetch(const char* why);
  // Counts (2.1.0, docs/launcher.md, Counts): a finished update reported once, on its own thread, when the
  // catalog in use names "counts" and send_update_counts is on. MW3_COUNTS_TO (checks): sent there instead.
  // Installs too (docs/launcher.md, Counts): `src` github|mirror|none, `via` launcher|hand. A check run (hidden, a
  // shot) sends only to MW3_COUNTS_TO, never to the catalog's address.
  void count_update(const std::string& kind, const std::string& game, const std::string& from, const std::string& to, const std::string& src,
                    const std::string& via = "launcher");
  std::vector<std::thread> counts_th_;
  // The game work under way (install_game_now, install_file_go): "update", "install" (a DOWNLOAD), "file" (INSTALL FROM
  // A FILE), "" nothing counted (a --update the game counts itself); from and to which tag.
  std::string count_kind_, count_from_, count_to_;
  struct SelfCount {
    std::string kind = "self", from, to, src = "github", via = "launcher";
  };
  std::vector<SelfCount> self_count_;  // the launcher's own install or update, until the catalog is known
  // BT-100 (docs/launcher.md, The report): the start's report, sent once the catalog in use names its address (or
  // the start's fetch ends without one); a game's report at each PLAY.
  bool report_start_pending_ = true;
  void report_start_try(bool final);
  void report_play(int i);
  std::string report_base(const char* what);
  std::string report_version(int i) const;
  void send_report(const std::string& url, const std::string& subject);
  void self_count_try(bool final);       // sent once the catalog in use names counts; dropped at `final` when it never does
  job::Part game_part(int i, const char* words) const;
  void add_original_parts(int i, std::vector<job::Part>* parts) const;
  void start_job(const std::string& name, std::vector<job::Part> parts);
  void job_drop(int i, const std::string& why);
  void job_tick();
  void take_catalog();
  const char* catalog_waits_for() const;
  void find_install();
  void find_install_older();  // the older programs' path (b2): below
  void find_mw1(bool start = false);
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
  bool mw1_served() const { return kit_known_[2] && kit_status_[2].setup >= rekit::kServedSetup; }  // b5: its own setup
  std::vector<std::string> with_args(int i);  // --with <id>=<where> for each game game i needs (b5)
  void mw1_too_old();                         // an older Remake without its MechWarrior (1989): its update offered
  void older_game(int i, int play = 0);       // b6: MechWarrior 3 or Pirate's Moon without a served setup: the same
  // The mouse is followed as the list scrolls under it (after a wheel or a drag, until the next screen).
  bool follow_ = false, ui_stale_ = true;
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
  void watch_game();
  Uint64 display_frame() const;
  void layout();
  UiModel model();
  std::string original_line();  // a card fetching its game files: the stage it is at
  void draw();
  void sync_ui();
  void save_frame(const std::string& path);
  void mouse_steps();
  static bool SDLCALL exposed(void* user, SDL_Event* e) {
    auto* l = static_cast<Launcher*>(user);
    if (e->type == SDL_EVENT_QUIT && system_quits()) l->system_quits_ = true;  // only known as it is sent
    if (e->type == SDL_EVENT_WINDOW_EXPOSED && e->window.data1 == 1 && l->ren_ && l->win_ && SDL_GetWindowID(l->win_) == e->window.windowID)
      l->draw(), SDL_RenderPresent(l->ren_);
    return true;
  }
  int header_game() const;
  static constexpr int kNotesTop = 162;  // BEFORE YOU PLAY's first note
  struct NotesLayout {
    int size = 14, gap = 14;        // the notes' font and the space after each
    int width = 470;                // their lines' width
    int status_y = 296;             // the status line's first row
    int add_y = -1, ok_y = 384;     // ADD FROM MY DISC (-1: not there) and OK
    bool fits = true;               // above the frame's bottom at this size
  };
  NotesLayout notes_layout();
  void activate(int id);
  void ask_file(int what, const SDL_DialogFileFilter* filters, int n);
  void ask_folder(int what);
  void dropped(const std::string& path);
  void open_picker();
  void picked(int what, const std::string& path);
  void finish_work();
  void look_at(const std::string& path);
  void search();
  void use_install(const std::string& dir, const std::string& version, const std::string& summary);
  bool data_elsewhere();
  void ask_move(const std::string& to);
  void start_move();
  void moved(const own::Result& r);
  void play();
  int movies_to_convert() const;
  void convert_movies(std::function<void()> then);
  void show_vulkan();  // ours: what to install for Vulkan, TRY AGAIN and BACK
  void notes_refresh();
  void notes_refresh_older();
  std::string in_use() const;
  void add_disc(const std::string& source);
  // BT-196 (docs/launcher.md, Quitting while something installs): every way out but the computer's own. Asked while
  // work the player would lose goes on; it goes on behind the box, which closes by itself when that work ends.
  void ask_quit(const char* how);
  bool quit_loses_work() const;
  std::string quit_words();
  void close_quit_box(const char* why);
  bool quit_box_ = false;
  int quit_from_ = -1;  // the button picked before the box, picked again after it
  std::atomic<bool> system_quits_{false};
  void nav(int action);  // 1 next, -1 previous, 2 press, 3 back (keys and a pad)
  // BT-164: the arrows, the d-pad and the left stick move to the nearest button that way (0 up, 1 down, 2 left,
  // 3 right), as drawn, within 45 degrees of it; none there: nav's next or previous.
  void nav_dir(int dir, bool wrap = true);
  void pad_move(int dir, bool wrap);  // wrap false (a held pad's repeats): none that way, nothing
  int pad_dir_ = -1;             // the d-pad's or the stick's direction held (repeated), -1 none
  bool pad_stick_ = false;       // held by the stick
  Uint64 pad_next_ = 0;          // its next repeat (ms)
  static constexpr Uint64 kPadRepeatFirstMs = 400, kPadRepeatMs = 120;
  static constexpr int kStickOn = 16000, kStickOff = 8000;
  void pad_hold(int dir, bool stick);
  void pad_tick();
  void pad_event(const SDL_Event& e);
  SDL_JoystickID vjoy_ = 0;      // and LAUNCHER_VJOY's joystick, unknown to SDL
  SDL_JoystickID vpad_ = 0;      // checks (LAUNCHER_VPAD): a virtual pad pressed step by step
  size_t vpad_at_ = 0, vpad_logged_ = 0;
  int vpad_wait_ = 0;
  Uint64 vpad_until_ = 0;
  std::string vpad_held_;
  void vpad_steps();
  void work_keys(const SDL_Event& e);
  void open_pad(SDL_JoystickID id);

  LauncherOptions o_;
  SDL_Window* win_ = nullptr;
  SDL_Renderer* ren_ = nullptr;
  LauncherUi ui_;
  Text text_{&ui_, false};
  Text body_{&ui_, true};  // the panels' small lines (font_body.ttf)
  enum Screen { kMain, kSetupScreen, kConfirm, kWorking, kNotes, kDataScreen, kUpdateScreen, kCopies, kGamePage, kControls } screen_ = kMain;
  std::vector<Copy> copies_;  // kCopies' rows (find_copies)
  void find_copies();
  std::vector<std::string> notes_;  // the first start's (launcher_notes)
  std::vector<Button> buttons_;
  int hot_ = -1, focus_ = -1;
  std::array<int, 8> laid_{};  // what the last layout showed (layout): the same again keeps the focus
  int press_ = -1;             // the button (its id) under the mouse as it went down
  int frames_ = 0;                    // frames shown, and their draw and present times (the log)
  bool vsync_ = false;
  int quit_after_ = sdlfe::family::sdl_env("LAUNCHER_FRAMES") ? std::atoi(sdlfe::family::sdl_env("LAUNCHER_FRAMES")) : 0;
  double draw_ms_ = 0, present_ms_ = 0;
  Install install_;
  std::string pm_dir_;  // Pirate's Moon's folder, kept as pm_install= in mw3.cfg
  std::string pm_found_;  // the search's Pirate's Moon, not taken: offered when PIRATE'S MOON is chosen
  bool have_files() const { return files_pm_ ? !pm_dir_.empty() : install_.ok; }
  std::string files_dir() const { return files_pm_ ? pm_dir_ : install_.dir; }
  bool files_pm_ = false;  // GAME FILES' screens are Pirate's Moon's 
  bool pm_lacks_music_ = false, pm_lacks_sounds_ = false;  // pm_refresh
  std::shared_ptr<upgrades::update::Verdict> update_;  // the last CHECK FOR UPDATES' verdict
  std::vector<std::string> update_lines_;  // its release's notes wrapped to the screen (show_update)
  std::shared_ptr<std::string> update_file_;  // after UPDATE: the program to start next (empty: none)
  std::shared_ptr<bool> update_github_;  // the update download came from GitHub (Downloaded::github; counts)
  static constexpr int kUpdateWidth = 500;
  void show_update();
  void read_update_notes();
  // Ours, games on demand (docs/launcher.md, Games on demand): each game's program beside this one (a package or
  // build that carries it), else the one the launcher installed under games_root_; each repo's answer on its card.
  void resolve_games();
  void start_games_check();
  // CHECK FOR UPDATES (2026-11-24): both start checks asked again, the home screen staying; their answers said, and
  // the button turned to UPDATE ALL (N) when any has one.
  void recheck();
  void recheck_done();
  bool rechecking_ = false, nav_late_ = false;
  // UPDATE ALL (2026-11-30, the owner: "if there are any updates available, even one, it says update. you click it, it
  // pops up the question"; docs/launcher.md, Update all): a box over the games lists each update, ticked (a running
  // game's not: it can't be), runs the ticked ones one after another as their own UPDATE would (counted the same), the
  // launcher last as it restarts, and says how each went. A failure doesn't stop the rest; after one the launcher waits
  // for UPDATE LAUNCHER, so the player sees it before the restart.
  struct UpdateRow {
    int game = -1;  // -1: the launcher
    std::string name, from, to;
    bool ticked = true, running = false;
    enum State { kAsk, kWaiting, kGoing, kDone, kSkipped, kFailed, kLeft } state = kAsk;
    std::string why;  // skipped or failed: why (a failure in the job's own words)
  };
  enum UpdateBox { kNoBox, kAskBox, kRunBox, kEndBox } upd_box_ = kNoBox;
  std::vector<UpdateRow> upd_rows_;
  int upd_at_ = -1;              // the row at work
  bool upd_bg_ = false;          // it waits for its game's background update
  int upd_focus_ = -1;           // the button focused after the next layout (a row just ticked)
  bool settings_open_ = false;   // the top bar's gear's panel (BT-152, Owen's layout B): the launcher's switches
  int settings_focus_ = -1;      // the button focused after the next layout (a row just flipped, the gear once shut)
  bool upd_launcher_go_ = false;  // UPDATE LAUNCHER pressed after a failure
  bool upd_open_after_check_ = false, upd_hooked_ = false;  // a shot's box; the checks' presses, once
  int update_count() const;  // UPDATE ALL (N)'s N: the games with an update, and the launcher
  void open_update_box();
  void update_all_go();
  void update_next();
  void update_row_done(bool ok, bool cancelled, const std::string& why);
  void update_bg_row();
  void update_hooks();  // the checks' presses (MW3_LAUNCHER_UPDATE_*)
  void after_game_work(const own::Result& r);  // a game's install or update ended: the box's next, or the queue's
  std::string update_words(const UpdateRow& r) const;
  const char* update_kind(const UpdateRow& r) const;
  // Offline (2026-11-27): every game's repo asked and none answered (a check run's unasked ones never count;
  // MW3_LAUNCHER_OFFLINE in checks). Only the installed games are listed; with none, the status says what to do.
  bool offline_ = false;
  std::string empty_words_;  // the list's place, when it has no panel
  void offline_words();
  upgrades::update::Verdict::Kind self_kind_ = upgrades::update::Verdict::kFailed;  // the last answer about the launcher
  std::string self_words_ = "Could not check for updates";
  std::vector<int> game_updates() const;  // the games whose UPDATE is there
  std::vector<int> update_queue_;         // INSTALL ALL: a DOWNLOAD's needs still to go, then the game
  void next_update();
  // A DOWNLOAD whose game needs others not installed (2.0.1, docs/launcher.md, A game's needs): asked once (confirm
  // 9), then each need installed as its own DOWNLOAD would be, then the game, on the queue above in one job.
  std::string need_where(int n) const;  // the game files of a needed game in use ("" none known): --with's
  bool ask_needs(int i, bool play = false);  // false: nothing missing; `play`: a card's GET <GAME>, i itself kept
  bool needs_asking(int i);             // a game i needs is not installed and its check has not answered
  std::vector<job::Part> needs_parts(int i) const;  // the job's parts: each need, its original files unless found, then i
  void needs_go();
  int needs_game_ = -1;
  std::vector<int> needs_missing_;  // the games it needs that are not installed, in the catalog's order
  uint64_t needs_bytes_ = 0;        // up to this much downloaded: the packages, and original files not found yet
  void take_games_check();
  void install_game(int i);
  void install_game_now(int i);
  void ask_place(int i);
  std::string files_out();   // where "Use these game files?" puts them: files_into_/install, else the user folder's
  void files_confirm_text();
  void install_file_go();
  void game_installed(const sdlfe::games::Done& d);
  bool get_original(int i);  // after its DOWNLOAD: its original files from its catalog entry, when it lacks them
  void got_original(const own::Result& r);
  // 2026-11-28 (a player's Remake never got its MechWarrior (1989)): a game whose status says its original files are
  // missing gets them from its catalog's source without a press, once for each state (docs/launcher.md, Original files
  // on their own). A failure is kept until the player acts or the next start; never tried again in a loop.
  bool auto_original();
  bool original_tried_[upgrades::update::kMaxGames] = {};
  std::string original_failed_[upgrades::update::kMaxGames];
  bool original_auto_ = false;  // the kOriginal work is shown on its card (no DOWNLOAD screen around it)
  int original_panel_ = -1;     // that card's place in panels_ (its progress line, model())
  bool can_fetch_original(int i) const;  // its catalog lists a source for the version it is
  void original_state_changed(int i);   // a link, an update, an install: tried again
  // What keeps game i from playing (2026-11-28; before, a grayed PLAY that said nothing): the first thing missing as its button
  // (needed games in the catalog's order, then its own files), and all of them for the tip; id 0 when nothing.
  struct Blocked {
    int id = 0;
    std::string label, tip;
  };
  Blocked blocked(int i);
  int setup_game() const;
  std::string card_logged_[upgrades::update::kMaxGames];  // each card's button as last logged (the checks read it)
  bool press_done_ = false;                               // MW3_LAUNCHER_PRESS's press made (checks)
  size_t press_then_ = 0;                                 // MW3_LAUNCHER_PRESS_THEN's names pressed so far (checks)
  bool needs_play_ = false;  // the needs question came from a card's GET <GAME>: the card's own game stays as it is
  int needs_wait_ = -1;      // a press whose needs' checks are still asking: asked again once they answer
  bool needs_wait_play_ = false;
  std::string game_words(int i) const;  // a card's line for a game not installed
  std::string& game_bin(int i) {
    return i < static_cast<int>(o_.bins.size()) ? o_.bins[i] : more_bin_[i];
  }
  std::string more_bin_[upgrades::update::kMaxGames];  // a fetched catalog's new games (b7): their own copies or linked
  // The games on the setup kit's contract (re-setup-kit, rekit/status.h): MW1 Rebuild and Inception's two. Their
  // --status read at the start and after each run or install; PLAY starts them plain (their own setup opens when
  // their game files are missing).
  static bool kit_game(int i) { return i >= 3; }  // a fetched catalog's new games too: the kit's contract only
  // Removed from the catalog and not on this computer: its repo is not asked, its panel not shown (b7).
  bool removed_away(int i) {
    return upgrades::update::catalog_game(upgrades::update::game_at(i)).state == upgrades::update::CatalogGame::kRemoved && game_bin(i).empty();
  }
  void kit_refresh(int i);
  void run_kit(int i, bool set_up = false);
  void kit_unreadable(int i);
  // The setup of one that serves it (rekit/sdl/setup_serve.h), on the find screens as MW3's: its words, its search, its
  // look at a pick, its install; the recipe is the game's (2026-11-24).
  bool kit_set_up(int i) const;  // its game files are ready, and its setup has been through
  bool kit_serves(int i) const {  // MechWarrior 1 Remake's too (b5)
    return (kit_game(i) || i == 2) && kit_known_[i] && kit_status_[i].setup >= rekit::kServedSetup;
  }
  void open_kit_files(int i, bool play);
  void kit_look(const std::string& pick);  // "" its own search first
  void kit_looked(const own::Result& r);
  void kit_install();
  void kit_ready(const std::string& summary);
  int kit_files_ = -1;      // the game the find screens are for, else MW3's or Pirate's Moon's
  bool kit_play_ = false;   // PLAY asked for them: the game starts once they are in
  rekit::SetupMessage kit_ask_;                     // its words
  std::shared_ptr<rekit::SetupMessage> kit_found_;  // the last look's or install's answer
  rekit::Status kit_status_[upgrades::update::kMaxGames];
  bool kit_known_[upgrades::update::kMaxGames] = {};
  // Each game's --status (b2, docs/launcher-split.md): MechWarrior 3's and Pirate's Moon's too, for their panels.
  // At the start all are asked at once (starting_: each on its own thread, collected before the first frame); after,
  // when a panel's lines are made, once a frame at most (status_fresh_, cleared at each frame).
  bool starting_ = false, status_fresh_[upgrades::update::kMaxGames] = {};
  std::thread status_ask_[upgrades::update::kMaxGames];
  rekit::Status status_said_[upgrades::update::kMaxGames];
  bool status_ok_[upgrades::update::kMaxGames] = {};
  std::string status_why_[upgrades::update::kMaxGames];  // the start's asks: why one gave no status
  std::vector<std::string> status_args(int i);
  void status_collect();
  // A panel's lines ask again, but not while it is being asked, nor after it gave none: a program that hangs would
  // hold every frame (mech1-remake-re #2). An event (a run's end, an install, PLAY) asks it again.
  void status_refresh(int i) {
    if (!status_fresh_[i] && !checking(i) && kit_why_[i].empty()) kit_refresh(i);
  }
  // A status unknown is never an older program (mech1-remake-re #2, 2026-11-26): it is asked again on its own thread,
  // "Checking ..." meanwhile (the Remake's at the start too), and what was pressed is pressed again once it answers;
  // one that still gives none is said, its reason in the log. Nothing waits on such an ask, a quit neither: its answer
  // is its own (later_), taken each frame (asks_collect); the program is stopped as the launcher closes.
  struct LaterAsk {
    std::atomic<bool> done{false};
    std::string bin, why;
    rekit::Status said;
    bool ok = false;
  };
  std::shared_ptr<LaterAsk> later_[upgrades::update::kMaxGames];
  std::string kit_why_[upgrades::update::kMaxGames];  // why its last ask gave no status ("" when it gave one)
  int play_after_[upgrades::update::kMaxGames] = {};  // the button pressed while it was asked (0: none)
  bool said_after_[upgrades::update::kMaxGames] = {};  // a press asked: no answer is said
  bool checking(int i) const { return later_[i] != nullptr; }
  bool any_checking() const {
    for (const auto& a : later_)
      if (a) return true;
    return false;
  }
  bool may_ask(int i);
  bool ask_later(int i, int play = 0, bool said = false);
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
  bool files_served() const { return status_for(files_pm_ ? 1 : 0); }
  // --copies, --add and --first-run came with the status's play (re-setup-kit 78e1a76): a game whose status lacks it
  // (mech3-re 1.4.0 to 1.5.2, pm-v1.2.9 and 1.2.10) would open its setup screen on them, so it is never asked.
  bool extras_served() const { return files_served() && kit_status_[files_pm_ ? 1 : 0].play >= rekit::kPlayOptions; }
  std::vector<std::string> served_args(std::vector<std::string> ask, int game = -1);
  void served_work(int kind, const std::string& title, std::vector<std::string> ask, int game = -1);
  bool movies_pending();  // b4: the movies to convert before the game (its status's pending step, or our count)
  std::shared_ptr<rekit::SetupMessage> served_said_;  // the served ask's answer (look: words, in place, path)
  bool served_work_ = false;                          // the work running is a served ask
  int served_game_ = 0;                               // whose (0 MechWarrior 3, 1 Pirate's Moon)
  void found_plate(const std::string& path, const std::string& words);
  void find_copies_served();
  bool games_on_ = false;  // mw3launcher (not mw3's or mw3pm's own find screen)
  std::string games_root_;
  // Ours (2026-11-22): each game's own folder, picked: its program and its game files there, the user folder
  // keeping pilots, saves, settings and mods. mw3.cfg's games_<key>=; empty: the games folder (program) and the
  // user folder (game files), as before.
  std::string games_place_[upgrades::update::kMaxGames];
  // Where a page's files DOWNLOAD put game i's original files (BT-117, mw3.cfg files_<key>=): the kit's --folder L, its
  // install/ in it; "" the game's own folder.
  std::string files_place_[upgrades::update::kMaxGames];
  // The game's folder L in the family folder (2026-11-28, sdl_games::family_place): where a new copy goes; `why` its
  // fallback (shown on INSTALL TO). An older launcher's copy in games_root_/<key> is used and updated there only while
  // L can't take it, and moved into L at its next UPDATE.
  std::string family_[upgrades::update::kMaxGames], family_why_[upgrades::update::kMaxGames];
  // Where the launcher's copy of game i is: its picked folder, else L when the copy is there, else the games folder
  // when an older launcher's is, else L.
  std::string game_root(int i) const {
    const upgrades::update::Game g = upgrades::update::game_at(i);
    if (!games_place_[i].empty()) return games_place_[i];
    if (family_[i].empty() || sdlfe::games::installed(family_[i], g, nullptr, nullptr)) return family_[i].empty() ? games_root_ : family_[i];
    return sdlfe::games::installed(games_root_, g, nullptr, nullptr) ? games_root_ : family_[i];
  }
  std::string new_place(int i) const { return games_place_[i].empty() ? family_[i] : games_place_[i]; }  // where an install goes
  void finish_move(int i, const sdlfe::games::Moved& m);
  sdlfe::games::Repoint repoint(int i);
  int place_game_ = -1;   // the card whose INSTALL asked where (confirm 7)
  bool place_file_ = false;  // confirm 7 asks where a release's file goes (BT-117: the rebuild row's LOCATE)
  bool place_files_ = false;  // confirm 7 asks where a game's original files go (BT-117: a files row's DOWNLOAD)
  int locate_game_ = -1;     // the page whose LOCATE picked a release's file (BT-117); its folder asked once checked
  std::string place_;     // that INSTALL's folder: the game's, the picked one, or "" for the games folder
  std::string files_into_;  // "Use these game files?"'s folder (CHANGE FOLDER); "" the user folder
  std::string files_words_, confirm_into_;  // what was found, and where it goes (drawn fitted to one line)
  bool beside_[upgrades::update::kMaxGames] = {}, has_installed_[upgrades::update::kMaxGames] = {};
  upgrades::update::InstalledGame installed_[upgrades::update::kMaxGames];
  // Which copy PLAY starts (2026-11-24): the package's own beside this program, the launcher's (games folder or the
  // player's picked folder), or one installed without the launcher and linked (mw3.cfg link_<key>=, found at the
  // start or picked on the game's page; unlinked_<key>= keeps one the player unlinked from being linked again).
  enum Source { kNoCopy, kBeside, kOwnCopy, kLinked } source_[upgrades::update::kMaxGames] = {};
  std::string linked_[upgrades::update::kMaxGames], linked_tag_[upgrades::update::kMaxGames];
  std::string tag_of(int i) const { return source_[i] == kOwnCopy ? installed_[i].tag : source_[i] == kLinked ? linked_tag_[i] : std::string(); }
  // Game i's RE_UPDATE_AVAILABLE (2026-11-29): the newer release this run's check found for the copy it installed
  // (the card's UPDATE), its full tag. "" for one up to date, one whose check failed or was not made, one beside this
  // launcher (not its to update), and one with no release tag (a build of its own).
  // The same, logged as it is given to the game's start.
  std::string say_update(int i) const {
    const std::string tag = update_available(i);
    if (!tag.empty()) std::printf("mw3: launcher: %s=%s for its start\n", sdlfe::kUpdateAvailableEnv, tag.c_str());
    return tag;
  }
  std::string update_available(int i) const {
    if (!games_on_ || beside_[i] || tag_of(i).empty()) return {};
    if (checks_[i].kind != upgrades::update::GameCheck::kNewer || checks_[i].release.tag.empty()) return {};
    return checks_[i].release.tag;
  }
  std::string record_folder(int i);  // where game i's program records itself (sdl_games.h kProgramRecord); "" not known
  void find_link(int i);
  void link_picked(const std::string& path);
  void unlink_game();
  void uninstall_go(bool files);
  int page_game_ = -1;           // kGamePage's game
  bool uninstall_files_ = false;  // the running UNINSTALL takes the game files too
  bool page_confirm_ = false;    // its UNINSTALL asked: the confirm in its place
  rekit::InstallFiles own_rest_;  // what in its game files is not the game's, for that question
  bool remove_linked_ = false;   // ... of the linked copy, not the launcher's
  bool asked_update_ = false;    // the running UPDATE is the game's own (--update, G3): a linked copy updated in place
  sdlfe::games::Removal removal_[upgrades::update::kMaxGames];  // how the linked copy would go (open_game_page)
  std::vector<UiPanel> rows_;    // the page's rows
  // WHAT'S NEW (2.2.0, docs/launcher.md, A game's page): the page's tab; each game's notes (its check's, else the
  // cache's, <write dir>/whats-new/<key>.json); the version each page last knew installed (whats-new/seen.txt), for
  // the one landing on the tab after an update.
  bool page_notes_ = false, notes_read_ = false, seen_read_ = false;
  std::vector<upgrades::update::Notes> game_notes_[upgrades::update::kMaxGames];
  std::map<std::string, std::string> seen_;
  std::string notes_dir() const { return (fs::path(o_.write_dir) / "whats-new").string(); }
  void read_notes_caches();
  void keep_notes(int i, const std::vector<upgrades::update::Notes>& n, bool merge = false);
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
  bool notes_asked_[upgrades::update::kMaxGames] = {};
  void start_notes_ask(int i);
  void take_notes_ask();
  std::string& seen(const std::string& key);
  void write_seen();
  std::vector<UiLine> page_notes_lines(int i);
  // A key's or the d-pad's scroll of WHAT'S NEW in lines (a page 8, Home and End all the way); 0 none.
  bool notes_shown() const { return screen_ == kGamePage && page_notes_ && !page_confirm_; }
  float notes_scroll(const SDL_Event& e) const {
    if (!notes_shown() || e.type != SDL_EVENT_KEY_DOWN) return 0;
    switch (e.key.key) {
      case SDLK_UP: return -1;
      case SDLK_DOWN: return 1;
      case SDLK_PAGEUP: return -8;
      case SDLK_PAGEDOWN: return 8;
      case SDLK_HOME: return -1e4f;
      case SDLK_END: return 1e4f;
      default: return 0;
    }
  }
  int files_page_ = -1;          // the game page whose GAME FILES opened the find screen: its BACK
  bool can_open_files(int i) const;
  void open_files(int i);
  // A page's GAME FILES (BT-112): one row per set of game files it needs, its own and each of its needs'; `need_missing`
  // a needed game's files not there (its DOWNLOAD waits for them).
  std::vector<UiPanel> file_rows(int i, bool* need_missing, int* first_missing);
  std::vector<UiPanel> files_;  // the page's
  int page_first_missing_ = 0;  // its first missing row's button (the banner's SET UP focuses it)
  bool back_to_files_page();    // a find screen done: the page that opened it (BT-112)
  // Where a game's files were downloaded from (BT-112): <write dir>/files-from/<key>.txt, "<source>\t<folder>", kept
  // while that folder is the one in use.
  void save_files_from(const std::string& key, const std::string& from, const std::string& where);
  std::string files_from(const std::string& key, const std::string& where) const;
  void open_game_page(int i);
  // CONTROLLERS (BT-164, rekit/controls.h, docs/controls.md): a kit game's controller setup on the launcher's screens,
  // its recipe asked of the game (--controls), saved in the game's own file as the in-game page saves it.
  struct CtlPad {
    SDL_JoystickID id = 0;
    SDL_Gamepad* gp = nullptr;   // a pad SDL knows
    SDL_Joystick* js = nullptr;  // one it doesn't: the generic pass first
    std::string guid, name;
  };
  rekit::Controls ctl_;
  rekit::Toml ctl_toml_;
  std::string ctl_file_;
  int ctl_game_ = -1;
  std::vector<CtlPad> ctl_pads_;
  std::unique_ptr<rekit::Capture> ctl_cap_;
  rekit::sdl::InputReader ctl_rd_;
  int ctl_dev_ = -1;  // being set up: 0 the keyboard, n the nth controller
  bool ctl_generic_ = false;
  std::string ctl_said_, ctl_asked_;
  bool ctl_said_bad_ = false;
  bool ctl_offered(int i);
  bool cfg_offered(int i);
  void configure_game(int i);
  void open_controls(int i);
  void ctl_find_pads();
  void ctl_start(int dev);
  void ctl_cancel(const char* why);
  void ctl_layout(int id);
  bool ctl_event(const SDL_Event& e);
  void ctl_step_done();
  void ctl_tick();
  void resolve_game(int i, bool refresh);
  bool gone(int i);
  void clear_old_files(const std::string& own, const char* what);
  std::string own_files(int i);  // the game files UNINSTALL may remove with the program (see its definition)
  upgrades::update::GameCheck checks_[upgrades::update::kMaxGames];
  struct GamesCheck {
    std::thread th;
    std::atomic<bool> done{false};
    upgrades::update::GameCheck result[upgrades::update::kMaxGames];
    ~GamesCheck() {
      if (th.joinable()) th.join();
    }
  };
  std::unique_ptr<GamesCheck> games_check_;
  // The catalog fetched while open (2026-11-27, docs/launcher.md, A catalog fetched while open): one fetch at a time on
  // its thread; what it cached put in use at the next idle moment (catalog_waits_for), never one start later.
  catalog::Here here_;
  bool check_run_ = false;
  std::thread catalog_th_;
  std::atomic<bool> catalog_done_{false}, catalog_new_{false};
  bool catalog_asking_ = false, catalog_pending_ = false;
  bool catalog_start_wait_ = false;  // the start's fetch is not yet in use: no original files from a cached, older catalog (BT-63)
  bool game_install_pressed_ = false;
  // One bar for a press (2026-11-27, docs/launcher.md, One bar for a press): DOWNLOAD (the game, its original files,
  // their setup), UPDATE, UPDATE ALL, the launcher's own update; its parts' bytes one total.
  std::unique_ptr<job::Job> job_;
  std::string job_said_;     // its last logged part line
  Uint64 job_logged_ms_ = 0;
  bool job_cancel_pressed_ = false;  // MW3_LAUNCHER_CANCEL_AT's press (checks)  // MW3_LAUNCHER_GAME_INSTALL's press made (checks): once, not again at a later games check
  std::string catalog_waiting_;  // what the newer one waits for, said once
  Uint64 catalog_next_ms_ = 0;   // the next fetch every few hours (MW3_CATALOG_EVERY_S, checks; 4 h)
  // The launcher's own update, asked at every start (2026-11-23): check_for_updates on a thread, both homes,
  // never a prompt; a newer one turns the bottom left's CHECK FOR UPDATES into UPDATE AVAILABLE <v>, pulsing
  // (2026-11-29; header pill before), which opens the UPDATE screen (kSelfUpdate). Nothing downloads until the
  // player presses UPDATE there.
  struct SelfCheck {
    std::thread th;
    std::atomic<bool> done{false};
    upgrades::update::Verdict verdict;
    ~SelfCheck() {
      if (th.joinable()) th.join();
    }
  };
  std::unique_ptr<SelfCheck> self_check_;
  // BT-136: a newer launcher downloaded and staged in the background (stage_update), put in place at the next start.
  struct BgStage {
    std::thread th;
    std::atomic<bool> done{false}, stop{false};
    ~BgStage() {
      stop = true;
      if (th.joinable()) th.join();
    }
  };
  std::unique_ptr<BgStage> bg_stage_;
  // BT-136: one game's update downloaded in the background while PLAY stays live, put in place once the game isn't
  // running (busy: its launcher-started run, set each frame; any copy of its program, scanned by the worker).
  struct BgGame {
    std::thread th;
    std::atomic<bool> done{false}, stop{false}, busy{false};
    std::atomic<bool> held{false};  // downloaded; waits for the game to be closed
    int game = -1;
    bool asks = false;
    bool gone = false;  // the game went while it downloaded: never put in again (BT-174)
    std::string from, to;
    sdlfe::games::Done result;
    // Ended by the work that takes the game's folder (its thread): a download stops; an update the game is putting in
    // itself (Windows: its helper goes on without us) is waited for, else it would come after. False: canceled.
    std::atomic<bool> see_out{false};
    bool end(const own::ProgressFn& f) {
      bool go_on = true;
      for (; !done; SDL_Delay(20))
        if (!f(own::Progress{"Stopping its update", 0.1, ""})) see_out = go_on = false;
      return go_on;
    }
    ~BgGame() {
      stop = true;
      if (th.joinable()) th.join();
    }
  };
  std::unique_ptr<BgGame> bg_game_;
  bool auto_tried_[upgrades::update::kMaxGames] = {};
  void auto_update_games();
  // The background update of game i (-1: any) told to stop, for work that changes the game's folder: that work's
  // thread ends it before it touches the folder. Null when there is none (BT-174).
  std::shared_ptr<BgGame> stop_bg_game(int i) {
    if (!bg_game_ || (i >= 0 && bg_game_->game != i)) return nullptr;
    bg_game_->see_out = true, bg_game_->stop = true, auto_tried_[bg_game_->game] = false;
    std::printf("mw3: launcher: games: %s: its background update stopped\n", upgrades::update::game_info(upgrades::update::game_at(bg_game_->game)).key);
    return std::shared_ptr<BgGame>(std::move(bg_game_));
  }
  void take_bg_game();
  void start_bg_stage(const upgrades::update::Verdict& v);
  std::shared_ptr<upgrades::update::Verdict> self_update_;  // the start's verdict when it is kNewer, else null
  void start_self_check();
  void take_self_check();
  void self_verdict(const upgrades::update::Verdict& v);
  void nav_steps();
  void nav_steps(const char* steps);
  std::shared_ptr<sdlfe::games::Done> game_done_;
  std::shared_ptr<sdlfe::games::FileCheck> file_check_;
  std::string install_file_;
  bool install_file_asked_ = false;  // MW3_LAUNCHER_INSTALL_FILE (checks): pressed once  // the game started runs from this AppImage's mount (start_game)
  std::string pm_data_;                  // ... its data's version ("1.0", "unknown", "incomplete")
  std::vector<std::string> mw3_check_notes_;  // start_check's for MW3, part of notes_ (notes_refresh)
  std::string mw3_program_, pm_program_, mw1_program_;  // each game's program's version (--version), once at the start
  bool entries_logged_ = false;
  // The games running, one a game (2026-11-26: the launcher stays open beside them, docs/launcher.md, While a game
  // runs). MechWarrior 3 and Pirate's Moon say their first frame through the ready file; a kit game is
  // counted up from its start.
  struct Run {
    SDL_Process* p = nullptr;
    std::string name, ready_file;
    Uint64 click = 0;
    bool ready = false;   // its first frame seen (a kit game: started)
    bool slow = false;    // no first frame within ready_wait_ms(): the status line says so
    bool mount = false;   // it runs from this AppImage's mount (start_game)
    bool kit = false;     // a kit game or MechWarrior 1 Remake: its status read again after it exits
    bool configure = false;  // its --setup --configure (CONFIGURE, BT-133): no game files offered when it fails
    std::string said;     // the game's own status line before its first frame
    double read_ms = -1e9;
    std::string out;      // a kit game's output (run_kit), its last lines read when it exits
    std::string log;      // MechWarrior 3's or Pirate's Moon's mw3.log, its last line read if it fails at its start
    std::filesystem::file_time_type since{};  // its start, by the files' clock: a log older than it is not this run's
  };
  Run runs_[upgrades::update::kMaxGames];
  bool running(int i) const { return i >= 0 && i < upgrades::update::kMaxGames && runs_[i].p; }
  bool any_running() const;
  bool any_starting() const;  // a game before its first frame: the launcher waits for it, as it always has
  bool update_after_[upgrades::update::kMaxGames] = {};  // an UPDATE pressed while its game ran: done when it exits
  // A game's own setup (mw3 or mw3pm started alone) is not the launcher: it goes once the game is up.
  bool own_setup() const { return o_.setup_only || o_.pm; }
  void track(int i, SDL_Process* p, const std::string& name, bool kit);
  void game_exited(int i, int code);
  void mount_wait(Run& r);
  void restore_window();
  bool mw1_logged_ = false;  // MW1: its entry's line said once
  bool mw1_remake_ = false;  // MechWarrior 1 Remake's mw1 beside ours
  // MechWarrior 1 Remake's program; its MechWarrior (1989) folder: its status's where (b5), an older one's mw1_game=
  std::string mw1_exe_, mw1_game_;
  bool quit_after_mw1_ = false;  // --launcher-mw1 (checks): ended once its pick, copy and game are done
  std::vector<UiPanel> panels_;     // the main screen's (layout)
  // The covers (2.5.0, BT-102): the game a cover picked (its key; "" none yet: the featured one), its panel in panels_,
  // each cover's game by its log name (MW3_LAUNCHER_PRESS picks a game whose buttons are not shown yet), the logged.
  std::string picked_, featured_logged_ = "-", picked_logged_;
  int sel_panel_ = -1;
  std::vector<std::pair<std::string, std::string>> cover_names_;
  std::string status_;
  bool status_good_ = true;
  Vulkan vulkan_ = Vulkan::kOk;  // ours (docs/linux.md, Vulkan): what the start found
  std::unique_ptr<Work> work_;
  Pick pick_;
  bool asking_ = false;
  Uint64 ask_at_ = 0;      // when the picker was asked for (its timing in the log)
  bool ask_shown_ = false;  // the panel took the window's focus
  // The ask waits a frame: the system's call blocks (a second on the Mac, 9 s
  // seen on a cold start), so the screen says so first (docs/launcher.md).
  bool ask_pending_ = false, ask_is_folder_ = false;
  bool ask_link_ = false;  // a game page's LINK: the picker starts where its copy likely is (launcher_pick_start.h)
  const SDL_DialogFileFilter* ask_filters_ = nullptr;
  int ask_filter_count_ = 0;
  std::string confirm_text_, pending_source_;
  std::string found_name_, found_sub_;  // confirm_go_ 1: the find's plate (its name; what it is)
  std::string move_to_, move_from_;  // the data folder's move (ask_move)
  std::vector<std::string> move_copied_;
  std::shared_ptr<std::vector<std::string>> move_copied_out_;
  int confirm_go_ = 0;
  std::string shot_words_;  // MW3_LAUNCHER_SHOT_WORDS (checks)
  int work_game_ = -1;  // the game a kGameInstall work installs (-1: from a file, not read yet)
  bool auto_go_ = false;  // MW3_LAUNCHER_PICK (checks): its look's INSTALL pressed too
  bool auto_ok_ = false;
  bool pick_other_ = sdlfe::family::sdl_env("LAUNCHER_PICK_OTHER") != nullptr;  // checks: the first find's plate clicked (other files)  // and the notes' OK after it
  bool auto_play_ = false;  // and then the game's button on the games screen (W13: an install no longer starts it)
  bool play_after_notes_ = false;  // the notes after an install: their OK starts the game
  bool pm_after_notes_ = false;    // ... Pirate's Moon (its notes, start_pm)
  bool from_files_ = false;        // the find screen opened by GAME FILES: a new pick goes back to the games
  std::function<void()> after_convert_;  // where the movies' conversion goes on to
  bool converted_ = false;               // tried once this start (a failure is not retried before the game)
  bool disc_music_ = false;        // ADD FROM MY DISC was to bring the music too
  int disc_back_ = 0;              // the screen ADD FROM MY DISC returns to (Screen)
  bool lacks_music_ = false, lacks_movies_ = false;
  LauncherChoice choice_;
  bool done_ = false;
};

namespace {
// mw3.cfg's KEY= value, a path as the file keeps it; "" when none.
bool is_appimage(const std::string& p) {
  std::string e = fs::path(p).extension().string();
  for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return e == ".appimage";
}
std::string cfg_path(const std::string& write_dir, const std::string& key) {
  std::ifstream f(fs::path(write_dir) / "mw3.cfg");
  std::string line;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind(key + "=", 0) == 0) return own::path_from_config(line.substr(key.size() + 1));
  }
  return {};
}
}  // namespace

// MechWarrior 3's copy from its status (b2): the one it reports ready, offered (not taken) when its note says its
// search found it; the summary as check_install's.
void Launcher::find_install() {
  status_refresh(0);
  if (!status_for(0)) return find_install_older();
  install_ = {};
  const rekit::Status& s = kit_status_[0];
  if (s.state != rekit::Status::kReady || s.where.empty()) {
    std::printf("mw3: launcher: no MechWarrior 3 install found\n");
    return;
  }
  const std::string v = s.data.empty() ? "unknown" : s.data;
  install_ = {true, s.where, v, own::found_words(v, s.where, false), s.note == "found by the search, not set up yet"};
  if (install_.elsewhere) std::printf("mw3: launcher: the game files at %s: offered to copy them in\n", s.where.c_str());
  std::printf("mw3: launcher: %s\n", install_.summary.c_str());
}

// The older programs' path (b2, docs/launcher-split.md): mw3 without "setup": 1, or the game's own find screen.
// b6, the launcher alone: an older MechWarrior 3 (no "setup": 1) is not checked here. Its own status's copy when it
// says one is ready, else mw3.cfg's install=; its panel offers its UPDATE (older_game).
void Launcher::find_install_older() {
  install_ = {};
  std::error_code ec;
  const rekit::Status& s = kit_status_[0];
  std::string dir = kit_known_[0] && s.state == rekit::Status::kReady ? s.where : std::string();
  if (dir.empty() && !o_.cfg_install.empty() && fs::is_directory(o_.cfg_install, ec)) dir = o_.cfg_install;
  if (dir.empty()) {
    std::printf("mw3: launcher: no MechWarrior 3 install found\n");
    return;
  }
  install_ = {true, dir, s.data, own::found_words(s.data, dir, false), false};
  std::printf("mw3: launcher: MechWarrior 3 at %s (an older program: not checked)\n", dir.c_str());
}

namespace {

#ifndef REKIT_LAUNCHER_VERSION
#define REKIT_LAUNCHER_VERSION ""
#endif

// The label on a game's line (2026-11-10: shown, never blocking): "official" when its data is a release's
// (MW3 1.0 or 1.2, or 1.0 with the patch's files; PM 1.0), its program a release build (its tag a bare vX.Y.Z,
// PM's pm-vX.Y.Z); else "modified (...)" naming which. Mods are a feature, not a change to the game: they are a
// note of their own (versions_words; lead, 2026-11-10). Data nobody read (an older program's copy, b6: "") is not
// judged; "unknown" (read, and no release's) is.
std::string official_words(const std::string& data, const std::string& program, bool pm) {
  const bool data_ok = data.empty() || (pm ? data == "1.0" : data == "1.0" || data == "1.2" || data == "1.0 with 1.2 files");
  const auto release = [](const std::string& v) {  // digits and dots only after the prefix: no -N-gHASH, no -dirty
    if (v.empty() || v.find_first_not_of("0123456789.") != std::string::npos || v.front() == '.' || v.back() == '.') return false;
    return std::count(v.begin(), v.end(), '.') == 2;
  };
  const std::string prefix = pm ? "pm-v" : "v";
  const bool program_ok = program.rfind(prefix, 0) == 0 && release(program.substr(prefix.size()));
  std::vector<std::string> what;
  if (!data_ok) what.push_back("data");
  if (!program_ok) what.push_back("program");
  if (what.empty()) return "official";
  std::string s = "modified (";
  for (size_t i = 0; i < what.size(); ++i) s += (i ? ", " : "") + what[i];
  return s + ")";
}

// The package's version on the main screen's footer (lead, 2026-11-10): the launcher's own tag, the package's
// (mw3 and the launcher come from main's tag, mw3pm from pm's), without its "v": "MechWarrior 3 Rebuild 1.1.0".
std::string package_words() {
  std::string v = REKIT_LAUNCHER_VERSION;
  if (v.size() > 1 && v[0] == 'v' && v[1] >= '0' && v[1] <= '9') v.erase(0, 1);
  return v.empty() ? sdlfe::family::get().launcher : sdlfe::family::get().launcher + " " + v;  // 2026-11-22 (was "MechWarrior 3 Rebuild")
}

// A game's line's versions: its data's, then its program's ("data 1.2, program v1.1.0, "); a program
// that did not say is left out. No word of mods: a game started here is the original, and mods are
// played from its own MODS screen, each campaign with its own (docs/mods-campaigns-plan.md).
std::string versions_words(const std::string& data, const std::string& program) {
  std::string s = data.empty() ? std::string() : data == "unknown" ? "data unknown (a mod?), " : "data " + data + ", ";
  if (!program.empty()) s += "program " + program + ", ";
  return s;
}

using sdlfe::games::program_version;

}  // namespace

// Ours, games on demand (2026-11-22; docs/launcher.md, Games on demand): a game's program beside this one
// is the package's own and is used as before; else the one the launcher installed in its games folder. The
// launcher's own find screen inside mw3 and mw3pm has none of this.

void Launcher::resolve_games() {
  games_on_ = !o_.setup_only && !o_.pm;
  for (int i = 0; i < upgrades::update::game_count() && !o_.write_dir.empty(); ++i)  // a game's own setup too: its folder as the launcher's INSTALL picked it
    games_place_[i] = cfg_path(o_.write_dir, std::string("games_") + upgrades::update::game_info(upgrades::update::game_at(i)).key),
    files_place_[i] = cfg_path(o_.write_dir, std::string("files_") + upgrades::update::game_info(upgrades::update::game_at(i)).key);
  if (!games_on_) {
    for (int i = 0; i < upgrades::update::game_count(); ++i) kit_refresh(i);
    return;
  }
  games_root_ = sdlfe::games::root_moved(sdlfe::games::root(o_.hidden), (fs::path(o_.write_dir) / "mw3.cfg").string());
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    family_[i] = sdlfe::games::family_place(upgrades::update::game_at(i), o_.hidden, &family_why_[i]);
  if (!family_[0].empty())
    std::printf("mw3: launcher: games: the family folder: %s%s\n", fs::path(family_[0]).parent_path().string().c_str(),
                family_why_[0].empty() ? "" : (" (" + family_why_[0] + ")").c_str());
  for (const std::string& wd : {o_.write_dir, pm_wd()}) rekit::finish_install_removals(wd, sdlfe::games::kInstallMark);  // one a stop left
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    beside_[i] = !game_bin(i).empty();
    resolve_game(i, false);
  }
}

// Which copy of game i PLAY starts, decided again (at the start, and after a link, an unlink or an uninstall:
// `refresh` then reads its version, files and status again, and its card's DOWNLOAD/UPDATE answer).
void Launcher::resolve_game(int i, bool refresh) {
  const upgrades::update::Game g = upgrades::update::game_at(i);
  if (refresh) original_state_changed(i);  // installed, updated, linked: its original files looked at again (auto_original)
  std::string prog;
  if (!refresh) sdlfe::games::mend(new_place(i), g);  // a swap a stop left part way (2026-11-28)
  if (!refresh && games_root_ != new_place(i)) sdlfe::games::mend(games_root_, g);  // an older launcher's <key> there (BT-174)
  has_installed_[i] = sdlfe::games::installed(game_root(i), g, &installed_[i], &prog);
  // A move into L a stop left half done (2026-11-28): the copy in L, an older launcher's copy still beside it.
  if (const std::string at = has_installed_[i] ? sdlfe::games::copy_dir(game_root(i), g) : std::string(); !at.empty() && at == new_place(i)) {
    const std::string in_l = (fs::path(at) / upgrades::update::game_info(g).key).string();
    const std::string older = sdlfe::games::installed(in_l, g, nullptr, nullptr) ? in_l
                              : games_place_[i].empty() && sdlfe::games::copy_dir(games_root_, g) != games_root_ ? sdlfe::games::copy_dir(games_root_, g)
                                                                                                       : std::string();
    if (!older.empty()) finish_move(i, sdlfe::games::finish_move(at, g, older, repoint(i)));
  }
  if (!beside_[i]) find_link(i);
  // The launcher's copy or the linked one, whichever is newer (the launcher's on a tie): an UPDATE of a linked
  // copy goes into the launcher's folder and so takes over from it.
  const bool own = has_installed_[i] && (linked_[i].empty() || upgrades::update::compare_game(installed_[i].tag, linked_tag_[i]) >= 0);
  source_[i] = beside_[i] ? kBeside : own ? kOwnCopy : !linked_[i].empty() ? kLinked : kNoCopy;
  if (source_[i] != kBeside) game_bin(i) = source_[i] == kOwnCopy ? prog : source_[i] == kLinked ? linked_[i] : std::string();
  std::printf("mw3: launcher: games: %s: %s\n", upgrades::update::game_info(g).key,
              source_[i] == kBeside    ? "beside this program"
              : source_[i] == kOwnCopy ? ("installed " + installed_[i].tag + " (" + installed_[i].from + ") at " + prog).c_str()
              : source_[i] == kLinked  ? ("linked " + linked_tag_[i] + " at " + linked_[i]).c_str()
                                       : "not installed");
  kit_refresh(i);
  if (!refresh) return;
  const std::string bin = game_bin(i);
  if (i == 0) mw3_program_ = program_tag(0), find_install();
  if (i == 1) pm_program_ = program_tag(1), find_pm(), pm_refresh();
  if (i == 2) find_mw1(), mw1_program_ = mw1_remake_ ? program_tag(2) : std::string();
  using GC = upgrades::update::GameCheck;
  GC& c = checks_[i];
  if ((c.kind == GC::kNewer || c.kind == GC::kUpToDate) && !c.release.tag.empty())
    c.kind = tag_of(i).empty() || upgrades::update::compare_game(c.release.tag, tag_of(i)) > 0 ? GC::kNewer : GC::kUpToDate;
}

// Game i's program records itself here (mw3 and mw3pm since 1.3.5; MechWarrior 1 Remake since its 1.1.0, in
// BattleTech/MechWarrior 1 Remake beside MechWarrior 3's, and MechWarrior 1 Rebuild since its 1.0.0, in its own there,
// as Revenge Rebuild; read by path: the launcher never makes or moves them).
std::string Launcher::record_folder(int i) {
  // A check run (hidden, a shot) reads only folders it was given, never this computer's own.
  const bool check = o_.hidden || !o_.shot.empty();
  if (i == 0) return o_.write_dir;
  if (i == 1) return check && !sdlfe::family::sdl_env("PM_WRITE_DIR") && !sdlfe::family::sdl_env("USUAL_FOLDER") ? std::string() : pm_wd();
  if (check && !sdlfe::family::sdl_env("USUAL_FOLDER")) return {};
  const std::string mw3 = own::usual_folder();  // every other game's: beside it, by its catalog name (BT-176)
  return mw3.empty() ? std::string() : (fs::path(mw3).parent_path() / upgrades::update::game_info(upgrades::update::game_at(i)).name).string();
}

// A copy installed without the launcher (2026-11-24, docs/launcher.md, Copies installed without the launcher): the
// one linked before, while it is still there and still this game's; else the newest found (its record, its Setup,
// Applications), linked from now on, unless it is the one the player unlinked. A check run looks only at the record
// in its own folder, never this computer's Applications or registry.
void Launcher::find_link(int i) {
  const upgrades::update::Game g = upgrades::update::game_at(i);
  const std::string key = upgrades::update::game_info(g).key;
  linked_[i].clear(), linked_tag_[i].clear();
  const std::string prog = cfg_path(o_.write_dir, "link_" + key);
  const std::string skip = cfg_path(o_.write_dir, "unlinked_" + key);
  const bool system = !o_.hidden && o_.shot.empty();
  if (!prog.empty()) {
    const std::string v = sdlfe::games::identify(prog, g, kit_game(i) || is_appimage(prog));
    if (!v.empty()) {
      linked_[i] = prog, linked_tag_[i] = v;
      // A newer release found elsewhere takes over from the link (mech1-remake-re #2: a link to an older copy kept
      // the older one asked after the player installed the new one somewhere else).
      for (const sdlfe::games::Found& f : sdlfe::games::found_elsewhere(g, record_folder(i), system)) {
        if (f.program == skip || f.program == prog || upgrades::update::compare_game(f.version, linked_tag_[i]) <= 0) continue;
        linked_[i] = f.program, linked_tag_[i] = f.version;
      }
      if (linked_[i] != prog) {
        own::save_config_value(o_.write_dir, "link_" + key, linked_[i]);
        std::printf("mw3: launcher: games: %s: found %s (%s), newer than the linked %s (%s): linked\n", key.c_str(),
                    linked_[i].c_str(), linked_tag_[i].c_str(), prog.c_str(), v.c_str());
      }
      return;
    }
    std::printf("mw3: launcher: games: %s: the linked %s is gone or not this game's now\n", key.c_str(), prog.c_str());
  }
  for (const sdlfe::games::Found& f : sdlfe::games::found_elsewhere(g, record_folder(i), system)) {
    if (f.program == skip) continue;
    linked_[i] = f.program, linked_tag_[i] = f.version;
    own::save_config_value(o_.write_dir, "link_" + key, f.program);
    catalog::keep(o_.write_dir, key);
    std::printf("mw3: launcher: games: %s: found %s (%s), linked\n", key.c_str(), f.program.c_str(), f.how.c_str());
    return;
  }
}

// A game removed outside the launcher (2026-11-28: Add/Remove, its folder deleted) while the launcher was open: its
// program gone, the game is looked for again at PLAY and at its page, so neither offers a copy no longer there.
bool Launcher::gone(int i) {
  if (!games_on_ || i < 0 || i >= upgrades::update::game_count() || beside_[i] || source_[i] == kNoCopy || running(i)) return false;
  const std::string bin = game_bin(i);
  std::error_code ec;
  if (bin.empty() || fs::exists(bin, ec)) return false;
  const upgrades::update::GameInfo& g = upgrades::update::game_info(upgrades::update::game_at(i));
  std::printf("mw3: launcher: games: %s: %s is gone (removed outside the launcher): looked for again\n", g.key, bin.c_str());
  resolve_game(i, true);
  status_ = source_[i] == kNoCopy ? std::string(g.name) + " was removed outside the launcher: it is not installed now."
                                  : std::string(g.name) + "'s copy at " + bin + " is gone: the other copy here is used now.";
  status_good_ = false;
  return true;
}

// A game's page, from its panel's gear (2026-11-24, docs/launcher.md, A game's page).
void Launcher::open_game_page(int i) {
  const bool keys = focus_ >= 0;  // the last input a key or a pad (the mouse clears the focus)
  page_game_ = i, page_confirm_ = false, files_page_ = -1, status_.clear(), screen_ = kGamePage;
  gone(i);  // removed outside the launcher since it last looked: the page shows what is here now
  // WHAT'S NEW once after an update (2.2.0): the version the page last knew installed against the one now.
  const std::string key = upgrades::update::game_info(upgrades::update::game_at(i)).key, now = tag_of(i);
  std::string& was = seen(key);
  page_notes_ = upgrades::update::land_on_whats_new(was, now);
  if (page_notes_) std::printf("mw3: launcher: page %s: WHAT'S NEW, updated from %s to %s\n", key.c_str(), was.c_str(), now.c_str());
  if (!now.empty() && was != now) was = now, write_seen();
  start_notes_ask(i);
  layout();
  // Keys or a pad (BT-164, lead review): the focus on the page's main button, the rebuild's DOWNLOAD when it is lit,
  // else the open tab; so A at once does the obvious thing. The mouse: none, as before.
  if (!keys) return;
  for (size_t b = 0; b < buttons_.size(); ++b)
    if (buttons_[b].kind == "flat tab current" && focus_ < 0) focus_ = static_cast<int>(b);
  for (size_t b = 0; b < buttons_.size(); ++b)
    if (buttons_[b].id == kGameInstall + i && buttons_[b].enabled) focus_ = static_cast<int>(b);
  if (focus_ >= 0) std::printf("mw3: launcher: focus %s\n", buttons_[focus_].log_name().c_str());
}

void Launcher::start_notes_ask(int i) {
  using GC = upgrades::update::GameCheck;
  const GC& c = checks_[i];
  if (!c.from_catalog || c.kind != GC::kNewer || tag_of(i).empty() || notes_asked_[i] || notes_ask_) return;
  notes_asked_[i] = true;
  std::printf("mw3: launcher: page %s: the notes since %s asked of its releases lists\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, tag_of(i).c_str());
  if (!o_.shot.empty()) {  // a shot is drawn once: its answer first
    const std::vector<upgrades::update::Notes> n = sdlfe::games::ask_notes(upgrades::update::game_at(i));
    keep_notes(i, n, true);
    std::printf("mw3: launcher: page %s: %zu releases' notes\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, n.size());
    return;
  }
  notes_ask_ = std::make_unique<NotesAsk>();
  NotesAsk* a = notes_ask_.get();
  a->game = i;
  a->th = std::thread([a] {
    a->notes = sdlfe::games::ask_notes(upgrades::update::game_at(a->game));
    a->done = true;
  });
}

void Launcher::take_notes_ask() {
  if (!notes_ask_ || !notes_ask_->done) return;
  notes_ask_->th.join();
  const int i = notes_ask_->game;
  keep_notes(i, notes_ask_->notes, true);  // what the lists gave, over the cache (a list may be short)
  std::printf("mw3: launcher: page %s: %zu releases' notes\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, notes_ask_->notes.size());
  notes_ask_.reset();
  if (screen_ == kGamePage && page_game_ == i) layout();
}

// The notes of every game cached by an earlier start (offline, the page shows them).
void Launcher::read_notes_caches() {
  if (std::exchange(notes_read_, true)) return;
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    std::ifstream f(fs::path(notes_dir()) / (std::string(upgrades::update::game_info(upgrades::update::game_at(i)).key) + ".json"), std::ios::binary);
    if (!f) continue;
    const std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (!upgrades::update::read_notes_cache(json, &game_notes_[i])) game_notes_[i].clear();
  }
}

// A check's notes in use, and cached when they changed.
void Launcher::keep_notes(int i, const std::vector<upgrades::update::Notes>& in, bool merge) {
  if (in.empty()) return;
  const std::vector<upgrades::update::Notes> n = merge ? upgrades::update::merge_notes(game_notes_[i], in) : in;  // the catalog's: one release's
  const auto same = [](const upgrades::update::Notes& a, const upgrades::update::Notes& b) { return a.tag == b.tag && a.text == b.text; };
  if (n.size() == game_notes_[i].size() && std::equal(n.begin(), n.end(), game_notes_[i].begin(), same)) return;
  game_notes_[i] = n;
  std::error_code ec;
  fs::create_directories(notes_dir(), ec);
  const fs::path to = fs::path(notes_dir()) / (std::string(upgrades::update::game_info(upgrades::update::game_at(i)).key) + ".json");
  std::ofstream f(to.string() + ".part", std::ios::binary | std::ios::trunc);
  f << upgrades::update::notes_cache(n);
  f.close();
  if (f) fs::rename(to.string() + ".part", to, ec);
}

std::string& Launcher::seen(const std::string& key) {
  if (!std::exchange(seen_read_, true)) {
    std::ifstream f(fs::path(notes_dir()) / "seen.txt");
    for (std::string line; std::getline(f, line);)
      if (const size_t t = line.find('\t'); t != std::string::npos) seen_[line.substr(0, t)] = line.substr(t + 1);
  }
  return seen_[key];
}

void Launcher::write_seen() {
  std::error_code ec;
  fs::create_directories(notes_dir(), ec);
  std::ofstream f(fs::path(notes_dir()) / "seen.txt", std::ios::trunc);
  for (const auto& [key, tag] : seen_)
    if (!tag.empty()) f << key << '\t' << tag << '\n';
}

// WHAT'S NEW's lines: the installed version's notes, or with an update waiting every version after it up to the
// newest, newest first, each under its version.
std::vector<UiLine> Launcher::page_notes_lines(int i) {
  using namespace upgrades::update;
  const GameCheck& c = checks_[i];
  const std::string installed = tag_of(i);
  const bool known = c.kind == GameCheck::kNewer || c.kind == GameCheck::kUpToDate;
  std::vector<Notes> show = notes_to_show(game_notes_[i], installed, known ? c.release.tag : std::string());
  if (show.empty() && installed.empty() && !game_notes_[i].empty()) show = {game_notes_[i].front()};  // offline: the newest cached
  std::vector<UiLine> out;
  if (const CatalogGame& e = catalog_game(game_at(i)); !e.credit.empty()) {  // its credit first (BT-112), its address shown
    std::string at = e.credit_url;
    if (at.rfind("https://", 0) == 0) at.erase(0, 8);
    out.push_back({e.credit + (at.empty() ? std::string() : " " + at), "credit"}), out.push_back({"", "blank"});
  }
  const size_t head = out.size();
  if (show.empty()) {
    if (game_notes_[i].empty() && !known && c.kind != GameCheck::kNoRelease) out.push_back({"Notes need a connection.", "text"});
    else if (game_notes_[i].empty()) out.push_back({"No release notes yet.", "text"});
    else out.push_back({"No notes for version " + game_version(installed) + ".", "text"});
  }
  static const char* const kKinds[] = {"text", "heading", "item", "blank"};
  for (const Notes& n : show) {
    if (out.size() > head) out.push_back({"", "blank"});
    out.push_back({"VERSION " + game_version(n.tag) + (n.tag == installed ? " (INSTALLED)" : ""), "version"});
    const std::vector<NoteLine> lines = whats_new_lines(n.text);
    if (lines.empty()) out.push_back({"(No notes with this release.)", "text"});
    for (const NoteLine& l : lines) out.push_back({l.text, kKinds[l.kind]});
  }
  return out;
}

// A game's GAME FILES (2026-11-24: on its page; before, a button for whichever game was last clicked): the player's own
// copy of the original picked or refreshed. A game whose program does that itself has none here (PLAY asks); none for
// one not installed either: its program sets them up (2026-11-28: CHANGE after an UNINSTALL said "not installed here").
bool Launcher::can_open_files(int i) const {
  if (i == 0) return !games_on_ || !o_.bins[kMw3At].empty();
  if (i == 1) return !o_.bins[kPmAt].empty();
  return kit_serves(i);  // MechWarrior 1 Remake's too, once it serves its setup (b5)
}

void Launcher::open_files(int i) {
  if (!can_open_files(i)) return;
  if (i <= 1 && !status_for(i)) return older_game(i);  // b6: an older program's files come with its update
  const int page = screen_ == kGamePage ? page_game_ : -1;  // BT-112: a needed game's row comes back to this page
  if (i > 1) {
    open_kit_files(i, false);
  } else {
    files_pm_ = i == 1;
    if (files_pm_) pm_refresh();
    from_files_ = true, status_.clear(), screen_ = kSetupScreen;
  }
  files_page_ = page;
  layout();
}

// The page's GAME FILES (BT-112 and BT-117, the owner 2026-12-17): a row for its own game files, then one for each
// game it needs (the catalog's "needs"), each linked or missing. Two actions on every row, kept apart in the words:
// LOCATE (the player's copy pointed to: that game's find screen, then this page again; a needed game not installed:
// its page) and, where the catalog has an "original" source, DOWNLOAD (fetched where the player says, then linked).
// A button the row can't use yet is shown dim. The row is general (link_row): a name, linked or not, a line, buttons.
static UiPanel link_row(const std::string& title, bool linked, const std::string& note) {
  UiPanel p;
  p.title = title, p.tag = linked ? "linked" : "missing", p.desc = note;
  return p;
}

// A row's button: its label, its id (kind) and whether it can be pressed now (keep 1).
static void row_button(UiPanel* p, const std::string& label, int id, bool on) { p->lines.push_back({label, std::to_string(id), on ? 1 : 0}); }

std::vector<UiPanel> Launcher::file_rows(int i, bool* need_missing, int* first_missing) {
  using namespace upgrades::update;
  std::vector<UiPanel> out;
  *need_missing = false, *first_missing = 0;
  auto quiet = [&](int g) {  // its program has said nothing of its files yet
    if (!kit_known_[g]) return std::string(checking(g) ? "Checking its game files..." : "Its program did not answer: PLAY asks again");
    return std::string("Update it to set up its game files");
  };
  // One game's files: linked (downloaded, or the player's copy), else what is missing. `own`: the page's game itself.
  auto files_row = [&](int g, bool own) {
    const CatalogGame& e = catalog_game(game_at(g));
    const std::string key = game_info(game_at(g)).key;
    const bool installed = !game_bin(g).empty() || (g < 2 && beside_[g]);
    const std::string where = g == 2 && own ? (mw1_remake_ ? mw1_game_ : std::string()) : need_where(g);
    const bool downloads = !e.original.empty() || !e.compact.empty();
    const bool finds = installed && can_open_files(g);
    std::string note;
    bool linked = false;
    if (!where.empty()) {
      const std::string from = files_from(key, where);
      note = from.empty() ? "Linked: " + where : "Linked: downloaded from " + from, linked = true;
    } else if (!own && !installed) {
      note = "Missing. " + e.name + " isn't installed yet.";
    } else if (downloads && !installed) {
      note = "Downloaded with the game.", linked = true;  // a page's own, not there yet
    } else if (downloads && !original_failed_[g].empty()) {
      note = "Missing. The download failed: locate your own copy.";
    } else if ((installed && kit_game(g) && (!kit_known_[g] || kit_status_[g].setup < rekit::kServedSetup) && !kit_set_up(g)) ||
               (installed && g <= 1 && !status_for(g))) {
      note = quiet(g);
    } else if (downloads && can_fetch_original(g)) {
      note = "Missing. Not downloaded yet.";
    } else if (finds) {
      note = "Missing. Locate your own copy.";
    } else if (installed) {
      note = "Missing. PLAY finds them.";
    } else {
      note = "Missing. Locate your own copy after it installs.";  // the owner's (A): the game first
    }
    UiPanel p = link_row(e.files_title.empty() ? e.title : e.files_title, linked, note);
    p.buttons = "f" + std::to_string(out.size());
    const bool opens_page = !own && !installed;
    row_button(&p, "LOCATE", opens_page ? kPageOpen + g : kPageFiles + g, opens_page || finds);
    if (downloads) row_button(&p, "DOWNLOAD", kFixFiles + g, !linked && installed && can_fetch_original(g) && original_failed_[g].empty());
    if (!linked && !*first_missing)
      for (const UiLine& b : p.lines)
        if (b.keep && !*first_missing) *first_missing = std::atoi(b.kind.c_str());
    out.push_back(p);
    return linked;
  };
  files_row(i, true);
  for (const std::string& key : catalog_game(game_at(i)).needs) {
    Game g;
    if (game_of_key(key, &g) && static_cast<int>(g) != i && !files_row(static_cast<int>(g), false)) *need_missing = true;
  }
  return out;
}

void Launcher::save_files_from(const std::string& key, const std::string& from, const std::string& where) {
  std::error_code ec;
  const fs::path f = fs::path(o_.write_dir) / "files-from" / (key + ".txt");
  if (from.empty() || where.empty()) return void(fs::remove(f, ec));
  fs::create_directories(f.parent_path(), ec);
  std::ofstream(f) << from << '\t' << where << '\n';
}

std::string Launcher::files_from(const std::string& key, const std::string& where) const {
  std::ifstream f(fs::path(o_.write_dir) / "files-from" / (key + ".txt"));
  std::string line;
  if (where.empty() || !std::getline(f, line)) return std::string();
  const size_t tab = line.find('\t');
  return tab != std::string::npos && line.substr(tab + 1) == where ? line.substr(0, tab) : std::string();
}

// A file named as one of a catalog game's releases (its "files" or "assets" pattern, the version or tag left open): the
// rebuild row's LOCATE installs it (BT-117) rather than linking it.
static bool release_file(const std::string& path) {
  using namespace upgrades::update;
  const std::string name = fs::u8path(path).filename().string();
  auto fits = [&](const std::string& pattern) {
    const size_t open = pattern.find('{'), close = pattern.rfind('}');
    if (pattern.empty() || open == std::string::npos || close == std::string::npos) return !pattern.empty() && name == pattern;
    const std::string head = pattern.substr(0, open), tail = pattern.substr(close + 1);
    return name.size() > head.size() + tail.size() && name.compare(0, head.size(), head) == 0 &&
           name.compare(name.size() - tail.size(), tail.size(), tail) == 0;
  };
  for (int g = 0; g < game_count(); ++g) {
    const CatalogGame& e = catalog_game(game_at(g));
    for (int p = 0; p < 3; ++p)
      if (fits(e.file[p]) || fits(e.asset[p])) return true;
    if (fits(e.windows_setup)) return true;
  }
  return false;
}

// A find screen opened from a page's GAME FILES, done: that page again (BT-112), its row filled.
bool Launcher::back_to_files_page() {
  if (files_page_ < 0) return false;
  const std::string said = status_;
  const bool good = status_good_;
  from_files_ = false, open_game_page(files_page_);
  status_ = said, status_good_ = good;
  layout();
  return true;
}

// LINK A COPY's pick: the game's program in it, this game's by its stamp or its --status, linked; whichever of it
// and the launcher's own copy is newer plays.
void Launcher::link_picked(const std::string& path) {
  const int i = page_game_;
  if (i < 0) return layout();
  const upgrades::update::Game g = upgrades::update::game_at(i);
  const std::string key = upgrades::update::game_info(g).key, name = upgrades::update::game_info(g).name;
  const std::string prog = sdlfe::games::program_of_pick(path, g);
  const std::string v = prog.empty() ? std::string() : sdlfe::games::identify(prog, g, true);
  std::printf("mw3: launcher: games: %s: link %s: %s\n", key.c_str(), path.c_str(), v.empty() ? "not this game" : (prog + " " + v).c_str());
  if (v.empty()) {  // not a program: perhaps the player's own copy of the game (2026-11-24: a .zip of it was picked here)
    if (kit_serves(i) && !game_bin(i).empty()) {
      open_kit_files(i, false);
      if (screen_ == kSetupScreen) kit_look(path);
      return;
    }
    status_ = "That isn't the rebuilt " + name + ". For your own copy of the original game, use GAME FILES.", status_good_ = false;
    return layout();
  }
  if (sdlfe::games::launchers_own(prog)) {
    status_ = "That is a copy the launcher installed: there is nothing to link.", status_good_ = true;
    return layout();
  }
  own::save_config_value(o_.write_dir, "link_" + key, prog), own::save_config_value(o_.write_dir, "unlinked_" + key, "");
  catalog::keep(o_.write_dir, key);  // its entry kept should a catalog drop it
  resolve_game(i, true);
  const std::string shown = upgrades::update::game_version(v);
  status_ = source_[i] == kLinked ? "Linked " + shown + ": PLAY starts it."
                                  : "Linked " + shown + ". The launcher's own copy is newer, so PLAY starts that one.";
  status_good_ = true;
  layout();
}

// UNLINK: the launcher forgets the copy (its folder is never touched) and does not link it again by itself.
void Launcher::unlink_game() {
  const int i = page_game_;
  if (i < 0 || linked_[i].empty()) return;
  const std::string key = upgrades::update::game_info(upgrades::update::game_at(i)).key, prog = linked_[i];
  own::save_config_value(o_.write_dir, "link_" + key, ""), own::save_config_value(o_.write_dir, "unlinked_" + key, prog);
  std::printf("mw3: launcher: games: %s: unlinked %s\n", key.c_str(), prog.c_str());
  resolve_game(i, true);
  status_ = "Unlinked. Nothing was deleted.", status_good_ = true;
  layout();
}

// The game files UNINSTALL may take with the program: MechWarrior 3's or Pirate's Moon's, only when the
// copy going is the last one here (the launcher's or a linked one, none unlinked but still there, nothing beside it, no MechWarrior 1 Remake, which plays them too), and
// only a folder our own copying made (its mw3-install.txt) in the places the launcher puts them (the user folder's
// install/, the game's picked folder's). Never a copy of the original the player pointed at.
std::string Launcher::own_files(int i) {
  if ((i != 0 && i != 1) || has_installed_[i] == !linked_[i].empty() || beside_[i] || !game_bin(2).empty()) return {};
  std::error_code ec;  // one the player unlinked plays them too, while it is there
  const std::string unlinked = cfg_path(o_.write_dir, std::string("unlinked_") + upgrades::update::game_info(upgrades::update::game_at(i)).key);
  if (!unlinked.empty() && fs::exists(unlinked, ec)) return {};
  const std::string dir = i == 0 ? (install_.ok ? install_.dir : std::string()) : pm_dir_;
  if (dir.empty() || !fs::is_regular_file(fs::path(dir) / sdlfe::games::kInstallMark, ec)) return {};
  const fs::path at = fs::weakly_canonical(dir, ec);
  for (const std::string& base : {games_place_[i], family_[i], i == 0 ? o_.write_dir : pm_wd()})  // L's install/ (2026-11-28)
    if (!base.empty() && fs::weakly_canonical(fs::path(base) / "install", ec) == at) return at.string();
  return {};
}

// How long a game's handed-over update or removal is waited for (G3: 10 minutes); MW3_LAUNCHER_UPDATE_WAIT (checks): shorter.
int update_wait_seconds() {
  const char* e = sdlfe::family::sdl_env("LAUNCHER_UPDATE_WAIT");
  const int s = e && *e ? std::atoi(e) : 0;
  return s > 0 && s < 600 ? s : 600;
}

// UNINSTALL: the launcher's copy (only its marked folder) or the linked one (removal_of), and, when asked and allowed
// (own_files), its game files.
void Launcher::uninstall_go(bool files) {
  const int i = page_game_;
  if (i < 0 || work_ || (remove_linked_ ? linked_[i].empty() || removal_[i].how == sdlfe::games::Removal::kNone : !has_installed_[i])) return;
  if (remove_linked_ && o_.hidden && !sdlfe::family::sdl_env("LAUNCHER_TRASH")) return;  // a check run touches no real trash
  const upgrades::update::Game g = upgrades::update::game_at(i);
  const std::string root = game_root(i), fdir = files ? own_files(i) : std::string(), name = upgrades::update::game_info(g).name;
  uninstall_files_ = !fdir.empty();
  std::string title = "UNINSTALLING " + name;
  for (char& ch : title) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  work_ = std::make_unique<Work>();
  work_->kind = Work::kUninstall;
  const std::string prog = remove_linked_ ? linked_[i] : std::string();
  const sdlfe::games::Removal how = removal_[i];
  // The launcher's copy of a game that removes itself (BT-99, "uninstall": 1): asked, its saves kept.
  const bool asks = !remove_linked_ && source_[i] == kOwnCopy && kit_known_[i] && kit_status_[i].uninstall >= rekit::kServedUninstall;
  const std::string bin = remove_linked_ ? linked_[i] : game_bin(i);
  const std::vector<std::string> more = asks ? status_args(i) : std::vector<std::string>();
  if (asks) std::printf("mw3: launcher: games: %s: the launcher's copy removes itself (its status serves --uninstall)\n", upgrades::update::game_info(g).key);
  const auto bg = remove_linked_ ? nullptr : stop_bg_game(i);  // else it would put the game back
  work_->start(title, [root, g, fdir, name, prog, how, asks, bin, more, bg, wait = update_wait_seconds()](const own::ProgressFn& f) {
    own::Result res;
    if (bg && !bg->end(f)) return res.cancelled = true, res.summary = "Canceled. Nothing was removed.", res;
    // Never under a running game started elsewhere (BT-175): a running program can be moved, on Windows too.
    if (!bin.empty() && program_running(bin)) return res.summary = "Nothing was removed: " + name + " is running. Close it and try again.", res;
    std::string error;
    f(own::Progress{how.how == sdlfe::games::Removal::kSetup && !prog.empty() ? "Its uninstaller is running" : "Removing the game", 0.2, ""});
    if (asks) {
      const sdlfe::games::Done d = sdlfe::games::ask_uninstall(bin, g, more, [&](double x, const std::string& w) { return f(own::Progress{w, x, ""}); }, wait);
      if (!d.ok) return res.cancelled = d.cancelled, res.summary = "Nothing was removed: " + d.words, res;
      sdlfe::games::drop_folder_if_bare(root);
    } else if (!prog.empty() ? !sdlfe::games::remove_linked(prog, g, how, &error) : !sdlfe::games::uninstall(root, g, &error))
      return res.summary = "Nothing was removed: " + error + ".", res;
    int kept = 0;
    if (!fdir.empty()) {
      f(own::Progress{"Removing the game files", 0.5, ""});
      std::error_code ec;
      if (!fs::is_regular_file(fs::path(fdir) / sdlfe::games::kInstallMark, ec))  // asked again at the removal
        return res.summary = "The game was removed; its game files were left alone: " + fdir, res;
      std::string why;  // only the game's go (BT-193)
      if (!rekit::remove_install(fdir, sdlfe::games::kInstallMark, &kept, &why))
        return res.summary = "The game was removed; its game files could not be (" + why + "): " + fdir, res;
      sdlfe::games::drop_folder_if_bare(fs::path(fdir).parent_path().string());  // L with nothing left in it (2026-11-28)
    }
    res.ok = true;
    res.summary = name + (fdir.empty() ? " was uninstalled." : " was uninstalled, with its game files.") + " Your pilots, saves, settings and mods are kept.";
    if (kept) res.summary += " Files that weren't the game's are in " + (fs::path(fdir).parent_path() / rekit::kKeptFolder).make_preferred().string();
    return res;
  });
  screen_ = kWorking, layout();
}

// Each game's repo asked on a thread of its own, all at once, the cards saying "asking" meanwhile; a check run (hidden, or a shot)
// asks only a stand-in (MW3_GAMES_API), never GitHub or git.owenmorgan.com, unless it is a live check (MW3_LIVE_CHECK).
void Launcher::start_games_check() {
  if (!games_on_) return;
  read_notes_caches();
  if ((o_.hidden || !o_.shot.empty()) && !sdlfe::family::sdl_env("GAMES_API") && !sdlfe::live_check()) {  // a shot is a check run too
    for (auto& c : checks_) c.kind = upgrades::update::GameCheck::kFailed, c.words = "not asked in a check run";
    std::printf("mw3: launcher: games: not asked in a check run\n");
    if (sdlfe::family::sdl_env("LAUNCHER_OFFLINE")) offline_ = true, offline_words(), std::printf("mw3: launcher: offline: only the installed games listed\n");  // checks
    return;
  }
  if (!o_.shot.empty()) {  // a shot is drawn once: its answers first
    for (int i = 0; i < upgrades::update::game_count(); ++i)
      if (!beside_[i] && !removed_away(i)) checks_[i] = sdlfe::games::check(upgrades::update::game_at(i), tag_of(i)), keep_notes(i, checks_[i].notes, checks_[i].from_catalog);
    return;
  }
  games_check_ = std::make_unique<GamesCheck>();
  GamesCheck* gc = games_check_.get();
  std::string tags[upgrades::update::kMaxGames];
  bool ask[upgrades::update::kMaxGames];
  for (int i = 0; i < upgrades::update::game_count(); ++i) tags[i] = tag_of(i), ask[i] = !beside_[i] && !removed_away(i);
  gc->th = std::thread([gc, tags = std::vector<std::string>(tags, tags + upgrades::update::game_count()), asks = std::vector<bool>(ask, ask + upgrades::update::game_count())] {
    std::vector<std::thread> each;  // every game at once (BT-96)
    for (int i = 0; i < upgrades::update::game_count(); ++i)
      if (asks[i]) each.emplace_back([gc, i, tag = tags[i]] { gc->result[i] = sdlfe::games::check(upgrades::update::game_at(i), tag); });
    for (std::thread& t : each) t.join();
    gc->done = true;
  });
}

// The launcher's own update asked at the start (2026-11-23), quietly: a thread, the main screen never waiting
// on it, nothing said on screen unless it is newer. A check run (hidden, or a shot) asks only a stand-in
// (MW3_UPDATE_API), never GitHub or git.owenmorgan.com, unless it is a live check (MW3_LIVE_CHECK); a shot with one
// asks first, so it is drawn.
void Launcher::start_self_check() {
  if ((o_.hidden || !o_.shot.empty()) && !sdlfe::family::sdl_env("UPDATE_API") && !sdlfe::live_check()) {
    std::printf("mw3: launcher: update check at the start: not asked in a check run\n");
    return;
  }
  if (!o_.shot.empty()) {
    self_verdict(check_for_updates(REKIT_LAUNCHER_VERSION));
    return;
  }
  self_check_ = std::make_unique<SelfCheck>();
  SelfCheck* sc = self_check_.get();
  sc->th = std::thread([sc] {
    sc->verdict = check_for_updates(REKIT_LAUNCHER_VERSION);
    sc->done = true;
  });
}

void Launcher::take_self_check() {
  if (!self_check_ || !self_check_->done) return;
  self_check_->th.join();
  const upgrades::update::Verdict v = self_check_->verdict;
  self_check_.reset();
  self_verdict(v);
  if (screen_ == kMain) layout();
  recheck_done();
}

// MW3_LAUNCHER_NAV's steps (checks): keys or a pad as a list ("next,next,press"), each focus logged.
void Launcher::nav_steps() {
  nav_steps(sdlfe::family::sdl_env("LAUNCHER_NAV"));
}
void Launcher::nav_steps(const char* steps) {
  if (!steps) return;
  const std::string all = steps;
  for (size_t at = 0; at <= all.size();) {
    const size_t comma = std::min(all.find(',', at), all.size());
    const std::string s = all.substr(at, comma - at);
    if (s == "up" || s == "down" || s == "left" || s == "right")
      nav_dir(s == "up" ? 0 : s == "down" ? 1 : s == "left" ? 2 : 3);
    else
      nav(s == "next" ? 1 : s == "prev" ? -1 : s == "press" ? 2 : s == "back" ? 3 : 0);
    const int f = focus_;
    if (f >= 0 && f < static_cast<int>(buttons_.size()) && s != "press" && s != "back")
      std::printf("mw3: launcher: focus %s\n", buttons_[f].log_name().c_str());
    at = comma + 1;
  }
}

void Launcher::self_verdict(const upgrades::update::Verdict& v) {
  self_kind_ = v.kind, self_words_ = v.words;
  std::printf("mw3: launcher: update%s: %s\n", rechecking_ ? "" : " check at the start", v.words.c_str());  // at the start a failure is in the log only
  if (v.kind != upgrades::update::Verdict::kNewer) return;
  self_update_ = std::make_shared<upgrades::update::Verdict>(v);
  std::printf("mw3: launcher: UPDATE AVAILABLE %s (in UPDATE ALL, bottom left)\n", upgrades::update::plain_version(v.release.tag).c_str());
  start_bg_stage(v);
}

void Launcher::start_bg_stage(const upgrades::update::Verdict& v) {
  if (bg_stage_ || o_.write_dir.empty()) return;
  if (!settings::on(settings::kAutoUpdateLauncher)) {
    std::printf("mw3: launcher: update: not staged (update_launcher_automatically is off)\n");
    return;
  }
  if ((o_.hidden || !o_.shot.empty()) && !sdlfe::family::sdl_env("UPDATE_STAGE")) return;  // checks: MW3_UPDATE_STAGE
  bg_stage_ = std::make_unique<BgStage>();
  BgStage* b = bg_stage_.get();
  const std::string dir = o_.write_dir;
  const upgrades::update::Release r = v.release;
  b->th = std::thread([b, dir, r] {
    std::string words;
    sdlfe::stage_update(dir, r, [b] { return !b->stop; }, &words);
    std::printf("mw3: launcher: update: %s\n", words.c_str());
    b->done = true;
  });
}

// How often the catalog is fetched again while open: the settings' (every 4 hours, never under 4; 0 never),
// MW3_CATALOG_EVERY_S for the checks.
static Uint64 catalog_every_ms() {
  const char* s = sdlfe::family::sdl_env("CATALOG_EVERY_S");
  const long v = s ? std::strtol(s, nullptr, 10) : 0;
  if (v > 0) return static_cast<Uint64>(v) * 1000;
  const double h = settings::get(settings::kCatalogEveryHours);
  return h > 0 ? static_cast<Uint64>(h * 3600 * 1000) : Uint64{1} << 62;
}

// A catalog fetch on its thread (one at a time): at the start (a player's; the list on screen meanwhile), on CHECK
// FOR UPDATES, after an install or update, and every few hours. What it caches is put in use by take_catalog.
void Launcher::start_catalog_fetch(const char* why) {
  bool allow_file = false;
  if (catalog_asking_ || here_.write_dir.empty() || !catalog::may_fetch(check_run_, &allow_file)) return;
  catalog_next_ms_ = SDL_GetTicks() + catalog_every_ms();
  catalog_asking_ = true, catalog_done_ = false, catalog_new_ = false;
  std::printf("mw3: launcher: catalog: fetched again (%s)\n", why);
  catalog_th_ = std::thread([this, h = here_, allow_file] {
    if (const char* d = check_run_ ? sdlfe::family::sdl_env("CATALOG_FETCH_DELAY_MS") : nullptr) SDL_Delay(static_cast<Uint32>(std::atoi(d)));  // checks: a slow fetch
    catalog_new_ = catalog::fetch(h, allow_file);
    catalog_done_ = true;
  });
}

// What a newer catalog waits for before it is put in use: nothing installing, updating or setting up, the start's
// and CHECK FOR UPDATES' asks answered, the list on screen. Null: now.
const char* Launcher::catalog_waits_for() const {
  if (work_ || !update_queue_.empty() || upd_box_ == kRunBox) return "an install, an update or a setup is running";
  if (games_check_) return "the games' releases are being asked";
  if (screen_ != kMain) return "another screen is open";
  return nullptr;
}

void Launcher::take_catalog() {
  if (catalog_asking_ && catalog_done_) {
    catalog_th_.join();
    catalog_asking_ = false;
    catalog_pending_ = catalog_pending_ || catalog_new_;
  }
  if (!catalog_asking_ && !catalog_pending_) catalog_start_wait_ = false;
  if (!catalog_asking_ && catalog_next_ms_ && SDL_GetTicks() >= catalog_next_ms_) start_catalog_fetch("every few hours");
  if (!catalog_asking_ && !catalog_pending_) self_count_try(true), report_start_try(true);  // the fetched catalog nothing newer: the one in use
  if (!catalog_pending_) return;
  if (const char* w = catalog_waits_for()) {
    if (catalog_waiting_ != w) catalog_waiting_ = w, std::printf("mw3: launcher: catalog: a newer one waits: %s\n", w);
    return;
  }
  catalog_pending_ = false, catalog_start_wait_ = false, catalog_waiting_.clear();
  const int before = upgrades::update::game_count();
  const bool applied = catalog::apply_newer(here_);
  self_count_try(true);
  report_start_try(true);
  if (!applied) return;
  for (int i = before; i < upgrades::update::game_count(); ++i) {  // the new games looked up as at the start
    if (!o_.write_dir.empty())
      games_place_[i] = cfg_path(o_.write_dir, std::string("games_") + upgrades::update::game_info(upgrades::update::game_at(i)).key),
      files_place_[i] = cfg_path(o_.write_dir, std::string("files_") + upgrades::update::game_info(upgrades::update::game_at(i)).key);
    if (!games_on_) {
      kit_refresh(i);
      continue;
    }
    beside_[i] = !game_bin(i).empty();
    resolve_game(i, false);
  }
  start_games_check();  // every game's releases again (the new ones', and the homes may have changed)
  layout();
}

void Launcher::count_update(const std::string& kind, const std::string& game, const std::string& from, const std::string& to, const std::string& src,
                            const std::string& via) {
  if (!settings::on(settings::kSendUpdateCounts)) {
    std::printf("mw3: launcher: counts: %s %s %s to %s not sent (send_update_counts is off)\n", kind.c_str(), game.c_str(), from.c_str(), to.c_str());
    return;
  }
  std::string base = upgrades::update::active_catalog().counts;
  if (base.empty()) {
    std::printf("mw3: launcher: counts: %s %s %s to %s not sent (the catalog names no counts address)\n", kind.c_str(), game.c_str(), from.c_str(), to.c_str());
    return;
  }
  if (const char* to_here = sdlfe::family::sdl_env("COUNTS_TO"); to_here && *to_here) base = to_here;  // checks: a stand-in server
  else if (check_run_) {  // a check's launcher never counts at the site (each one's fresh folder is a "first install")
    std::printf("mw3: launcher: counts: %s %s %s to %s not sent (a check run)\n", kind.c_str(), game.c_str(), from.c_str(), to.c_str());
    return;
  }
  counts_th_.emplace_back([url = sdlfe::count_url(base, kind, game, from, to, via, src)] { sdlfe::send_count(url); });
}

void Launcher::self_count_try(bool final) {
  if (self_count_.empty()) return;
  if (upgrades::update::active_catalog().counts.empty() && !final) return;  // the fetched catalog may name it
  for (const SelfCount& c : std::exchange(self_count_, {})) count_update(c.kind, "launcher", c.from, c.to, c.src, c.via);
}

// The report's address, or "" with the reason logged: the switch (send_update_counts, one switch for all that is
// sent), MW3_REPORT_TO (checks: a stand-in server), the catalog's "report", and a check run never reporting to the site.
std::string Launcher::report_base(const char* what) {
  if (!settings::on(settings::kSendUpdateCounts)) return std::printf("mw3: launcher: report: %s not sent (send_update_counts is off)\n", what), "";
  if (const char* to = sdlfe::family::sdl_env("REPORT_TO"); to && *to) return to;
  const std::string base = upgrades::update::active_catalog().report;
  if (base.empty()) return std::printf("mw3: launcher: report: %s not sent (the catalog names no report address)\n", what), "";
  if (check_run_) return std::printf("mw3: launcher: report: %s not sent (a check run)\n", what), "";
  return base;
}

// A game's version as the report names it: its tag without the catalog's prefix ("pm-v1.4.0" is 1.4.0).
std::string Launcher::report_version(int i) const {
  const std::string tag = tag_of(i);
  const std::string& pre = upgrades::update::catalog_game(upgrades::update::game_at(i)).tag_prefix;
  return !pre.empty() && tag.rfind(pre, 0) == 0 ? tag.substr(pre.size()) : upgrades::update::plain_version(tag);
}

// Sent on its own thread, 5 s at most, never retried or kept for later; the subject's date kept only when it went.
void Launcher::send_report(const std::string& url, const std::string& subject) {
  counts_th_.emplace_back([url, subject, dir = o_.write_dir, today = sdlfe::report::utc_today()] {
    std::string body, error;
    if (sdlfe::curl_get(url, 5, &body, &error, false)) {
      sdlfe::report::mark_sent(dir, subject, today);
      std::printf("mw3: launcher: report: sent %s\n", url.c_str());
    } else {
      std::printf("mw3: launcher: report: not sent (%s): %s\n", error.c_str(), url.c_str());
    }
  });
}

void Launcher::report_start_try(bool final) {
  if (!report_start_pending_) return;
  if (upgrades::update::active_catalog().report.empty() && !sdlfe::family::sdl_env("REPORT_TO") && !final) return;  // the fetched one may name it
  report_start_pending_ = false;
  const std::string base = report_base("the start's");
  if (base.empty()) return;
  std::vector<sdlfe::report::Game> games;
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (!tag_of(i).empty()) games.push_back({upgrades::update::game_info(upgrades::update::game_at(i)).key, report_version(i)});
  const std::string flags = sdlfe::report::flags_for(o_.write_dir, "launcher", sdlfe::report::utc_today());
  const std::string url = sdlfe::report::start_url(base, sdlfe::own_version(), flags, games, rekit::own_traffic());
  if (url.empty()) return (void)std::printf("mw3: launcher: report: the start's not sent (this version, %s, is not a report value)\n", sdlfe::own_version().c_str());
  send_report(url, "launcher");
}

void Launcher::report_play(int i) {
  const std::string key = upgrades::update::game_info(upgrades::update::game_at(i)).key, what = key + "'s play";
  const std::string base = report_base(what.c_str());
  if (base.empty()) return;
  const std::string flags = sdlfe::report::flags_for(o_.write_dir, "game." + key, sdlfe::report::utc_today());
  const std::string url = sdlfe::report::play_url(base, sdlfe::own_version(), flags, {key, report_version(i)}, rekit::own_traffic());
  if (url.empty()) return (void)std::printf("mw3: launcher: report: %s not sent (its key or version is not a report value)\n", what.c_str());
  send_report(url, "game." + key);
}

// A game's release as a part of the bar: the file for this computer, its size from the releases list.
job::Part Launcher::game_part(int i, const char* words) const {
  using namespace upgrades::update;
  const Game g = game_at(i);
  const Asset* a = game_asset(g, checks_[i].release, this_platform());
  return {std::string("game:") + game_info(g).key, words, a ? static_cast<uint64_t>(a->size) : 0};
}

// Its original files (the catalog's first source: its "size", its "note" or its host) and their setup.
void Launcher::add_original_parts(int i, std::vector<job::Part>* parts) const {
  using namespace upgrades::update;
  const CatalogGame& e = catalog_game(game_at(i));
  if (e.original.empty() && e.compact.empty()) return;
  const CatalogGame::Original& o = e.original.empty() ? e.compact.front() : e.original.front();
  std::string from = o.note;
  if (from.empty()) {
    const size_t at = o.url.find("://");
    from = at == std::string::npos ? o.url : o.url.substr(at + 3, o.url.find('/', at + 3) - at - 3);
  }
  parts->push_back({"original:" + e.key, "the original game files from " + from, static_cast<uint64_t>(o.size)});
  parts->push_back({"setup:" + e.key, "setting up", 0, true});
}

void Launcher::start_job(const std::string& name, std::vector<job::Part> parts) {
  std::string said;
  for (const job::Part& p : parts) said += (said.empty() ? "" : ", ") + p.key + (p.bytes ? " " + job::mb(p.bytes) : std::string());
  job_ = std::make_unique<job::Job>(name, std::move(parts));
  job_said_.clear(), job_logged_ms_ = 0;
  std::printf("mw3: launcher: job: %s: %s (%s in all)\n", name.c_str(), said.c_str(), job::mb(job_->total()).c_str());
}

void Launcher::job_drop(int i, const std::string& why) {
  if (!job_) return;
  const std::string key = upgrades::update::game_info(upgrades::update::game_at(i)).key;
  if (!job_->has("original:" + key)) return;
  job_->drop("original:" + key, why), job_->drop("setup:" + key, why);
  std::printf("mw3: launcher: job: original:%s left out: %s (%s in all)\n", key.c_str(), why.c_str(), job::mb(job_->total()).c_str());
}

// The bar brought up to date from the work under way, each frame; logged as its part changes and once a second.
void Launcher::job_tick() {
  if (!job_) return;
  const double now = static_cast<double>(SDL_GetTicks()) / 1000.0;
  if (!work_) {
    if (!update_queue_.empty() || upd_box_ == kRunBox) return;
    const job::View v = job_->view(now);
    const std::string in = job::mb(job_->got());
    std::printf("mw3: launcher: job: ended at %s of %s: %s | %s (%.3f)\n", in.substr(0, in.size() - 3).c_str(), job::mb(job_->total()).c_str(),
                v.line.c_str(), v.part.c_str(), v.fraction);
    job_.reset();
    return;
  }
  own::Progress p;
  {
    std::lock_guard<std::mutex> g(work_->m);
    p = work_->progress;
  }
  const int phase = work_->phase;
  if (phase == 1) job_->bytes(work_->job_key, work_->got, now);
  else if (phase == 2) job_->stage(work_->job_key, p.stage, 0, now);
  else if (phase == 3)
    job_->stage(work_->setup_key, p.stage, (p.fraction - sdlfe::games::kOriginalSetupFrom) / (1 - sdlfe::games::kOriginalSetupFrom), now);
  const job::View v = job_->view(now);
  const Uint64 ms = SDL_GetTicks();
  if (v.part != job_said_ || ms >= job_logged_ms_ + settings::get(settings::kProgressLogSeconds) * 1000) {
    std::printf("mw3: launcher: job: %s | %s (%.3f)\n", v.line.c_str(), v.part.c_str(), v.fraction);
    job_said_ = v.part, job_logged_ms_ = ms;
  }
  if (const char* at = sdlfe::family::sdl_env("LAUNCHER_CANCEL_AT"); at && phase == 1 && work_->got > 0 && work_->job_key == at &&
      !std::exchange(job_cancel_pressed_, true)) {  // checks: CANCEL pressed once that part's bytes come
    std::printf("mw3: launcher: CANCEL pressed during %s\n", at);
    activate(kCancel);
  }
}

void Launcher::take_games_check() {
  if (!games_check_ || !games_check_->done) return;
  games_check_->th.join();
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (beside_[i]) continue;
    using GC = upgrades::update::GameCheck;
    const GC& now = games_check_->result[i];
    if (now.kind == GC::kFailed && (checks_[i].kind == GC::kNewer || checks_[i].kind == GC::kUpToDate)) continue;  // asked again, not answered: as known
    checks_[i] = now;
    keep_notes(i, now.notes, now.from_catalog);
    if ((now.kind == GC::kNewer || now.kind == GC::kUpToDate) && !now.release.tag.empty())  // installed or updated while it was asked
      checks_[i].kind = tag_of(i).empty() || upgrades::update::compare_game(now.release.tag, tag_of(i)) > 0 ? GC::kNewer : GC::kUpToDate;
    std::printf("mw3: launcher: games: %s: %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, checks_[i].words.c_str());
  }
  {
    bool any = false, answered = false;
    for (int i = 0; i < upgrades::update::game_count(); ++i) {
      if (beside_[i]) continue;
      any = true;
      answered = answered || checks_[i].kind != upgrades::update::GameCheck::kFailed;
    }
    const bool was = offline_;
    offline_ = any && !answered;
    if (offline_ != was) std::printf("mw3: launcher: %s\n", offline_ ? "offline: only the installed games listed" : "online again: every game listed");
  }
  games_check_.reset();
  offline_words();
  if (screen_ == kMain) layout();
  recheck_done();
  if (const char* k = sdlfe::family::sdl_env("LAUNCHER_GAME_INSTALL"); k && !std::exchange(game_install_pressed_, true))  // checks: a card's INSTALL or UPDATE pressed once it can be
    for (int i = 0; i < upgrades::update::game_count(); ++i)
      if (std::strcmp(k, upgrades::update::game_info(upgrades::update::game_at(i)).key) == 0) install_game(i);
}

std::vector<int> Launcher::game_updates() const {
  std::vector<int> out;
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (games_on_ && !beside_[i] && source_[i] != kNoCopy && checks_[i].kind == upgrades::update::GameCheck::kNewer) out.push_back(i);
  return out;
}

void Launcher::recheck() {
  if (rechecking_ || work_) return;
  rechecking_ = true;
  start_catalog_fetch("CHECK FOR UPDATES");  // the list too, fresh (the owner, 2026-11-27)
  status_ = "Checking for updates...", status_good_ = true;
  if (!games_check_) start_games_check();  // the start's own still out: its answer is this one's
  if (!self_check_) start_self_check();
  layout();
  recheck_done();
}

// Offline with nothing installed: the one thing the player can do, said (2026-11-27). Back online, it goes.
void Launcher::offline_words() {
  static const char* const kOffline =
      "Can't connect to the internet, and no game is installed yet.\n\nCheck your connection or firewall, then press CHECK FOR UPDATES to try again.";
  bool installed = false;
  for (int i = 0; i < upgrades::update::game_count(); ++i) installed = installed || !game_bin(i).empty();
  const std::string was = empty_words_;
  empty_words_ = offline_ && !installed ? kOffline : "";
  if (empty_words_ != was && !empty_words_.empty()) std::printf("mw3: launcher: %s\n", kOffline);
  if (offline_ && !installed && status_.rfind("Couldn't check", 0) == 0) status_.clear();  // said once, in the middle
}

void Launcher::recheck_done() {
  if (!rechecking_ || games_check_ || self_check_) return;
  rechecking_ = false;
  std::string games, unasked;
  for (int i : game_updates())
    games += (games.empty() ? "" : ", ") + std::string(upgrades::update::game_info(upgrades::update::game_at(i)).name) + " " +
             upgrades::update::game_version(checks_[i].release.tag);
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (!beside_[i] && source_[i] != kNoCopy && checks_[i].kind == upgrades::update::GameCheck::kFailed)
      unasked += (unasked.empty() ? "" : ", ") + std::string(upgrades::update::game_info(upgrades::update::game_at(i)).name);
  if (self_kind_ == upgrades::update::Verdict::kFailed) unasked = unasked.empty() ? "the launcher" : "the launcher, " + unasked;
  if (self_update_) games += (games.empty() ? "the " + sdlfe::family::get().launcher + " " : ", the " + sdlfe::family::get().launcher + " ") + upgrades::update::plain_version(self_update_->release.tag);
  if (!games.empty()) status_ = "Ready to update: " + games + ".", status_good_ = true;
  else if (unasked.empty()) status_ = "Everything is up to date.", status_good_ = true;
  else status_ = "Couldn't check " + unasked + ". Check your connection and try again.", status_good_ = false;
  offline_words();  // offline with nothing installed: that, not "up to date"
  std::printf("mw3: launcher: updates: %s\n", status_.c_str());
  if (screen_ != kMain || work_ || upd_box_ != kNoBox) return;
  layout();  // the button: UPDATE ALL (N) or CHECK FOR UPDATES; nothing opens by itself
  if (std::exchange(upd_open_after_check_, false) && update_count() > 0) open_update_box();  // a shot's (updatebox)
}

// Checks, from the run loop once the checks have answered: MW3_LAUNCHER_UPDATE_ALL presses UPDATE ALL (N), then the
// box's UPDATE ALL (MW3_LAUNCHER_UPDATE_UNTICK=key unticks that game first; MW3_LAUNCHER_UPDATE_WHEN=file waits for
// it); MW3_LAUNCHER_UPDATE_GO the same with only the launcher ticked (its own update, as before 2026-11-30).
// MW3_LAUNCHER_UPDATE_LAUNCHER presses the end's UPDATE LAUNCHER (after a failure).
void Launcher::update_hooks() {
  if (screen_ != kMain || work_ || games_check_ || self_check_ || rechecking_) return;
  const bool all = sdlfe::family::sdl_env("LAUNCHER_UPDATE_ALL"), go = sdlfe::family::sdl_env("LAUNCHER_UPDATE_GO") && self_update_;
  const char* when = sdlfe::family::sdl_env("LAUNCHER_UPDATE_WHEN");
  std::error_code ec;
  if ((all || go) && upd_box_ == kNoBox && update_count() > 0 && (!when || fs::exists(when, ec)) && !std::exchange(upd_hooked_, true)) {
    std::printf("mw3: launcher: pressed UPDATE ALL (%d)\n", update_count());
    open_update_box();
    const char* off = sdlfe::family::sdl_env("LAUNCHER_UPDATE_UNTICK");
    for (UpdateRow& r : upd_rows_)
      if ((!all && r.game >= 0) || (off && r.game >= 0 && std::strcmp(off, upgrades::update::game_info(upgrades::update::game_at(r.game)).key) == 0))
        r.ticked = false;
    layout();
    std::printf("mw3: launcher: pressed UPDATE ALL (the box's)\n");
    activate(kUpdateAll);
  }
  if (sdlfe::family::sdl_env("LAUNCHER_UPDATE_LAUNCHER") && upd_box_ == kEndBox && !upd_launcher_go_)
    for (const Button& b : buttons_)
      if (b.id == kUpdateLauncher && b.enabled) return std::printf("mw3: launcher: pressed UPDATE LAUNCHER\n"), activate(kUpdateLauncher);
}

// INSTALL ALL's next: a need, then the game, each its own DOWNLOAD. A failure or a cancel stops it there.
void Launcher::next_update() {
  while (!update_queue_.empty()) {
    const int i = update_queue_.front();
    update_queue_.erase(update_queue_.begin());
    install_game_now(i);
    if (work_) return;
  }
}

int Launcher::update_count() const { return static_cast<int>(game_updates().size()) + (self_update_ ? 1 : 0); }

// UPDATE ALL (N) pressed: the box asks which. Each game with an update, ticked unless it is running; the launcher last.
void Launcher::open_update_box() {
  using namespace upgrades::update;
  upd_rows_.clear();
  for (int i : game_updates()) {
    UpdateRow r;
    r.game = i, r.name = game_info(game_at(i)).name, r.from = game_version(tag_of(i)), r.to = game_version(checks_[i].release.tag);
    r.running = running(i), r.ticked = !r.running;
    upd_rows_.push_back(r);
  }
  if (self_update_) {
    UpdateRow r;
    r.name = sdlfe::family::get().launcher, r.from = sdlfe::own_version(), r.to = plain_version(self_update_->release.tag);
    r.from = r.from.substr(0, r.from.find('-'));  // a development build's "2.3.3-1-g2b9e90c53": its X.Y.Z
    upd_rows_.push_back(r);
  }
  if (upd_rows_.empty()) return recheck();
  upd_box_ = kAskBox, upd_launcher_go_ = false, upd_at_ = -1;
  for (const UpdateRow& r : upd_rows_)
    std::printf("mw3: launcher: update all: %s %s%s\n", r.name.c_str(), r.to.c_str(), r.running ? " (running: can't be ticked)" : "");
  layout();
}

// The box's UPDATE ALL: the ticked ones on one bar, one after another (update_next).
void Launcher::update_all_go() {
  if (upd_box_ != kAskBox || work_) return;
  std::vector<job::Part> parts;
  for (UpdateRow& r : upd_rows_) {
    if (!r.ticked || r.running) {
      r.state = UpdateRow::kLeft;
      continue;
    }
    r.state = UpdateRow::kWaiting;
    if (r.game >= 0) {
      parts.push_back(game_part(r.game, upgrades::update::game_info(upgrades::update::game_at(r.game)).name));
    } else if (self_update_) {
      const upgrades::update::Asset* a = sdlfe::self_asset(self_update_->release);
      parts.push_back({"launcher", "the launcher", a ? static_cast<uint64_t>(a->size) : 0});
    }
  }
  if (parts.empty()) return;
  upd_box_ = kRunBox;
  if (parts.size() > 1 || parts[0].key != "launcher") start_job("Updates", std::move(parts));  // the launcher alone: its own (kUpdateGo)
  update_next();
}

// The next ticked one: a game as its own UPDATE would go (skipped if it started running meanwhile); the launcher last,
// unless one failed (then it waits for UPDATE LAUNCHER). None left: how each went, and CLOSE.
void Launcher::update_next() {
  using namespace upgrades::update;
  for (size_t k = 0; k < upd_rows_.size(); ++k) {
    UpdateRow& r = upd_rows_[k];
    if (r.state != UpdateRow::kWaiting) continue;
    if (r.game < 0) {
      bool failed = false;
      for (const UpdateRow& o : upd_rows_) failed = failed || o.state == UpdateRow::kFailed;
      if ((failed && !upd_launcher_go_) || !self_update_) break;
      r.state = UpdateRow::kGoing, upd_at_ = static_cast<int>(k);
      std::printf("mw3: launcher: update all: %s %s: at work\n", r.name.c_str(), r.to.c_str());
      update_ = self_update_, read_update_notes(), activate(kUpdateGo);
      if (work_) return layout();
      r.state = UpdateRow::kFailed, r.why = "it could not start", upd_at_ = -1;
      continue;
    }
    const std::string key = std::string("game:") + game_info(game_at(r.game)).key;
    if (running(r.game) || checks_[r.game].kind != GameCheck::kNewer) {  // started meanwhile; updated meanwhile
      r.state = UpdateRow::kSkipped, r.why = running(r.game) ? "it's running" : "it's up to date already";
      if (job_ && job_->has(key)) job_->drop(key, r.why);
      std::printf("mw3: launcher: update all: %s %s: %s\n", r.name.c_str(), r.to.c_str(), update_words(r).c_str());
      continue;
    }
    if (bg_game_ && bg_game_->game == r.game) {  // coming in the background already (BT-136): waited for (update_bg_row)
      if (!bg_game_->held) {
        r.state = UpdateRow::kGoing, upd_at_ = static_cast<int>(k), upd_bg_ = true;
        std::printf("mw3: launcher: update all: %s %s: updating in the background: waited for\n", r.name.c_str(), r.to.c_str());
        return layout();
      }
      r.state = UpdateRow::kSkipped, r.why = "it updates once it's closed";
      if (job_ && job_->has(key)) job_->drop(key, r.why);
      std::printf("mw3: launcher: update all: %s %s: %s\n", r.name.c_str(), r.to.c_str(), update_words(r).c_str());
      continue;
    }
    r.state = UpdateRow::kGoing, upd_at_ = static_cast<int>(k);
    std::printf("mw3: launcher: update all: %s %s: at work\n", r.name.c_str(), r.to.c_str());
    install_game_now(r.game);
    if (work_) return layout();
    r.state = UpdateRow::kFailed, r.why = "it could not start", upd_at_ = -1;
    if (job_ && job_->has(key)) job_->drop(key, r.why);
  }
  upd_box_ = kEndBox, upd_at_ = -1;
  std::string said;
  for (const UpdateRow& r : upd_rows_) said += (said.empty() ? "" : "; ") + r.name + " " + r.to + ": " + update_words(r);
  std::printf("mw3: launcher: update all: ended: %s\n", said.c_str());
  layout();
}

// The row waiting for its game's background update (run loop): done with it; or, when that failed or now waits for the
// game to be closed, taken up again (update_next: the game's own UPDATE, or skipped).
void Launcher::update_bg_row() {
  if (!upd_bg_) return;
  if (upd_box_ != kRunBox || upd_at_ < 0) return void(upd_bg_ = false);
  UpdateRow& r = upd_rows_[upd_at_];
  if (bg_game_ && bg_game_->game == r.game && !bg_game_->held) return;
  upd_bg_ = false;
  if (upgrades::update::game_version(tag_of(r.game)) == r.to) {
    if (job_) job_->done(std::string("game:") + upgrades::update::game_info(upgrades::update::game_at(r.game)).key);
    return update_row_done(true, false, "");
  }
  r.state = UpdateRow::kWaiting, upd_at_ = -1;
  update_next();
}

// The row at work ended: done, failed (the job's own words) or canceled (CANCEL stops the rest too); then the next.
void Launcher::update_row_done(bool ok, bool cancelled, const std::string& why) {
  if (upd_at_ < 0 || upd_at_ >= static_cast<int>(upd_rows_.size())) return;
  UpdateRow& r = upd_rows_[upd_at_];
  upd_at_ = -1;
  std::string w = why;
  while (!w.empty() && (w.back() == '.' || w.back() == ' ')) w.pop_back();
  if (!w.empty()) w[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(w[0])));
  r.state = ok ? UpdateRow::kDone : cancelled ? UpdateRow::kSkipped : UpdateRow::kFailed;
  r.why = ok ? std::string() : cancelled ? "canceled" : w.empty() ? "it did not finish" : w;
  std::printf("mw3: launcher: update all: %s %s: %s\n", r.name.c_str(), r.to.c_str(), update_words(r).c_str());
  const std::string key = r.game < 0 ? std::string("launcher") : std::string("game:") + upgrades::update::game_info(upgrades::update::game_at(r.game)).key;
  if (!ok && job_ && job_->has(key)) job_->drop(key, r.why);
  if (cancelled)
    for (UpdateRow& o : upd_rows_)
      if (o.state == UpdateRow::kWaiting) o.state = UpdateRow::kSkipped, o.why = "canceled";
  update_next();
}

void Launcher::after_game_work(const own::Result& r) {
  if (upd_box_ == kRunBox && upd_at_ >= 0) return update_row_done(r.ok, r.cancelled, r.summary);
  if (!r.ok) update_queue_.clear();
  next_update();
}

// A row's words at its right end: what it waits for, its progress, how it ended.
std::string Launcher::update_words(const UpdateRow& r) const {
  switch (r.state) {
    case UpdateRow::kAsk: return r.running ? "running: close it to update" : r.game < 0 ? "last: it restarts" : "";
    case UpdateRow::kWaiting: return upd_box_ == kEndBox ? "not yet: it restarts" : "waiting";
    case UpdateRow::kGoing: {
      if (upd_bg_) return "updating in the background";
      if (!work_) return "starting";
      const int phase = work_->phase;
      if (phase == 1) {  // the bytes in, of the release's file
        const upgrades::update::Asset* a = r.game < 0 ? (self_update_ ? sdlfe::self_asset(self_update_->release) : nullptr) : checks_[r.game].asset();
        const uint64_t size = a && a->size > 0 ? static_cast<uint64_t>(a->size) : 0;
        return size ? "downloading " + std::to_string(std::min<uint64_t>(99, work_->got * 100 / size)) + "%" : std::string("downloading");
      }
      return phase == 0 ? "starting" : phase == 3 ? "setting up" : "checking and installing";
    }
    case UpdateRow::kDone: return "done";
    case UpdateRow::kSkipped: return "skipped: " + r.why;
    case UpdateRow::kFailed: return "failed: " + r.why;
    case UpdateRow::kLeft: return r.running ? "skipped: it's running" : "left for now";
  }
  return "";
}

const char* Launcher::update_kind(const UpdateRow& r) const {
  switch (r.state) {
    case UpdateRow::kDone: return "good";
    case UpdateRow::kFailed: return "bad";
    case UpdateRow::kGoing: return "going";
    case UpdateRow::kWaiting: return "dim";
    default: return "gray";
  }
}

std::string Launcher::game_words(int i) const {
  using C = upgrades::update::GameCheck;
  const C& c = checks_[i];
  switch (c.kind) {
    case C::kAsking: return "Checking for the newest version...";
    case C::kFailed: return "Can't reach the server:\nthe gear can install from a file";
    case C::kNoRelease: return "No download for this computer yet";
    default: {
      const upgrades::update::Asset* a = c.asset();
      return "DOWNLOAD gets " + upgrades::update::game_version(c.release.tag) + (a && a->size ? " (" + upgrades::update::size_words(a->size) + ")" : "");
    }
  }
}

// INSTALL and UPDATE: the newest release's file, downloaded, checked and put in place on the worker.
void Launcher::install_game(int i) {
  using namespace upgrades::update;
  if (i < 0 || i >= upgrades::update::game_count() || work_ || checks_[i].kind != GameCheck::kNewer) return;
  if (game_bin(i).empty() && ask_needs(i)) return;  // the games it needs first, asked (2.0.1)
  if (game_bin(i).empty()) return ask_place(i);     // a first install: where, asked (an UPDATE goes where it is)
  install_game_now(i);
}

// A DOWNLOAD whose game needs games not installed (2.0.1, "we're getting a lot of remake downloads"): the catalog's
// needs, each one the launcher can install (a release for this computer), asked once with how much may come, for
// players on metered connections. "Up to": a need's original files are counted unless its game files are known, and
// a copy its setup finds (a disc, an install) skips their download. The game's place is not asked: each goes into its
// usual folder. MW3_LAUNCHER_NEEDS_GO (checks): INSTALL ALL pressed.
std::vector<job::Part> Launcher::needs_parts(int i) const {
  using namespace upgrades::update;
  std::vector<job::Part> parts;
  for (int n : needs_missing_) {
    parts.push_back(game_part(n, catalog_game(game_at(n)).name.c_str()));
    if (need_where(n).empty()) add_original_parts(n, &parts);
  }
  if (needs_play_) return parts;  // a card's GET <GAME>: its own game is there (its files come after, auto_original)
  parts.push_back(game_part(i, catalog_game(game_at(i)).name.c_str()));
  if (!has_installed_[i]) add_original_parts(i, &parts);
  return parts;
}

// 2026-11-28 (before, a need not installable at that moment was left out unsaid): a need whose check is still
// asking is waited for ("Checking Pirate's Moon...", asked again once it answers, the run loop), and one that cannot
// be installed now is named in the question with its reason, never left out unsaid.
bool Launcher::ask_needs(int i, bool play) {
  using namespace upgrades::update;
  using GC = GameCheck;
  needs_missing_.clear(), needs_bytes_ = 0, needs_game_ = -1, needs_play_ = play;
  if (!games_on_) return false;
  const CatalogGame& e = catalog_game(game_at(i));
  auto names_of = [](const std::vector<int>& games) {
    std::string out;
    for (size_t k = 0; k < games.size(); ++k)
      out += (k == 0 ? "" : k + 1 == games.size() ? " and " : ", ") + catalog_game(game_at(games[k])).name;
    return out;
  };
  std::vector<int> asking, failed;
  std::string why;
  for (const std::string& key : e.needs) {
    Game g;
    if (!game_of_key(key, &g)) continue;
    const int n = static_cast<int>(g);
    if (n == i || beside_[n] || !game_bin(n).empty()) continue;  // there already
    if (checks_[n].kind == GC::kAsking) {
      asking.push_back(n);
      continue;
    }
    if (checks_[n].kind != GC::kNewer) {  // offline, none for this computer: said in the question
      std::string w = checks_[n].kind == GC::kFailed ? std::string("check the internet connection") : game_words(n);
      w = w.substr(0, w.find('\n'));
      if (!w.empty() && w.back() == ':') w.pop_back();
      if (!w.empty()) w[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(w[0])));
      if (why.empty()) why = w;
      std::printf("mw3: launcher: needs: %s needs %s, which cannot be installed from here now (%s)\n", e.key.c_str(), key.c_str(), w.c_str());
      failed.push_back(n);
      continue;
    }
    needs_missing_.push_back(n);
  }
  if (!asking.empty()) {
    needs_missing_.clear(), needs_wait_ = i, needs_wait_play_ = play;
    status_ = "Checking " + names_of(asking) + "...", status_good_ = true;
    std::printf("mw3: launcher: needs: %s waits for %s's check\n", e.key.c_str(), names_of(asking).c_str());
    layout();
    return true;
  }
  needs_wait_ = -1;
  if (needs_missing_.empty() && failed.empty()) return false;
  for (const job::Part& p : needs_parts(i)) needs_bytes_ += p.bytes;
  std::string text;
  if (!needs_missing_.empty()) {
    const size_t all = needs_missing_.size() + (play ? 0 : 1);
    const std::string which = play ? (needs_missing_.size() == 1 ? std::string("it") : "them")
                              : all == 2 ? std::string("both") : all == 3 ? std::string("all three") : "all " + std::to_string(all);
    text = e.name + " needs " + names_of(needs_missing_) + ". Install " + which + "? Up to " + job::mb(needs_bytes_) + ".";
  }
  if (!failed.empty()) {
    text += (text.empty() ? e.name + " needs " : std::string(" It also needs ")) + names_of(failed) + ", which can't be downloaded right now (" + why + ")";
    text += needs_missing_.empty() && !play ? ". Install " + e.name + " on its own?" : ".";
  }
  confirm_text_ = text;
  needs_game_ = i, confirm_go_ = 9, screen_ = kConfirm, status_.clear();
  std::printf("mw3: launcher: needs: %s\n", confirm_text_.c_str());
  layout();
  if (sdlfe::family::sdl_env("LAUNCHER_NEEDS_GO")) activate(kNeedsGo);
  return true;
}

// INSTALL ALL: the needs, then the game, each through install_game_now as its own DOWNLOAD (its package, then its
// original files when its setup finds none: get_original), one job for the bar. A failure or CANCEL stops the queue
// there; what is installed stays. A card's GET <GAME> (needs_play_): the needs alone, its own files after them
// (auto_original). Only needs that cannot come now (INSTALL ANYWAY): the game alone.
bool Launcher::needs_asking(int i) {
  using namespace upgrades::update;
  for (const std::string& key : catalog_game(game_at(i)).needs) {
    Game g;
    if (!game_of_key(key, &g)) continue;
    const int n = static_cast<int>(g);
    if (n != i && !beside_[n] && game_bin(n).empty() && checks_[n].kind == GameCheck::kAsking) return true;
  }
  return false;
}

void Launcher::needs_go() {
  const int i = needs_game_;
  if (i < 0 || work_) return;
  if (needs_missing_.empty()) {
    needs_game_ = -1, confirm_go_ = 0, screen_ = kMain;
    if (needs_play_) return layout();
    return ask_place(i);  // INSTALL ANYWAY: a first install on its own, its place asked as without needs
  }
  start_job(upgrades::update::catalog_game(upgrades::update::game_at(i)).name, needs_parts(i));
  update_queue_ = needs_missing_;
  if (!needs_play_) update_queue_.push_back(i);
  needs_game_ = -1, needs_missing_.clear(), confirm_go_ = 0, place_game_ = -1;
  next_update();
}

// A card's first INSTALL (2026-11-22): where the game goes, the folder shown with CHANGE FOLDER; its pilots,
// saves and settings stay in the user folder. MW3_LAUNCHER_INSTALL_TO (checks): that folder picked, then INSTALL.
void Launcher::ask_place(int i) {
  place_game_ = i, place_ = games_place_[i];
  confirm_go_ = 7, screen_ = kConfirm, status_.clear();
  layout();
  if (sdlfe::family::sdl_env("LAUNCHER_GAME_INSTALL")) {
    if (const char* to = sdlfe::family::sdl_env("LAUNCHER_INSTALL_TO"); to && *to) picked(kInstallTo, to);
    activate(kPlaceGo);
  }
}

// BT-136 (docs/launcher.md, Updates on their own): each installed game of the launcher's own with a newer release,
// one at a time, in the background; a copy elsewhere (an older launcher's, to be moved) keeps its UPDATE button.
void Launcher::auto_update_games() {
  using namespace upgrades::update;
  if (bg_game_) {
    bg_game_->busy = running(bg_game_->game);
    return;
  }
  if (!settings::on(settings::kAutoUpdateGames) || o_.write_dir.empty() || work_) return;
  if ((o_.hidden || !o_.shot.empty()) && !sdlfe::family::sdl_env("GAMES_AUTO_UPDATE")) return;  // checks: MW3_GAMES_AUTO_UPDATE
  for (int i = 0; i < game_count(); ++i) {
    if (auto_tried_[i] || checks_[i].kind != GameCheck::kNewer || source_[i] != kOwnCopy || !has_installed_[i]) continue;
    const Game g = game_at(i);
    const std::string root = new_place(i);
    auto_tried_[i] = true;
    if (root.empty() || sdlfe::games::copy_dir(game_root(i), g) != root) {  // a move first: its UPDATE does that
      std::printf("mw3: launcher: games: %s: not updated in the background: its copy moves into %s with its UPDATE\n", game_info(g).key, root.c_str());
      continue;
    }
    auto b = std::make_unique<BgGame>();
    b->game = i, b->from = tag_of(i), b->to = checks_[i].release.tag;
    b->asks = kit_known_[i] && kit_status_[i].update >= rekit::kServedUpdateLauncherCopy;
    b->busy = running(i);
    const Release r = checks_[i].release;
    const std::string bin = game_bin(i), prog = bin;
    const std::vector<std::string> more = b->asks ? status_args(i) : std::vector<std::string>();
    const int wait = update_wait_seconds();
    std::printf("mw3: launcher: games: %s: %s downloads in the background (%s)\n", game_info(g).key, r.tag.c_str(),
                b->asks ? "the game updates itself once it is closed" : "put in place once it is closed");
    BgGame* p = b.get();
    // Free: no run of the launcher's, no copy of its program running anywhere; asked every half second until it is.
    const auto free_to_put = [p, prog, root, g] {
      for (;;) {
        if (p->stop) return false;
        if (!sdlfe::games::installed(root, g, nullptr, nullptr)) return p->gone = true, false;
        if (!p->busy && (prog.empty() || !sdlfe::program_running(prog))) return p->held = false, true;
        if (!p->held.exchange(true)) std::printf("mw3: launcher: games: %s: its update waits for the game to be closed\n", game_info(g).key);
        SDL_Delay(500);
      }
    };
    p->th = std::thread([p, g, r, root, bin, more, wait, free_to_put] {
      const auto progress = [p](double, const std::string&) { return !p->stop; };
      if (p->asks) {  // update 2 (BT-99): the game's own --update --to once it is closed, from the launcher's download (BT-151)
        const auto got = sdlfe::games::fetch_update_file(g, r, progress);
        std::vector<std::string> with = more;
        for (const std::string& a : got->args()) with.push_back(a);
        if (got->cancelled || !free_to_put()) p->result.cancelled = true, p->result.words = "the launcher closed first";
        else p->result = sdlfe::games::ask_update(bin, g, r.tag, with, [p](double, const std::string&) { return !p->stop || p->see_out; }, wait);
      } else {
        p->result = sdlfe::games::install_release(root, g, r, progress, nullptr, true, free_to_put);
      }
      p->result.game = g;
      if (p->gone) p->result.words = "the game has gone, so nothing was put in place";
      p->done = true;
    });
    bg_game_ = std::move(b);
    return;
  }
}

void Launcher::take_bg_game() {
  using namespace upgrades::update;
  if (!bg_game_ || !bg_game_->done) return;
  bg_game_->th.join();
  const std::unique_ptr<BgGame> b = std::move(bg_game_);
  const int i = b->game;
  const sdlfe::games::Done& d = b->result;
  std::printf("mw3: launcher: games: %s: background update: %s\n", game_info(game_at(i)).key, d.words.c_str());
  if (!d.ok) return;
  if (b->asks) resolve_game(i, true);  // the game counted itself
  else {
    const int was = std::exchange(work_game_, i);  // as its own UPDATE's: its folder kept, never a file's
    game_installed(d);
    work_game_ = was;
    count_update("update", game_info(game_at(i)).key, game_version(b->from), game_version(b->to), d.github ? "github" : "mirror");
  }
  if (status_.empty() || status_good_) status_ = std::string(game_info(game_at(i)).name) + " is updated to " + game_version(b->to) + ".", status_good_ = true;
  if (screen_ == kMain) layout();
}

void Launcher::install_game_now(int i) {
  using namespace upgrades::update;
  if (i < 0 || i >= upgrades::update::game_count() || work_ || checks_[i].kind != GameCheck::kNewer) return;
  if (bg_game_ && bg_game_->game == i) {  // BT-136: its update is already coming in the background
    status_ = std::string(game_info(game_at(i)).name) + " is updating in the background.", status_good_ = true;
    return layout();
  }
  if (running(i)) {  // never under a running game; begun when it exits (the run loop)
    update_after_[i] = true;
    status_ = runs_[i].name + " updates when it closes.", status_good_ = true;
    std::printf("mw3: launcher: %s\n", status_.c_str());
    return layout();
  }
  const Game g = upgrades::update::game_at(i);
  const bool update = !game_bin(i).empty();
  // A linked copy (its Setup's, one the player unpacked) whose status says it answers --update (re-setup-kit G3,
  // 2026-11-28): updated in place by the game itself, which checks the tag and counts it; else, as before, the
  // release goes into the launcher's folder and takes over from it.
  // Its own copy too when the game takes those (BT-99, "update": 2): the game rewrites the launcher's record.
  const bool asks = update && kit_known_[i] &&
                    (source_[i] == kLinked ? kit_status_[i].update >= rekit::kServedUpdate
                                           : source_[i] == kOwnCopy && kit_status_[i].update >= rekit::kServedUpdateLauncherCopy);
  asked_update_ = asks;
  work_ = std::make_unique<Work>();
  work_->kind = Work::kGameInstall;
  auto done = game_done_ = std::make_shared<sdlfe::games::Done>();
  const Release r = checks_[i].release;
  count_kind_ = asks ? "" : update ? "update" : "install";  // a --update the game counts itself
  count_from_ = update && !asks ? tag_of(i) : std::string(), count_to_ = asks ? std::string() : r.tag;
  if (std::string& was = seen(game_info(g).key); update && was.empty() && !tag_of(i).empty()) was = tag_of(i), write_seen();  // WHAT'S NEW lands after it
  // Into the game's folder L (2026-11-28): the picked one, else the family folder's. An older launcher's copy elsewhere
  // (<games>/<key>, <L>/<key>) is updated where it is only while L can't take the new one; else it goes once the new
  // copy in L answers (finish_move).
  std::string root = place_game_ == i ? (place_.empty() ? family_[i] : place_) : new_place(i), why, older;
  bool folder = !root.empty();
  if (has_installed_[i] && !asks) {
    if (const std::string at = sdlfe::games::copy_dir(game_root(i), g); at != root) {
      if (folder && sdlfe::games::can_place(root, g, &why)) {
        older = at;
        std::printf("mw3: launcher: games: %s: the update goes into %s; the copy at %s then goes\n", game_info(g).key, root.c_str(), at.c_str());
      } else {
        std::printf("mw3: launcher: games: %s: %s, so the update stays in %s\n", game_info(g).key, folder ? why.c_str() : "no game's folder", at.c_str());
        root = game_root(i), folder = sdlfe::games::copy_dir(root, g) == root;
      }
    }
  }
  if (root.empty()) root = games_root_, folder = false;
  work_game_ = i;
  std::string title = std::string(update ? "UPDATING " : "DOWNLOADING ") + game_info(g).name;
  for (char& ch : title) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  if (!job_ || !job_->has(std::string("game:") + game_info(g).key)) {  // its own press (not UPDATE ALL's): the game, then its original files
    std::vector<job::Part> parts{game_part(i, update ? "the update" : "the game")};
    if (!update && !has_installed_[i]) add_original_parts(i, &parts);
    start_job(game_info(g).name, std::move(parts));
  }
  work_->job_key = std::string("game:") + game_info(g).key;
  Work* w = work_.get();
  const std::string bin = asks ? game_bin(i) : std::string();
  const std::vector<std::string> more = asks ? status_args(i) : std::vector<std::string>();
  if (asks) std::printf("mw3: launcher: games: %s: the %s copy updates itself (its status serves --update)\n", game_info(g).key,
                       source_[i] == kLinked ? "linked" : "launcher's");
  work_->start(title, [done, g, r, root, w, asks, bin, more, folder, older, point = repoint(i)](const own::ProgressFn& f) {
    const sdlfe::games::Meter m = w->meter();
    const auto progress = [&](double x, const std::string& words) { return f(own::Progress{words, x, ""}); };
    if (asks) {  // from the launcher's download (BT-151)
      const auto got = sdlfe::games::fetch_update_file(g, r, [&](double x, const std::string& words) { return progress(x * 0.5, words); });
      std::vector<std::string> with = more;
      for (const std::string& a : got->args()) with.push_back(a);
      if (got->cancelled) done->cancelled = true, done->words = "Canceled.";
      else *done = sdlfe::games::ask_update(bin, g, r.tag, with, progress, update_wait_seconds());
    } else {
      *done = sdlfe::games::install_release(root, g, r, progress, &m, folder);
    }
    if (done->ok && !older.empty()) done->moved = sdlfe::games::finish_move(root, g, older, point);
    own::Result res;
    res.ok = done->ok, res.cancelled = done->cancelled, res.summary = done->words;
    return res;
  });
  screen_ = upd_box_ == kRunBox ? kMain : kWorking, layout();  // UPDATE ALL's: its box shows it
}

void Launcher::install_file_go() {
  if (work_ || install_file_.empty()) return;
  if (locate_game_ >= 0 && !place_file_) {  // BT-117: the page's LOCATE: its folder asked first (confirm 7, INSTALL)
    place_game_ = locate_game_, place_ = games_place_[locate_game_], place_file_ = true;
    confirm_go_ = 7, screen_ = kConfirm, status_.clear();
    layout();
    if (const char* to = sdlfe::family::sdl_env("LAUNCHER_INSTALL_TO"); to && *to) picked(kInstallTo, to), activate(kPlaceGo);  // checks
    return;
  }
  confirm_go_ = 0, work_game_ = -1, count_from_.clear(), count_to_.clear(), count_kind_ = "file";  // counted once installed: its game known then
  work_ = std::make_unique<Work>();
  work_->kind = Work::kGameInstall;
  auto done = game_done_ = std::make_shared<sdlfe::games::Done>();
  const std::string root = games_root_, file = install_file_, sha = file_check_ ? file_check_->sha256 : std::string();
  std::vector<std::string> folders(std::begin(family_), std::end(family_));  // each game's L: the file says which game
  // BT-117: the folder LOCATE's install was given, for its page's game; unpacked inside it (one disk for the move)
  std::string stage;
  if (place_file_ && place_game_ >= 0 && !place_.empty()) folders[static_cast<size_t>(place_game_)] = stage = place_;
  work_->start("INSTALLING FROM A FILE", [done, root, file, sha, folders, stage, bg = stop_bg_game(-1)](const own::ProgressFn& f) {
    if (bg && !bg->end(f)) {  // the file may be the same game's (BT-174)
      own::Result res;
      return done->cancelled = res.cancelled = true, res.summary = done->words = "Canceled. Nothing was installed.", res;
    }
    const auto folder_of = [&](upgrades::update::Game g) { return folders[static_cast<size_t>(g)]; };
    *done = sdlfe::games::install_file(root, folder_of, file, sha, [&](double x, const std::string& w) { return f(own::Progress{w, x, ""}); }, stage);
    own::Result res;
    res.ok = done->ok, res.cancelled = done->cancelled, res.summary = done->words;
    return res;
  });
  screen_ = kWorking, layout();
}

// An older copy's move into L done or not (finish_move): said in the log; its game files moved, the game's install=
// (and the launcher's pm_install=) follow them.
void Launcher::finish_move(int i, const sdlfe::games::Moved& m) {
  std::printf("mw3: launcher: games: %s: %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, m.words.c_str());
}

// The game's install= (MechWarrior 3's and Pirate's Moon's mw3.cfg, the launcher's pm_install=) following its game
// files carried into L, before the older copy goes.
sdlfe::games::Repoint Launcher::repoint(int i) {
  std::vector<std::string> cfgs = {(fs::path(o_.write_dir) / "mw3.cfg").string()};
  if (i == 1 && !pm_wd().empty()) cfgs.push_back((fs::path(pm_wd()) / "mw3.cfg").string());
  return [cfgs](const std::string& from, const std::string& to) {
    for (const std::string& c : cfgs) rekit::data_folder::retarget_config(c, {{from, to}});
  };
}

// An installed game in use at once: its program, version and card.
void Launcher::game_installed(const sdlfe::games::Done& d) {
  using namespace upgrades::update;
  const int i = static_cast<int>(d.game);
  original_state_changed(i);
  const std::string key = std::string("games_") + game_info(d.game).key;
  if (place_game_ == i && (work_game_ == i || place_file_)) {  // a card's INSTALL (or LOCATE's file): its folder kept
    games_place_[i] = place_, own::save_config_value(o_.write_dir, key, place_);
  } else if (work_game_ < 0 && !games_place_[i].empty()) {  // INSTALL FROM A DOWNLOADED FILE: into the games folder, now the one in use
    games_place_[i].clear(), own::save_config_value(o_.write_dir, key, "");
  }
  place_game_ = -1, place_file_ = false, locate_game_ = -1;
  std::string prog;
  has_installed_[i] = sdlfe::games::installed(game_root(i), d.game, &installed_[i], &prog);
  if (has_installed_[i]) catalog::keep(o_.write_dir, game_info(d.game).key);  // its entry kept should a catalog drop it
  if (!d.moved.words.empty()) finish_move(i, d.moved);
  if (has_installed_[i] && sdlfe::games::copy_dir(game_root(i), d.game) == game_root(i)) {  // in its folder L (2026-11-28)
    sdlfe::games::record_family_root(game_root(i), o_.hidden);
    if (work_game_ < 0)  // from a file: an older launcher's copy in the games folder goes as an UPDATE's would
      if (const std::string older = sdlfe::games::copy_dir(games_root_, d.game); games_place_[i].empty() && older != games_root_)
        finish_move(i, sdlfe::games::finish_move(game_root(i), d.game, older, repoint(i)));
  }
  if (beside_[i]) {
    status_ += " This package's own copy beside the launcher is still the one PLAY starts.";
  } else if (has_installed_[i]) {
    game_bin(i) = prog, source_[i] = kOwnCopy;
    if (i == 0) mw3_program_ = program_version(prog);
    if (i == 1) pm_program_ = program_version(prog), find_pm(), pm_refresh();
    if (i == 2) find_mw1(), mw1_program_ = program_version(mw1_exe_);
    if (kit_game(i)) kit_refresh(i);
  }
  GameCheck& c = checks_[i];
  if (c.kind == GameCheck::kNewer && has_installed_[i] && compare_game(c.release.tag, installed_[i].tag) <= 0) c.kind = GameCheck::kUpToDate;
  std::printf("mw3: launcher: games: %s now %s at %s\n", game_info(d.game).key, installed_[i].tag.c_str(), prog.c_str());
}

// A game just installed whose catalog entry lists its original files (2026-11-26, docs/launcher.md, Games on demand)
// and whose status says it lacks them: they are fetched and handed to its own setup at once (the DOWNLOAD press is the
// player's say; no question), its progress and CANCEL on the work screen; or on its card when auto_original found
// them missing (2.3.0: an UPDATE, a linked copy, a game set up outside the launcher). False: nothing to do, or it cannot be
// (said in the log), and the launcher goes on as before.
bool Launcher::get_original(int i) {
  using namespace upgrades::update;
  if (i < 0 || i >= game_count() || game_bin(i).empty()) return false;
  const CatalogGame& e = catalog_game(game_at(i));
  if (e.original.empty() && e.compact.empty()) return false;
  if (catalog_start_wait_) {  // a cached catalog may still list sources the live one no longer does
    std::printf("mw3: launcher: original: %s: not fetched yet: the start's catalog fetch has not finished\n", e.key.c_str());
    return false;
  }
  rekit::Status s;
  std::string why;
  if (original_auto_ && kit_known_[i]) {
    s = kit_status_[i];  // just read (auto_original): nothing asked on this thread, the window never waits
  } else if (!sdlfe::games::kit_status(game_bin(i), &s, status_args(i), 10, &why)) {
    std::printf("mw3: launcher: original: %s: not fetched: its status did not answer (%s)\n", e.key.c_str(), why.c_str());
    return job_drop(i, e.name + " did not say whether it has its game files: GAME FILES on its page finds them"), false;
  }
  kit_status_[i] = s, kit_known_[i] = true;  // kept: a game installed this run has its card follow it (GET GAME FILES)
  if (s.state != rekit::Status::kMissing) {  // ready, or some there (incomplete): its own GAME FILES, never replaced unasked
    std::printf("mw3: launcher: original: %s: not fetched: it has its game files\n", e.key.c_str());
    return job_drop(i, e.name + " has its game files already: nothing more to download"), false;
  }
  if (s.setup < rekit::kServedSetup) {
    std::printf("mw3: launcher: original: %s: not fetched: its setup is not one the launcher drives\n", e.key.c_str());
    return job_drop(i, e.name + " sets its game files up itself: GAME FILES on its page"), false;
  }
  const std::vector<CatalogGame::Original> sources = original_sources(e, s.version);
  if (sources.empty()) {
    std::printf("mw3: launcher: original: %s: not fetched: its compact copies need a newer game than %s\n", e.key.c_str(), s.version.c_str());
    return job_drop(i, e.name + " needs updating before its game files can be downloaded"), false;
  }
  std::printf("mw3: launcher: original: %s: getting its original game files (%d sources: %d original, %d compact)%s\n", e.key.c_str(),
              static_cast<int>(sources.size()), static_cast<int>(e.original.size()), static_cast<int>(sources.size() - e.original.size()),
              original_auto_ ? ", on its card" : "");
  original_tried_[i] = true, original_failed_[i].clear();
  if (!job_ || !job_->has("original:" + e.key)) {  // not part of a DOWNLOAD's job: a bar of its own
    std::vector<job::Part> parts;
    add_original_parts(i, &parts);
    start_job(e.name, std::move(parts));
  }
  work_ = std::make_unique<Work>();
  work_->kind = Work::kOriginal;
  work_game_ = i;
  auto done = game_done_ = std::make_shared<sdlfe::games::Done>();
  done->game = game_at(i);
  const std::string bin = game_bin(i), folder = files_place_[i].empty() ? games_place_[i] : files_place_[i];  // BT-117: as asked
  const std::vector<std::string> more = status_args(i);
  work_->job_key = "original:" + e.key, work_->setup_key = "setup:" + e.key;
  Work* w = work_.get();
  const int search = settings::whole(settings::kSearchSeconds);  // the player's own copy looked for first, as FIND does
  const bool shared = s.setup >= sdlfe::games::kServedShared;  // only a game that says it answers --shared is asked it
  if (!shared) std::printf("mw3: launcher: original: %s: --shared not asked: its setup (%d) does not serve it\n", e.key.c_str(), s.setup);
  work_->start("GETTING THE ORIGINAL GAME FILES", [done, bin, sources, more, folder, w, search, shared](const own::ProgressFn& f) {
    const upgrades::update::Game g = done->game;
    const sdlfe::games::Meter m = w->meter();
    *done = sdlfe::games::get_original(bin, sources, more, folder, [&](double x, const std::string& words) { return f(own::Progress{words, x, ""}); }, &m,
                                       search, shared);
    done->game = g;
    own::Result res;
    res.ok = done->ok, res.cancelled = done->cancelled, res.summary = done->words;
    return res;
  });
  if (!original_auto_) screen_ = kWorking;
  layout();
  return true;
}

// The game the files screen is for: a kit game's, else MechWarrior 3's or Pirate's Moon's (-1: none).
int Launcher::setup_game() const {
  if (screen_ != kSetupScreen || o_.setup_only) return -1;
  if (kit_files_ >= 0) return kit_files_;
  return from_files_ ? (files_pm_ ? 1 : 0) : -1;
}

// What stops a card's PLAY (2026-11-28, 2.3.0; docs/launcher.md, A blocked card): the games it needs (the catalog's
// order) not installed (GET <GAME>) or with no game files (SET UP <GAME>), then its own game files missing where the
// catalog lists a source or their download failed (GET GAME FILES). The first names the button; the tip lists all.
Launcher::Blocked Launcher::blocked(int i) {
  using namespace upgrades::update;
  Blocked b;
  if (i < 0 || i >= game_count() || game_bin(i).empty()) return b;
  auto upper = [](std::string n) {
    for (char& ch : n) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return n;
  };
  std::vector<int> needs;
  for (const std::string& key : catalog_game(game_at(i)).needs)
    if (Game g; game_of_key(key, &g) && static_cast<int>(g) != i) needs.push_back(static_cast<int>(g));
  std::sort(needs.begin(), needs.end());
  std::vector<std::string> missing;
  for (int n : needs) {
    const std::string name = catalog_game(game_at(n)).name, label = upper(name);
    if (game_bin(n).empty() && !beside_[n]) {
      missing.push_back(name);
      if (!b.id) b.id = kFixGet + n, b.label = "GET " + label;
    } else if (need_where(n).empty()) {
      missing.push_back(name + "'s game files");
      if (!b.id) b.id = kFixSetUp + n, b.label = "SET UP " + label;
    }
  }
  if (kit_known_[i] && kit_status_[i].state == rekit::Status::kMissing && (can_fetch_original(i) || !original_failed_[i].empty())) {
    missing.push_back(i == 2 ? std::string("MechWarrior (1989)'s game files") : "its game files");
    if (!b.id) b.id = kFixFiles + i, b.label = "GET GAME FILES";
  }
  for (size_t k = 0; k < missing.size(); ++k) b.tip += (k ? ", " : "Missing: ") + missing[k];
  return b;
}

bool Launcher::can_fetch_original(int i) const {
  using namespace upgrades::update;
  if (i < 0 || i >= game_count() || !kit_known_[i]) return false;
  const CatalogGame& e = catalog_game(game_at(i));
  return (!e.original.empty() || !e.compact.empty()) && kit_status_[i].setup >= rekit::kServedSetup &&
         !original_sources(e, kit_status_[i].version).empty();
}

void Launcher::original_state_changed(int i) {
  if (i < 0 || i >= upgrades::update::kMaxGames) return;
  original_tried_[i] = false, original_failed_[i].clear();
}

// Run from the run loop when nothing else is going on: the first installed game whose status says its original files
// are missing and whose catalog lists a source gets them, on its card. A check run (hidden, a shot) only with
// MW3_LAUNCHER_AUTO_ORIGINAL=1 (checks) or a live check, so no other check fetches anything it did not ask for.
bool Launcher::auto_original() {
  if (catalog_start_wait_) return false;
  if (work_ || screen_ != kMain || !games_on_ || asking_ || ask_pending_ || upd_box_ != kNoBox || !update_queue_.empty()) return false;
  if ((o_.hidden || !o_.shot.empty()) && !sdlfe::family::sdl_env("LAUNCHER_AUTO_ORIGINAL") && !live_check()) return false;
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (original_tried_[i] || game_bin(i).empty() || running(i) || checking(i) || !kit_known_[i]) continue;
    if (kit_status_[i].state != rekit::Status::kMissing || !can_fetch_original(i)) continue;
    original_auto_ = true;
    std::printf("mw3: launcher: original: %s: its game files are missing: fetched without a press\n",
                upgrades::update::game_info(upgrades::update::game_at(i)).key);
    if (get_original(i)) return true;
    original_auto_ = false, original_tried_[i] = true;
  }
  return false;
}

// Its original files in: in use as a PICK A FILE's would be. Not: the game installed as before, GAME FILES for them.
void Launcher::got_original(const own::Result& r) {
  using namespace upgrades::update;
  const int i = game_done_ ? static_cast<int>(game_done_->game) : work_game_;
  const std::string name = game_info(game_at(i)).name, key = game_info(game_at(i)).key;
  const std::string where = game_done_ ? game_done_->where : std::string();
  status_fresh_[i] = false;
  screen_ = kMain;
  original_auto_ = false, original_panel_ = -1;
  if (!r.ok) {
    if (r.cancelled) update_queue_.clear();  // CANCEL: a DOWNLOAD's needs stop here (2.0.1)
    // Kept until the player acts or the next start (the card's GET GAME FILES opens its files screen with RETRY).
    std::string said = r.summary;  // plain words (get_original's failure_words, the kit's own); the details logged
    while (!said.empty() && (said.back() == '.' || said.back() == ' ')) said.pop_back();
    original_failed_[i] = r.cancelled ? "Getting the game files was canceled" : said;
    std::printf("mw3: launcher: original: %s: not set up: %s\n", key.c_str(), r.summary.c_str());
    if (!said.empty()) said[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(said[0])));
    status_ = name + " is installed. " +
              (r.cancelled ? std::string("Getting its original game files was canceled") : "Its original game files could not be fetched: " + said) +
              ". GET GAME FILES on its card tries again, or finds your own copy.";
    status_good_ = r.cancelled;
    std::printf("mw3: launcher: %s\n", status_.c_str());
  } else {
    std::printf("mw3: launcher: original: %s: set up at %s\n", key.c_str(), where.c_str());
    save_files_from(key, game_done_ ? game_done_->from : std::string(), where);
    status_ = r.summary.empty() ? name + "'s original game files are in." : r.summary, status_good_ = true;
    if (i == 0 && !where.empty()) {
      own::save_install(o_.write_dir, where), o_.cfg_install = where;
      find_install();
      if (install_.ok) return use_install(install_.dir, install_.version, status_), next_update();  // a DOWNLOAD's needs go on
    } else if (i == 1 && !where.empty()) {
      return use_pm(where, status_), next_update();
    } else {
      kit_refresh(i);
    }
  }
  layout();
  next_update();
}

// MW1's card (docs/launcher.md, The cards): MechWarrior 1 Remake's `mw1` beside ours. Its MechWarrior (1989) is its
// own setup's (b5: its status's where, the launcher's screens through its served setup); an older Remake's is
// mw3.cfg's mw1_game=, taken as it is (the launcher's own finder went with the raw port, b5). Its status is asked with
// MechWarrior 3's and Pirate's Moon's copies, so it is asked after they are found.
// At the start its status is asked on its own thread (its panel "checking"): the first frame does not wait for it.
void Launcher::find_mw1(bool start) {
  mw1_remake_ = !o_.bins[kMw1At].empty();
  if (!mw1_remake_) return;
  mw1_exe_ = o_.bins[kMw1At];
  std::printf("mw3: launcher: MechWarrior 1 at %s\n", mw1_exe_.c_str());
  if (start) ask_later(2);
  else kit_refresh(2);
}

std::string Launcher::files_out() {
  if (kit_files_ >= 0 && files_into_.empty()) return kit_found_ ? kit_found_->into : "";
  return (fs::path(files_into_.empty() ? files_wd() : files_into_) / "install").make_preferred().string();
}

// "Use these game files?": what was found, and where it goes (its own line, CHANGE FOLDER beside INSTALL).
void Launcher::files_confirm_text() {
  confirm_text_ = files_words_ + " Your own files are only read, and may be deleted afterwards.";
  confirm_into_ = files_out();
  std::printf("mw3: launcher: game files into %s\n", confirm_into_.c_str());
}

// Pirate's Moon: its folder as last picked, while it still holds the game;
// else the places it may be installed (sdlfe::install_candidates: its
// registry key, the usual folders, Wine, Proton and Lutris prefixes, the
// Mac's bottles), each read by map_source so an MW3 folder is never taken,
// the one found saved to mw3.cfg as pm_install= (docs/launcher.md).
// Pirate's Moon's copy from its status (b2), as find_pm_older took it: the one ready, offered when its search found it;
// mw3.cfg's pm_install= follows ours. A copy only pm_install= names (mw3pm's own mw3.cfg says nothing of it) is still
// looked at as before.
void Launcher::find_pm() {
  if (o_.bins[kPmAt].empty() && !o_.pm) return;
  status_refresh(1);
  const rekit::Status& s = kit_status_[1];
  const bool ready = s.state == rekit::Status::kReady && !s.where.empty();
  if (!status_for(1) || (!ready && !o_.cfg_pm_install.empty())) return find_pm_older();
  pm_found_.clear();
  if (!ready) {
    std::printf("mw3: launcher: no Pirate's Moon install found\n");
    return;
  }
  if (s.note == "found by the search, not set up yet") {
    pm_found_ = s.where;
    std::printf("mw3: launcher: Pirate's Moon found at %s: offered, not taken\n", s.where.c_str());
    return;
  }
  pm_dir_ = s.where;
  std::error_code ec;
  if (o_.cfg_pm_install.empty() || !fs::equivalent(o_.cfg_pm_install, s.where, ec)) {
    if (!o_.cfg_pm_install.empty())
      std::printf("mw3: launcher: Pirate's Moon in our folder %s, not %s: ours in use\n", s.where.c_str(), o_.cfg_pm_install.c_str());
    if (!o_.pm) own::save_config_value(o_.write_dir, "pm_install", s.where);
  }
  std::printf("mw3: launcher: Pirate's Moon at %s: ready\n", pm_dir_.c_str());
}

// b6, the launcher alone: an older Pirate's Moon (no "setup": 1), or a served one that names none while mw3.cfg's
// pm_install= does: its status's copy when ready, else pm_install=, not checked here.
void Launcher::find_pm_older() {
  pm_found_.clear();
  std::error_code ec;
  const rekit::Status& s = kit_status_[1];
  std::string dir = kit_known_[1] && s.state == rekit::Status::kReady ? s.where : std::string();
  // Our own copy first (2026-11-24, issue #10's rule): one in Pirate's Moon's own folder over an older pm_install=.
  const std::string ours = (fs::path(pm_wd()) / "install").string();
  if (dir.empty() && !own::any_case(ours, "Mech3.exe").empty()) {
    dir = ours;
    if (!o_.cfg_pm_install.empty() && !fs::equivalent(o_.cfg_pm_install, ours, ec))
      std::printf("mw3: launcher: Pirate's Moon in our folder %s, not %s: ours in use\n", ours.c_str(), o_.cfg_pm_install.c_str());
    if (!o_.pm && (o_.cfg_pm_install.empty() || !fs::equivalent(o_.cfg_pm_install, ours, ec)))
      own::save_config_value(o_.write_dir, "pm_install", ours);
  }
  if (dir.empty() && !o_.cfg_pm_install.empty() && fs::is_directory(o_.cfg_pm_install, ec)) dir = o_.cfg_pm_install;
  if (dir.empty()) {
    std::printf("mw3: launcher: no Pirate's Moon install found\n");
    return;
  }
  pm_dir_ = dir;
  std::printf("mw3: launcher: Pirate's Moon at %s (not checked here)\n", pm_dir_.c_str());
}

// MechWarrior 1 Remake (mw1/src/mw1_main.cpp), this window hidden until it exits. One that serves its setup is given
// the games it needs as the kit has it (--with, b5: its MechWarrior (1989) is its own, kept in its mw1.cfg); an older
// one the three installs as before. Both take this start's choices (its status's play: 1) and --no-launcher.
void Launcher::run_mw1_remake() {
  std::vector<std::string> args = {mw1_exe_};
  if (mw1_served()) {
    for (const std::string& a : with_args(2)) args.push_back(a);
  } else {
    for (const char* a : {"--install", pm_dir_.c_str(), "--mw3-install", install_.dir.c_str(), "--mw1-game", mw1_game_.c_str()}) args.push_back(a);
  }
  args.push_back("--no-launcher");
  args.insert(args.end(), o_.pm_args.begin(), o_.pm_args.end());
  std::vector<const char*> raw;
  for (const std::string& a : args) raw.push_back(a.c_str());
  raw.push_back(nullptr);
  if (running(2)) return;
  SDL_Process* p = nullptr;
  {
    const SDL_PropertiesID props = SDL_CreateProperties();  // SDL_CreateProcess(raw, false), with its environment
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, raw.data());
    const sdlfe::ChildEnv own(props, args.front(), say_update(kMw1At));
    p = sdlfe::create_process(props);
    SDL_DestroyProperties(props);
  }
  if (!p) {
    status_ = std::string("MechWarrior 1 did not start: ") + SDL_GetError(), status_good_ = false;
    std::printf("mw3: launcher: %s\n", status_.c_str());
    return;
  }
  std::printf("mw3: launcher: MechWarrior 1 started\n");
  track(2, p, "MechWarrior 1", true);  // its status read again when it exits: what it did to its files (b5)
  report_play(2);
}

// An older Remake (no served setup) with no MechWarrior (1989) kept: only the launcher's finder gave it one, and that
// went in b5. Its update is the way on: UPDATE when one is known, else said (CHECK FOR UPDATES finds it).
void Launcher::mw1_too_old() {
  using GC = upgrades::update::GameCheck;
  std::printf("mw3: launcher: MechWarrior 1 Remake %s cannot be given its MechWarrior (1989): %s\n",
              mw1_program_.empty() ? "(unknown)" : mw1_program_.c_str(), checks_[2].kind == GC::kNewer ? "its update offered" : "said");
  if (games_on_ && checks_[2].kind == GC::kNewer && !work_) return install_game(2);
  status_ = "This MechWarrior 1 Remake is older than the launcher: update it to set up your MechWarrior (1989).";
  status_good_ = false;
  layout();
}

// MechWarrior 3 or Pirate's Moon whose program does not serve its setup ("setup": 1), in the launcher alone (b6):
// the launcher no longer finds or copies its game files itself; its update does. UPDATE when one is known, else said.
void Launcher::older_game(int i, int play) {
  if (!kit_known_[i]) return not_answered(i, play);  // its status unknown: not older (mech1-remake-re #2)
  using GC = upgrades::update::GameCheck;
  const std::string name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  std::printf("mw3: launcher: %s does not set up its game files here: %s\n", name.c_str(),
              checks_[i].kind == GC::kNewer ? "its update offered" : "said");
  if (games_on_ && checks_[i].kind == GC::kNewer && !work_) return install_game(i);
  status_ = "This " + name + " is older than the launcher: update it to set up its game files.";
  status_good_ = false, screen_ = kMain;
  layout();
}

// A game's --status (rekit/status.h): a kit game's for its card; MechWarrior 3's and Pirate's Moon's for their panels
// (b2), with the user folder the launcher knows for each. At the start (starting_) only asked, on its own thread:
// status_collect takes the answers.
namespace {
const char kNotOurs[] = "not asked: its program file carries no version of ours";
// An ask's limit: the settings' (10 s where the launcher waits on it, 30 s on its own thread); MW3_STATUS_SECONDS
// (checks) for both.
int status_seconds(settings::Id which) {
  const char* env = sdlfe::family::sdl_env("STATUS_SECONDS");
  return env && std::atoi(env) > 0 ? std::atoi(env) : settings::whole(which);
}
}  // namespace

void Launcher::kit_refresh(int i) {
  if (checking(i)) return;  // being asked on its thread: its answer comes in asks_collect
  kit_known_[i] = false, status_fresh_[i] = false;
  kit_why_[i].clear();
  if ((!kit_game(i) && i > 2) || game_bin(i).empty()) return;
  kit_status_[i] = {};
  if (i == 2) mw1_game_.clear();
  // MechWarrior 3's, Pirate's Moon's and MechWarrior 1 Remake's programs asked only when they are ours (may_ask). The
  // Remake's is asked with the other two's copies (--with), once they are found (find_mw1).
  const bool may = may_ask(i);
  if (starting_ && i == 2) return;
  if (starting_) {
    if (status_ask_[i].joinable()) status_ask_[i].join();
    status_ask_[i] = std::thread([this, i, may, bin = game_bin(i), args = status_args(i)] {
      status_said_[i] = {}, status_why_[i] = may ? "" : kNotOurs;
      status_ok_[i] = may && sdlfe::games::kit_status(bin, &status_said_[i], args, status_seconds(settings::kStatusSecondsStart), &status_why_[i]);
    });
    return;
  }
  std::string why = may ? "" : kNotOurs;
  kit_known_[i] = may && sdlfe::games::kit_status(game_bin(i), &kit_status_[i], status_args(i), status_seconds(settings::kStatusSecondsStart), &why);
  status_fresh_[i] = true;
  if (!kit_known_[i]) kit_why_[i] = why.empty() ? "no status" : why;
  if (i == 2) mw1_game_ = mw1_served() ? (kit_set_up(2) ? kit_status_[2].where : std::string()) : o_.cfg_mw1_game;
  log_status(i);
}

// A program file that is ours: our version in it (a file without one, a script or not ours, is never run:
// sdl_program_launcher_shows_each_games_versions), or a linked AppImage whose own --status said it is this game
// (find_link's identify): an AppImage's version is inside its packed files, unreadable from outside (mech1-remake-re
// #2). Kit games are always asked.
bool Launcher::may_ask(int i) {
  const std::string& bin = game_bin(i);
  if (i > 2 || !program_version(bin).empty()) return true;
  return is_appimage(bin) && bin == linked_[i] && !linked_tag_[i].empty();
}

// Its program's version: from its file, else what a linked AppImage's status said (unknown "").
std::string Launcher::program_tag(int i) {
  const std::string& bin = game_bin(i);
  if (bin.empty()) return {};
  const std::string v = program_version(bin);
  if (!v.empty() || bin != linked_[i] || linked_tag_[i] == "unknown") return v;
  return linked_tag_[i];
}

std::string Launcher::asked_name(int i) const {
  return i == 2 ? "MechWarrior 1 Remake" : upgrades::update::game_info(upgrades::update::game_at(i)).name;
}

void Launcher::log_status(int i) {
  std::printf("mw3: launcher: games: %s: status %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key,
              kit_known_[i] ? rekit::state_name(kit_status_[i].state).c_str() : ("no answer (" + kit_why_[i] + ")").c_str());
}

// Game i's status asked on its own thread (status_seconds): `play` is pressed again once it
// answers, and `said` says when it gives none. False when it has no program to ask.
bool Launcher::ask_later(int i, int play, bool said) {
  if (game_bin(i).empty()) return false;
  if (play) play_after_[i] = play;
  if (said) said_after_[i] = true;
  if (checking(i)) return true;
  kit_known_[i] = false, kit_status_[i] = {}, kit_why_[i].clear(), status_fresh_[i] = false;
  if (i == 2) mw1_game_ = o_.cfg_mw1_game;  // as an unknown Remake's
  const int secs = status_seconds(settings::kStatusSecondsPress);
  auto a = std::make_shared<LaterAsk>();
  a->bin = game_bin(i);
  const bool may = may_ask(i);
  later_[i] = a;
  std::printf("mw3: launcher: games: %s: status asked on its own thread (%d s)\n",
              upgrades::update::game_info(upgrades::update::game_at(i)).key, secs);
  std::thread([a, may, secs, args = status_args(i)] {
    if (!may) a->why = kNotOurs;
    else a->ok = sdlfe::games::kit_status(a->bin, &a->said, args, secs, &a->why);
    if (!a->ok && a->why.empty()) a->why = "no status";
    a->done = true;
  }).detach();
  return true;
}

// Each pass: the answers of the asks on their own threads, taken as kit_refresh's are; what was pressed meanwhile
// pressed again, or a press's ask that gave none said.
void Launcher::asks_collect(bool lay) {
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    const std::shared_ptr<LaterAsk> a = later_[i];
    if (!a || !a->done) continue;
    later_[i].reset();
    const int play = play_after_[i];
    const bool said = said_after_[i];
    play_after_[i] = 0, said_after_[i] = false;
    if (a->bin != game_bin(i)) {  // another copy since (an install): asked again as it is now
      ask_later(i, play, said);
      continue;
    }
    kit_status_[i] = a->said, kit_known_[i] = a->ok, status_fresh_[i] = true, kit_why_[i] = a->ok ? "" : a->why;
    if (i == 2) mw1_game_ = mw1_served() ? (kit_set_up(2) ? kit_status_[2].where : std::string()) : o_.cfg_mw1_game;
    log_status(i);
    if (i == 0) find_install(), notes_refresh();
    if (i == 1) find_pm(), pm_refresh();
    if (a->ok && i <= 1 && mw1_remake_) ask_later(2);  // the Remake's --with: this game's copy now
    if (!lay) continue;
    if (!a->ok && said) {
      status_ = asked_name(i) + " did not answer the launcher (see " + sdlfe::family::get().program + ".log).", status_good_ = false;
      std::printf("mw3: launcher: %s\n", status_.c_str());
    } else if (said) {
      status_.clear();
    }
    if (a->ok && play && screen_ == kMain && !work_) activate(play);
    if (!a->ok && play == kKitPlay + i && screen_ == kMain && !work_) kit_unreadable(i);
    layout();
  }
}

// Checks and shots: the asks on their own threads waited for, as the start's are, so their panels are known.
void Launcher::asks_wait() {
  while (any_checking()) {
    bool all = true;
    for (const auto& a : later_) all = all && (!a || a->done);
    if (all) break;
    SDL_Delay(5);
  }
  asks_collect(false);
}

// Pressed while its status is unknown: asked again, "Checking ..." meanwhile, pressed again once it answers.
void Launcher::not_answered(int i, int play) {
  if (!ask_later(i, play, true)) {
    status_ = asked_name(i) + " is not installed here.", status_good_ = false;
    return layout();
  }
  status_ = "Checking " + asked_name(i) + "...", status_good_ = true;
  std::printf("mw3: launcher: %s\n", status_.c_str());
  layout();
}

// MechWarrior 3's status for the launcher's own user folder (they share it), Pirate's Moon's for its own (pm_wd);
// a kit game's in its own (nothing passed).
std::vector<std::string> Launcher::status_args(int i) {
  const std::string wd = i == 0 ? o_.write_dir : i == 1 ? pm_wd() : std::string();
  if (i > 1) return with_args(i);
  return wd.empty() ? std::vector<std::string>{} : std::vector<std::string>{"--write-dir", wd};
}

// The games game i needs (the catalog's needs), each as --with <its status id>=<its copy in use>, where the launcher
// has one: MechWarrior 3's and Pirate's Moon's copies, a kit game's status where once set up (the kit's Needs).
std::vector<std::string> Launcher::with_args(int i) {
  std::vector<std::string> out;
  for (const std::string& key : upgrades::update::catalog_game(upgrades::update::game_at(i)).needs) {
    upgrades::update::Game g;
    if (!upgrades::update::game_of_key(key, &g)) continue;
    const std::string where = need_where(static_cast<int>(g));
    const std::string id = sdlfe::games::kit_id(g);
    if (!where.empty() && !id.empty()) out.push_back("--with"), out.push_back(id + "=" + where);
  }
  return out;
}

std::string Launcher::need_where(int n) const {
  return n == 0 ? (install_.ok ? install_.dir : std::string())
         : n == 1 ? pm_dir_
         : kit_known_[n] && kit_set_up(n) ? kit_status_[n].where : std::string();
}

// The start's asks, each waited for (the first frame waits as it did for the checks in this program), then logged.
void Launcher::status_collect() {
  starting_ = false;
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (!status_ask_[i].joinable()) continue;
    status_ask_[i].join();
    kit_status_[i] = status_said_[i], kit_known_[i] = status_ok_[i], status_fresh_[i] = true;
    kit_why_[i] = status_ok_[i] ? "" : status_why_[i].empty() ? "no status" : status_why_[i];
    log_status(i);
    // MechWarrior 3's or Pirate's Moon's that gave none (a first start's virus scan, a slow disk): asked once more on
    // its own thread, its panel "checking" meanwhile; the first frame does not wait for it.
    if (i <= 1 && !status_ok_[i] && kit_why_[i] != kNotOurs) ask_later(i);
  }
}

namespace {
std::string own_join(const std::vector<std::string>& v) {  // "music, movies"
  std::string out;
  for (const std::string& w : v) out += (out.empty() ? "" : ", ") + w;
  return out;
}
}  // namespace

bool Launcher::status_for(int i, const std::string& dir) const {
  if (i > 1 || !kit_known_[i] || kit_status_[i].setup < rekit::kServedSetup) return false;
  if (dir.empty()) return true;
  std::error_code ec;
  return !kit_status_[i].where.empty() && fs::equivalent(kit_status_[i].where, dir, ec);
}

// A game whose own search came on its files says ready, with this note (inception-re and mech1-re, word for word): a
// plain start would open its own setup window, so the launcher's screens come first (2026-11-25).
bool Launcher::kit_set_up(int i) const {
  return kit_status_[i].state == rekit::Status::kReady && kit_status_[i].note != "found by the search, not set up yet";
}

// PLAY on a game on the kit's contract: started plain (its own setup screen opens when its game files are missing),
// this window hidden until it exits, as MechWarrior 1's are; its status read again after.
// One that serves its setup has its game files found on the launcher's own screens first.
void Launcher::run_kit(int i, bool set_up) {
  const std::string bin = game_bin(i), name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  if (bin.empty() || work_) return;
  // Its status unknown (2026-11-28: Revenge started while its status could not be read): asked again, PLAY pressed
  // again once it answers; still unread, its setup is offered (kit_unreadable), never a plain start.
  if (!set_up && !kit_known_[i]) return not_answered(i, kKitPlay + i);
  if (!set_up && kit_serves(i) && !kit_set_up(i)) return open_kit_files(i, true);
  if (running(i)) return;
  const char* args[] = {bin.c_str(), nullptr};
  // Its output to a file of ours (2026-11-28; until then it shared our log): its last lines said when it exits, the
  // last one on the status line when it fails at its start (game_exited). None opened: ours, as before.
  std::error_code ec;
  const fs::path dir = !o_.write_dir.empty() ? fs::path(o_.write_dir) : fs::temp_directory_path(ec);
  const std::string out = (dir / (std::string(upgrades::update::game_info(upgrades::update::game_at(i)).key) + "-output.log")).string();
  SDL_IOStream* io = SDL_IOFromFile(out.c_str(), "wb");
  const bool captured = io != nullptr;
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(args));
  if (io) {
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, io);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  }
  SDL_Process* p = nullptr;
  {
    const sdlfe::ChildEnv own(props, bin, say_update(i));
    p = sdlfe::create_process(props);
  }
  SDL_DestroyProperties(props);
  if (captured) SDL_CloseIO(io);  // the game holds its own copy
  if (!p) {
    status_ = name + " did not start: " + SDL_GetError(), status_good_ = false;
    std::printf("mw3: launcher: %s\n", status_.c_str());
    return layout();
  }
  std::printf("mw3: launcher: %s started%s\n", name.c_str(), captured ? (", its output to " + out).c_str() : "");
  track(i, p, name, true);  // its status read again when it exits
  report_play(i);
  if (captured) runs_[i].out = out;
  layout();
}

// A kit game or MechWarrior 1 Remake started (no first-frame signal: running from its start). The launcher stays
// open beside it (until 2026-11-26 it hid until the game exited) and reads its status again when it exits.
void Launcher::track(int i, SDL_Process* p, const std::string& name, bool kit) {
  Run& r = runs_[i];
  r = Run();
  r.p = p, r.name = name, r.kit = kit, r.ready = kit, r.click = SDL_GetTicksNS();
  if (!kit) return;
  allow_foreground(p);  // FIX (A), W4 as start_game's: the launcher stays up, so the game is let to the front
  status_ = name + " is running.", status_good_ = true;
}

// A kit game's PLAY whose status could not be read again either: its own setup on the launcher's screens (its files
// found or picked, then played), or why on the status line when it describes none; never started as if ready.
void Launcher::kit_unreadable(int i) {
  const std::string name = asked_name(i), why = kit_why_[i];
  std::printf("mw3: launcher: games: %s: its status could not be read again (%s): its setup offered, not started\n",
              upgrades::update::game_info(upgrades::update::game_at(i)).key, why.c_str());
  open_kit_files(i, true);
  if (screen_ == kSetupScreen) return;
  status_ = name + " was not started: its status could not be read (see " + sdlfe::family::get().program + ".log).", status_good_ = false;
  layout();
}

void Launcher::open_kit_files(int i, bool play) {
  const std::string name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  rekit::SetupMessage m;
  if (!sdlfe::games::kit_setup(game_bin(i), {"--describe"}, settings::whole(settings::kDescribeSeconds), [](const rekit::SetupMessage&) { return true; }, &m) || !m.ok) {
    status_ = name + ": " + (m.summary.empty() ? "its setup did not answer." : m.summary), status_good_ = false;
    std::printf("mw3: launcher: %s\n", status_.c_str());
    screen_ = kMain;
    return layout();
  }
  kit_files_ = i, kit_play_ = play, kit_ask_ = m;
  files_pm_ = from_files_ = false, status_.clear();
  if (sdlfe::family::sdl_env("LAUNCHER_GO")) auto_go_ = true;  // checks: its find's INSTALL pressed
  std::printf("mw3: launcher: games: %s: its game files, on the launcher's screens\n", upgrades::update::game_info(upgrades::update::game_at(i)).key);
  screen_ = kSetupScreen, layout();
}

// A pick looked at by the game ("": its search, then what that found).
void Launcher::kit_look(const std::string& pick) {
  pending_source_ = pick;
  auto answer = kit_found_ = std::make_shared<rekit::SetupMessage>();
  work_ = std::make_unique<Work>();
  work_->kind = Work::kKitLook;
  const std::string bin = game_bin(kit_files_);
  work_->start("LOOKING AT YOUR GAME", [bin, pick, answer](const own::ProgressFn& f) {
    auto step = [&f](const rekit::SetupMessage& m) { return f(own::Progress{m.stage, m.fraction, m.message}); };
    std::string at = pick;
    own::Result r;
    bool said = true;
    if (at.empty()) {
      said = sdlfe::games::kit_setup(bin, {"--search"}, settings::whole(settings::kSearchSeconds), step, answer.get());
      at = answer->path;
    }
    if (said && !at.empty()) said = sdlfe::games::kit_setup(bin, {"--look", at}, 0, step, answer.get());
    r.ok = said && answer->ok && !at.empty(), r.cancelled = answer->cancelled, r.summary = r.ok ? answer->words : answer->summary;
    if (r.ok && answer->path.empty()) answer->path = at;
    if (r.ok && !answer->in_place) answer->where = at;  // what the install is given again: the pick itself
    return r;
  });
  screen_ = kWorking, layout();
}

void Launcher::kit_looked(const own::Result& r) {
  if (!r.ok) {
    const bool searched = pending_source_.empty() && r.summary.empty();  // nothing on this computer: the picker
    status_ = searched ? "Not found on this computer. Pick it: " + kit_ask_.pick_words + "." : r.summary;
    status_good_ = searched || r.cancelled;
    screen_ = kSetupScreen, layout();
    if (searched) ask_file(kPoint, kGameFiles, kGameFilesCount);
    return;
  }
  if (kit_found_->in_place) return kit_ready(r.summary);  // the game's own copy, set up already
  found_name_ = fs::path(kit_found_->path).filename().string();
  if (found_name_.empty()) found_name_ = kit_found_->path;
  found_sub_ = "Click to pick other files";
  std::printf("mw3: launcher: found plate: %s (%s)\n", found_name_.c_str(), r.summary.c_str());
  files_words_ = r.summary;
  files_into_ = games_place_[kit_files_];  // where its DOWNLOAD put the program, if it was asked
  files_confirm_text();
  confirm_go_ = 1;
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_FILES_TO"); to && *to) picked(kInstallTo, to);  // checks: CHANGE FOLDER's pick
  screen_ = kConfirm;
  if (auto_go_) {
    auto_go_ = false;
    return activate(kGo);
  }
  layout();
}

void Launcher::kit_install() {
  std::vector<std::string> args{"--install", kit_found_->where};
  if (!files_into_.empty()) args.push_back("--folder"), args.push_back(files_into_);
  auto answer = std::make_shared<rekit::SetupMessage>();
  work_ = std::make_unique<Work>();
  work_->kind = Work::kKitInstall;
  const std::string bin = game_bin(kit_files_);
  std::string name = upgrades::update::game_info(upgrades::update::game_at(kit_files_)).name;
  for (char& ch : name) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  work_->start("INSTALLING " + name, [bin, args, answer](const own::ProgressFn& f) {
    own::Result r;
    const bool said = sdlfe::games::kit_setup(
        bin, args, 0, [&f](const rekit::SetupMessage& m) { return f(own::Progress{m.stage, m.fraction, m.message}); }, answer.get());
    r.ok = said && answer->ok, r.cancelled = answer->cancelled, r.summary = answer->summary;
    return r;
  });
  screen_ = kWorking, layout();
}

// Its game files are in: its status read again, then, from PLAY, the game.
void Launcher::kit_ready(const std::string& summary) {
  const int i = kit_files_;
  const bool play = kit_play_;
  kit_refresh(i);
  status_ = summary, status_good_ = true;
  if (!play && back_to_files_page()) return;
  screen_ = kMain, layout();
  if (play && kit_status_[i].state == rekit::Status::kReady) {  // once through its setup: never asked twice
    if (i == 2) return mw1_needs().empty() ? run_mw1_remake() : void();
    run_kit(i, true);
  }
}

// MW1: what MechWarrior 1 still needs before it can start, in the player's words ("" when nothing).
// Its needs as the launcher sees them, the copies it passes (--with): never the Remake's own missing, which says only
// what its MechWarrior (1989) lacks (b5).
void Launcher::mw1_others(bool* mw3, bool* pm) const {
  *mw3 = install_.ok && !install_.dir.empty();
  *pm = !pm_dir_.empty();
}

std::string Launcher::mw1_needs() const {
  bool mw3 = false, pm = false;
  mw1_others(&mw3, &pm);
  if (mw3 && pm) return "";
  return std::string("needs ") + (!mw3 && !pm ? "MechWarrior 3 and Pirate's Moon: find them" : !mw3 ? "MechWarrior 3: find it" : "Pirate's Moon: find it") +
         " in GAME FILES";
}

// Pirate's Moon checked before it starts (setup::check_install, docs/launcher.md,
// Pirate's Moon): what stops it is said instead of starting; notes not shown
// before (pm_notes=, their CRC) once on BEFORE YOU PLAY, whose OK starts it.
// Its settings folder as mw3pm finds its own; nothing is written to it here.
void Launcher::start_pm() {
  own::Result r;
  const std::vector<std::string> notes = pm_notes(&r);
  std::printf("mw3: launcher: %s\n", r.summary.c_str());
  for (const std::string& w : notes) std::printf("mw3: launcher: note: %s\n", w.c_str());
  if (!r.ok) {
    status_ = r.summary, status_good_ = false;
    screen_ = kMain, layout();
    return;
  }
  files_pm_ = true;  // its ADD FROM MY DISC on the notes
  pm_after_notes_ = true;
  if (notes_once(notes, &o_.cfg_pm_notes, "pm_notes")) return;
  pm_after_notes_ = false;
  start_game(true);
}

// A game's notes before a start, new ones (their CRC not `crc_kept`, saved as `key`=) shown once on BEFORE YOU PLAY,
// whose OK starts the game (pm_after_notes_ says which); true when shown.
bool Launcher::notes_once(const std::vector<std::string>& notes, std::string* crc_kept, const char* key) {
  std::string all;
  for (const std::string& n : notes) all += n + "\n";
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08x", own::crc32(0, reinterpret_cast<const uint8_t*>(all.data()), all.size()));
  if (notes.empty() || *crc_kept == crc) return false;
  *crc_kept = crc;
  own::save_config_value(o_.write_dir, key, crc);
  notes_ = notes;
  std::printf("mw3: launcher: %s's notes shown\n", pm_after_notes_ ? "Pirate's Moon" : "MechWarrior 3");
  play_after_notes_ = true, status_.clear();
  screen_ = kNotes, layout();
  if (auto_ok_) {  // checks (MW3_LAUNCHER_PICK, --launcher-pm, --launcher-play): the notes' OK pressed
    auto_ok_ = false;
    activate(kNotesOk);
  }
  return true;
}

// MechWarrior 3 checked before PLAY as Pirate's Moon is (start_pm, setup::start_check): its new notes once on
// BEFORE YOU PLAY, whose OK plays. What stops it starting is left to mw3, which says it in its own box as the
// original does ("Cannot read mech3Msg.dll from the game folder."). False: not started now.
bool Launcher::mw3_ready() {
  if (!install_.ok) return true;  // the find screen's own path
  status_refresh(0);
  if (status_for(0, install_.dir)) {  // b2: its status's start check (notes_once of its notes); what stops it, mw3's
    const rekit::Status& s = kit_status_[0];
    const std::vector<std::string> warnings(s.notes.begin(), s.notes.begin() + s.notes_once);
    std::printf("mw3: launcher: %s\n", own::start_found_words(install_.dir, false).c_str());
    for (const std::string& w : warnings) std::printf("mw3: launcher: note: %s\n", w.c_str());
    files_pm_ = pm_after_notes_ = false;
    return !notes_once(warnings, &o_.cfg_mw3_notes, "mw3_notes");
  }
  return true;  // b6: an older program checks itself at its start
}

// Pirate's Moon's notes before a start: the check's, and no music as
// MechWarrior 3's (launcher_notes); `check` gets the check.
std::vector<std::string> Launcher::pm_notes(own::Result* check) {
  pm_refresh();
  if (status_for(1, pm_dir_)) {  // its status's notes (b2), the music's folder fitted as below
    const rekit::Status& s = kit_status_[1];
    own::Result r;
    r.ok = s.state == rekit::Status::kReady, r.install_dir = pm_dir_;
    r.summary = r.ok ? own::found_words("", pm_dir_, true) : s.missing.empty() ? std::string() : s.missing.front();
    const std::string dir = (fs::path(pm_media()) / "music").make_preferred().string();
    std::vector<std::string> out;
    for (std::string n : s.notes) {
      if (const size_t at = n.find(dir); at != std::string::npos) n.replace(at, dir.size(), text_.fit(dir, 14, 440));
      out.push_back(n);
    }
    if (check) *check = std::move(r);
    return out;
  }
  own::Result r;  // b6: an older program, not checked here, no notes
  r.ok = !pm_dir_.empty(), r.install_dir = pm_dir_, r.summary = own::found_words("", pm_dir_, true);
  if (check) *check = std::move(r);
  return {};
}

// MechWarrior 3 as its own program (game_bin): the install and the options
// passed on, the launcher kept on screen until the game's first frame
// (mw3 --ready-file) so the switch shows no empty moment; then it stays open
// beside the game (2026-11-26; from 2026-11-01 it closed there, the game going
// on alone, as a game's own setup still does).
void Launcher::start_game(bool pm) {
  std::error_code ec;
  const int gi = pm ? 1 : 0;
  if (running(gi)) return;
  Run run;
  run.name = pm ? "Pirate's Moon" : "MechWarrior 3";
  run.ready_file = (fs::temp_directory_path(ec) / ("mw3-ready-" + std::to_string(SDL_GetTicksNS()))).string();
  fs::remove(run.ready_file, ec);
  // PM has its own install, settings and saves: nothing of MW3's goes to it.
  std::vector<std::string> args;
  // b6 (decided 2026-11-26): a game that serves its setup finds the copy its status shows on its own (mw3_status_find),
  // so PLAY passes none; an older program is handed the copy, as before.
  const bool served = status_for(pm ? 1 : 0);
  if (pm) {
    args = {o_.bins[kPmAt]};
    if (!served) args.insert(args.end(), {"--install", pm_dir_});
    args.push_back("--no-launcher");
    // Its own folder as this launcher knows it (MW3_PM_WRITE_DIR, a MY DATA FOLDER move, else the usual one or its
    // pointer's): mw3pm left alone fell back to the usual folder, a named one ignored.
    if (const std::string wd = pm_wd(); !wd.empty()) args.push_back("--write-dir"), args.push_back(wd);
    args.insert(args.end(), o_.pm_args.begin(), o_.pm_args.end());
  } else {
    args = {o_.bins[kMw3At]};
    if (!served) args.push_back(install_.dir);
    args.insert(args.end(), o_.game_args.begin(), o_.game_args.end());
  }
  args.push_back("--ready-file"), args.push_back(run.ready_file);
  // W15: the other game's data folder and install, where a mod imported for it is added.
  const std::string other_wd = pm ? o_.write_dir : pm_wd(), other_install = pm ? (install_.ok ? install_.dir : "") : pm_dir_;
  if (!other_wd.empty() && !other_install.empty())
    args.insert(args.end(), {"--other-write-dir", other_wd, "--other-install", other_install});
  std::vector<const char*> argv;
  std::string line;
  for (const std::string& a : args) argv.push_back(a.c_str()), line += (line.empty() ? "" : " ") + a;
  argv.push_back(nullptr);
  if (!pm && !served) own::save_install(o_.write_dir, install_.dir);
  run.click = SDL_GetTicksNS();
  run.log = ((fs::path(pm ? pm_wd() : o_.write_dir)) / "mw3.log").string(), run.since = fs::file_time_type::clock::now();
  // Its own stdio, none of ours: the game writes mw3.log itself, and our
  // log's pipe in its stdout would hold this program's exit until the game's.
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
  // The game's box after a crash would page from a mount going away: this
  // program's instead (watch_game), which stays for an AppImage.
  // A game the launcher installed runs from its own folder: nothing to wait for (sdl_games.h).
  run.mount = sdlfe::games::in_own_mount(args.front());
  // FIX (bug), 2026-11-28: unset, not "", when it does not watch: the games test the name alone (getenv non-null), and
  // "" reached them as set, so a game run from its own folder crashed with no box from either program.
  if (run.mount) SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "MW3_LAUNCHER_WATCHES", "1", true);
  else SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), "MW3_LAUNCHER_WATCHES");
  {
    const sdlfe::ChildEnv own(props, args.front(), say_update(pm ? kPmAt : kMw3At));
    run.p = sdlfe::create_process(props);
  }
  SDL_DestroyProperties(props);
  if (!run.p) {
    status_ = run.name + " did not start: " + SDL_GetError(), status_good_ = false;
    std::printf("%s: %s (%s)\n", sdlfe::family::get().program.c_str(), status_.c_str(), line.c_str());
    layout();
    return;
  }
  // FIX (A), playtest W4 (sdl_focus.h): the game's window may come to the front over ours (Windows gives the
  // foreground only to a process the foreground one allows), so it starts with the keyboard and the mouse.
  const bool front = allow_foreground(run.p);
  std::printf("%s: started %s%s\n", sdlfe::family::get().program.c_str(), line.c_str(), front ? " (it may take the foreground)" : "");
  status_ = "Starting " + run.name + "...", status_good_ = true;
  runs_[gi] = std::move(run);
  report_play(gi);
  layout();  // its PLAY says RUNNING
}

bool Launcher::any_running() const {
  for (const Run& r : runs_)
    if (r.p) return true;
  return false;
}

bool Launcher::any_starting() const {
  for (const Run& r : runs_)
    if (r.p && !r.ready) return true;
  return false;
}

// The launcher to the front once the last game running exits; never over a game still up.
void Launcher::restore_window() {
  if (!win_ || o_.hidden || any_running()) return;
  if (SDL_GetWindowFlags(win_) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(win_);  // the player's own minimize
  SDL_RaiseWindow(win_);
}

// FIX (A): an AppImage unmounts when its first process (this) ends, with the game still paging its code and libraries
// from there: it would die when it reaches a page not yet read, after the intro. So the launcher waits for such a
// game before it ends, hidden, and says if the game crashes (docs/linux.md, Packaging).
void Launcher::mount_wait(Run& r) {
  int code = 0;
  if (win_) SDL_HideWindow(win_);
  std::fflush(stdout);  // a long wait: the log has this far
  SDL_WaitProcess(r.p, true, &code);
  std::printf("%s: %s exited (%d) after %.1f s\n", sdlfe::family::get().program.c_str(), r.name.c_str(), code, static_cast<double>(SDL_GetTicksNS() - r.click) / 1e9);
  std::fflush(stdout);
  if (code < 0) {
    const std::string text = r.name + " crashed (signal " + std::to_string(-code) + ").\n\nThe log is " + o_.write_dir +
                             "/mw3.log\nPlease include it if you report this.";
    // Said in the log always; the box only for a player (never a hidden run's: pointer_hands_off.h).
    std::printf("%s: %s\n", sdlfe::family::get().program.c_str(), text.c_str());
    if (!o_.hidden && !platform::pointer_hands_off()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, r.name.c_str(), text.c_str(), nullptr);
  }
  SDL_DestroyProcess(r.p);
  r = Run();
}

namespace {
// A kit game that fails sooner than this after its start failed at its start (its files, its settings): its last line
// on the status line and its files offered (game_exited).
constexpr double kEarlyExitSecs = 10.0;

// The last n lines with words in a file (its last 64 KB), oldest first.
std::vector<std::string> last_lines(const std::string& path, size_t n) {
  std::ifstream in(path, std::ios::binary);
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  if (!in || size <= 0) return {};
  const std::streamoff from = std::max<std::streamoff>(0, size - 65536);
  in.seekg(from);
  std::string text(static_cast<size_t>(size - from), '\0');
  in.read(&text[0], static_cast<std::streamsize>(text.size()));
  std::vector<std::string> lines;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(at, end - at);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
    if (!line.empty()) lines.push_back(line);
    at = end + 1;
  }
  if (from > 0 && !lines.empty()) lines.erase(lines.begin());  // cut in the middle
  if (lines.size() > n) lines.erase(lines.begin(), lines.end() - static_cast<std::ptrdiff_t>(n));
  return lines;
}
}  // namespace

// A game's end: said on the status line, its PLAY back, an UPDATE pressed meanwhile begun, the window back.
void Launcher::game_exited(int i, int code) {
  Run& r = runs_[i];
  std::error_code ec;
  const double secs = static_cast<double>(SDL_GetTicksNS() - r.click) / 1e9;
  const std::string name = r.name, out = r.out, log = r.log;
  const bool was_ready = r.ready, kit = r.kit, mount = r.mount, configure = r.configure;
  const fs::file_time_type since = r.since;
  if (!r.ready_file.empty()) fs::remove(r.ready_file, ec), fs::remove(r.ready_file + ".status", ec);
  SDL_DestroyProcess(r.p);
  r = Run();
  // The game started itself again as a new process (Windows, into or out of a MODS campaign: sdl_restart.h). The
  // game goes on: a game's own setup ends as it does at a first frame; the launcher stays, no longer seeing it.
  if (code == kStartedAgainExit && !kit) {
    if (own_setup()) {
      std::printf("%s: %s started itself again after %.1f s (the game goes on): the launcher closes\n", sdlfe::family::get().program.c_str(), name.c_str(), secs);
      done_ = true;
      return;
    }
    std::printf("%s: %s started itself again after %.1f s (the game goes on, no longer watched)\n", sdlfe::family::get().program.c_str(), name.c_str(), secs);
    status_ = name + " started itself again: it runs on, but its panel can't follow it.", status_good_ = true;
    if (o_.quit_after_game && !any_running()) done_ = true;
    return layout();
  }
  if (configure) std::printf("mw3: launcher: configure %s: exit %d\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, code);
  else if (kit) std::printf("mw3: launcher: %s exited (%d)\n", name.c_str(), code);
  else std::printf("%s: %s exited (%d) after %.1f s\n", sdlfe::family::get().program.c_str(), name.c_str(), code, secs);
  if (code < 0 && mount && !o_.hidden && !platform::pointer_hands_off()) {  // the game's own box is off while we watch
    std::printf("mw3: launcher: %s crashed (signal %d)\n", name.c_str(), -code);
    const std::string text = name + " crashed.\n\nThe log is " + o_.write_dir +
                             "/mw3.log\nPlease include it if you report this.";
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, name.c_str(), text.c_str(), nullptr);
  }
  // A kit game's last lines into our log (its output was ours until 2026-11-28). Failed at its start (a kit game
  // within kEarlyExitSecs, MechWarrior 3 or Pirate's Moon before its first frame): its last line on the status line
  // (theirs from this run's mw3.log) and its game files offered (2026-11-28: "closed with an error (1): see its log"
  // said nothing of why).
  const std::vector<std::string> said = kit && !out.empty() ? last_lines(out, 40) : std::vector<std::string>();
  if (!said.empty()) std::printf("mw3: launcher: %s's last lines (%s):\n", name.c_str(), out.c_str());
  for (const std::string& l : said) std::printf("  | %s\n", l.c_str());
  const bool early = code != 0 && !configure && (kit ? secs < kEarlyExitSecs : !was_ready);
  std::string why = said.empty() ? std::string() : said.back();
  if (early && !kit && !log.empty() && fs::last_write_time(log, ec) >= since && !ec) {
    const std::vector<std::string> last = last_lines(log, 1);
    if (!last.empty()) why = last.back();
  }
  if (why.size() > 200) why = why.substr(0, 197) + "...";
  if (early && !why.empty()) status_ = name + " stopped at its start: " + why;
  else if (configure) status_ = code == 0 ? std::string() : name + " " + sdlfe::exit_words(code) + ": see its log.";
  else if (kit) status_ = code == 0 ? name + " closed." : name + " " + sdlfe::exit_words(code) + ": see its log.";  // the code: "exited (N)" above
  else status_ = code == 0 ? (was_ready ? name + " closed." : std::string()) : name + " " + sdlfe::exit_words(code) + ": see mw3.log.";
  status_good_ = code == 0;
  restore_window();
  if (kit) kit_refresh(i);
  const bool offer = kit ? kit_serves(i) : !own_setup() && can_open_files(i) && status_for(i);
  if (early && offer && (screen_ == kMain || screen_ == kGamePage) && !work_) {
    std::printf("mw3: launcher: %s failed %.1f s after its start: its game files offered\n", name.c_str(), secs);
    const std::string line = status_;
    if (kit) open_kit_files(i, true);  // its setup's own screen, PLAY again from there (its describe failing: said in the log)
    else open_files(i);
    status_ = line, status_good_ = false;
  }
  if (early) std::printf("mw3: launcher: status line: %s\n", status_.c_str());
  if (o_.quit_after_game && !any_running()) done_ = true;
  layout();  // an UPDATE pressed meanwhile: begun by the run loop, once nothing else is being done
}

// Each pass, each game running: an end, and MechWarrior 3's or Pirate's Moon's first frame (the launcher stays open
// beside it; a game's own setup closes); a game that exits first (an error) or shows no frame in 20 s says so on the
// status line.
void Launcher::watch_game() {
  for (int i = 0; i < upgrades::update::game_count() && !done_; ++i) {
    Run& r = runs_[i];
    if (!r.p) continue;
    std::error_code ec;
    const double ms = static_cast<double>(SDL_GetTicksNS() - r.click) / 1e6;
    int code = 0;
    if (SDL_WaitProcess(r.p, false, &code)) {
      game_exited(i, code);
      continue;
    }
    if (r.ready) continue;
    if (fs::exists(r.ready_file, ec)) {
      std::printf("%s: the game's first frame %.0f ms after %s was started: %s\n", sdlfe::family::get().program.c_str(), ms, r.name.c_str(),
                  own_setup() ? "the launcher closes" : "the launcher stays open");
      fs::remove(r.ready_file, ec);
      fs::remove(r.ready_file + ".status", ec);
      r.ready = true;
      if (own_setup()) {
        if (r.mount) mount_wait(r);  // FIX (A): the AppImage's mount stays while the game pages from it
        else SDL_DestroyProcess(r.p), r = Run();  // let go: the game runs on
        done_ = true;
        return;
      }
      status_ = r.name + " is running.", status_good_ = true;
      layout();
      continue;
    }
    // What the game says it is doing before its first frame (its first start's movie import, sdl_child.h), read four
    // times a second: on the status line instead of the wait's.
    if (ms - r.read_ms >= 250.0) {
      r.read_ms = ms;
      std::ifstream in(r.ready_file + ".status");
      std::string line;
      std::getline(in, line);
      if (!line.empty() && line != r.said) {
        r.said = line;
        std::printf("%s: the game says: %s\n", sdlfe::family::get().program.c_str(), line.c_str());
        status_ = line, status_good_ = true;
        layout();
      }
    }
    if (!r.slow && r.said.empty() && ms > ready_wait_ms()) {
      r.slow = true;
      std::printf("%s: no first frame from the game after %.0f s: the launcher stays\n", sdlfe::family::get().program.c_str(), ready_wait_ms() / 1000.0);
      status_ = r.name + " has not shown a picture yet: still waiting (see mw3.log).", status_good_ = false;
      layout();
    }
  }
}

void Launcher::layout() {
  if (screen_ == kMain || screen_ == kGamePage) kit_files_ = -1;
  if (screen_ == kMain) files_page_ = -1;
  else if (upd_box_ != kRunBox) upd_box_ = kNoBox;  // asking or done: another screen closes the box
  if (screen_ != kMain || upd_box_ != kNoBox) settings_open_ = false;  // another screen or UPDATE ALL's box puts it away
  // The same screen drawn again (BT-175: a check that answered, a download done): the button a key or a pad picked stays so.
  const std::array<int, 8> place = {screen_, page_game_, page_confirm_, confirm_go_, upd_box_, settings_open_, ctl_cap_ != nullptr, quit_box_};
  const bool same = std::exchange(laid_, place) == place && focus_ >= 0 && focus_ < static_cast<int>(buttons_.size());
  const int kept_id = same ? buttons_[focus_].id : -1;
  const std::string kept_group = same ? buttons_[focus_].group : std::string();
  buttons_.clear();
  ui_stale_ = true;
  auto add = [&](int id, const char* group, std::string label, std::string sub = {}, bool on = true) -> Button& {
    Button b;
    b.id = id, b.group = group, b.label = std::move(label), b.sub = std::move(sub), b.enabled = on;
    buttons_.push_back(std::move(b));
    return buttons_.back();
  };
  // A question's three: the way on in the middle, bigger and amber as a panel's PLAY, focused from the start; CHANGE
  // FOLDER and BACK alike on either side (2026-11-24).
  int first_focus = -1, asked_focus = -1;  // asked: a row just ticked or flipped
  auto add_go = [&](int go, const char* label) {
    add(kInstallTo, "go", "CHANGE FOLDER");
    add(go, "go", label).kind = "amber";
    first_focus = static_cast<int>(buttons_.size()) - 1;
    add(kBack, "go", "BACK");
  };
  switch (screen_) {
    case kMain: {
      // The cards (2026-11-20, docs/launcher.md, The cards), one a family since 2026-11-22 (the mockups'
      // A): its badge, its name, its games as tabs (MECHWARRIOR 3 | PIRATE'S MOON; ORIGINAL | REMAKE), then the
      // selected game's status and its button along the bottom, PLAY split with its UPDATE when one is ready. The
      // badge follows the tab. Every game's line is logged once whichever tab shows (the checks read them).
      panels_.clear();
      using GC = upgrades::update::GameCheck;
      auto can_update = [&](int i) { return games_on_ && !beside_[i] && !game_bin(i).empty() && checks_[i].kind == GC::kNewer; };
      struct Panel {  // a game's part of its card
        std::vector<std::string> lines;
        std::vector<size_t> keep;
        int id = 0;
        std::string label = "PLAY", name;
        bool on = true, soon = false;  // soon: not out yet (a card greyed when all its games are)
        int upd = -1;                  // the game whose UPDATE splits the button
        std::string tip;               // a blocked card's list of what is missing (the status line, under the mouse)
      };
      Panel pn[upgrades::update::kMaxGames];
      auto fix_keep = [](Panel& p) { p.keep.resize(p.lines.size(), 0); };
      auto button = [](int i) { return upgrades::update::catalog_game(upgrades::update::game_at(i)).button.c_str(); };
      auto update_line = [&](Panel& p, int i) {  // the split's version, on the card (the segment says UPDATE)
        if (!can_update(i)) return;
        p.lines.push_back("Update " + upgrades::update::game_version(checks_[i].release.tag) + " is ready");
        fix_keep(p);
      };
      // Games on demand: a game not installed has DOWNLOAD where PLAY goes (2026-11-23, was INSTALL). One whose
      // repo has no release yet says COMING SOON and turns to DOWNLOAD by itself once its first release is out.
      auto install = [&](Panel& p, int i, const char* name) {
        p.id = kGameInstall + i, p.name = name, p.upd = -1;
        if (checks_[i].kind == GC::kNoRelease) {
          p.lines = {"Coming soon"}, p.label = "COMING SOON", p.on = false, p.soon = true;
        } else {
          p.lines = {"Not installed"};
          const std::string w = game_words(i);  // a line, or two at its '\n'
          const size_t nl = w.find('\n');
          p.lines.push_back(w.substr(0, nl));
          if (nl != std::string::npos) p.lines.push_back(w.substr(nl + 1));
          p.label = "DOWNLOAD", p.on = checks_[i].kind == GC::kNewer && !work_;
        }
        p.keep.assign(p.lines.size(), 0);
      };
      auto later = [&](Panel& p, int id, const char* name) {  // not in this package, and no games on demand
        p.lines = {"Coming later"}, p.keep = {0}, p.id = id, p.label = "COMING LATER", p.name = name, p.on = false, p.soon = true;
      };
      // A game on the kit's contract, installed: its own --status in words.
      auto kit = [&](Panel& p, int i, const char* name) {
        const rekit::Status& s = kit_status_[i];
        const std::string ver = has_installed_[i] ? upgrades::update::game_version(installed_[i].tag) : s.version;
        const std::string dot = " \xc2\xb7 ";
        if (!kit_known_[i]) p.lines = {"Installed" + (ver.empty() ? std::string() : dot + ver), "PLAY sets it up"};
        else if (s.state == rekit::Status::kReady && !kit_set_up(i)) p.lines = {"Game files found, not set up yet", "PLAY sets them up"};
        else if (s.state == rekit::Status::kReady) p.lines = {"Ready" + (ver.empty() ? std::string() : dot + ver), s.where};
        else if (s.state == rekit::Status::kMissing) p.lines = {"Game files not found yet", "PLAY finds them"};
        else p.lines = {"Game files not ready", !s.note.empty() ? s.note : !s.missing.empty() ? "Missing: " + s.missing.front() : "PLAY sets them up"};
        if (kit_known_[i] && kit_set_up(i) && !s.note.empty()) p.lines.push_back(s.note);
        fix_keep(p);
        update_line(p, i);
        p.id = kKitPlay + i, p.name = name, p.on = !work_, p.upd = i;
        if (const Blocked b = blocked(i); b.id) {
          p.id = b.id, p.label = b.label, p.tip = b.tip;
          if (b.id == kFixFiles + i && p.lines.size() > 1)
            p.lines[1] = original_failed_[i].empty() ? "Not downloaded yet" : original_failed_[i];
          else if (b.id != kFixFiles + i)  // a need: what is missing, not the PLAY line it replaces
            p.lines = {"Not ready", b.tip}, fix_keep(p), update_line(p, i);
        }
      };
      const std::string ready = "Ready, " + official_words(install_.version, mw3_program_, false) + ": " +
                                versions_words(install_.version, mw3_program_);
      const std::string sub = install_.ok ? ready + install_.dir : "Not found yet: click to find your game";
      // MechWarrior 3's and Pirate's Moon's own files missing with a download to get them (2.3.0, as a kit game's card):
      // GET GAME FILES, not a PLAY that opens their setup; the failure, when one came, on the line under.
      const auto own_files = [&](Panel& p, int i) {
        const Blocked b = blocked(i);
        if (!b.id) return;
        p.id = b.id, p.label = b.label, p.tip = b.tip;
        p.lines = {"Game files not here yet", original_failed_[i].empty() ? "Not downloaded yet" : original_failed_[i]};
        fix_keep(p), update_line(p, i);
      };
      {  // MechWarrior 3
        Panel& p = pn[0];
        if (games_on_ && o_.bins[kMw3At].empty()) {
          install(p, 0, button(0));
        } else {
          if (install_.ok) p.lines = status_lines(ready, install_.dir);
          else p.lines = {"Not found yet:", "PLAY finds your game"};
          fix_keep(p);
          update_line(p, 0);
          p.id = kMw3, p.name = button(0), p.upd = 0;
          own_files(p, 0);
        }
      }
      if (!entries_logged_)
        std::printf("mw3: launcher: entry MECHWARRIOR 3: %s\n", games_on_ && o_.bins[kMw3At].empty() ? "Not installed" : sub.c_str());
      {  // Pirate's Moon: its program beside this one (a package with it) or installed
        Panel& p = pn[1];
        if (o_.bins[kPmAt].empty() && games_on_) {
          install(p, 1, button(1));
          if (!entries_logged_) std::printf("mw3: launcher: entry PIRATE'S MOON: Not installed\n");
        } else if (o_.bins[kPmAt].empty()) {
          later(p, kPm, button(1));
        } else {
          const std::string pm_ready = "Ready, " + official_words(pm_data_, pm_program_, true) + ": " +
                                       versions_words(pm_data_, pm_program_);
          if (pm_dir_.empty()) p.lines = {"Not found yet:", "PLAY finds your game"};
          else p.lines = status_lines(pm_ready, pm_dir_);
          fix_keep(p);
          if (!entries_logged_)
            std::printf("mw3: launcher: entry PIRATE'S MOON: %s\n",
                        (pm_dir_.empty() ? "Not found yet: click to find your game" : pm_ready + pm_dir_).c_str());
          update_line(p, 1);
          p.id = kPm, p.name = button(1), p.upd = 1;
          own_files(p, 1);
        }
      }
      if (!entries_logged_) std::printf("mw3: launcher: footer %s\n", package_words().c_str());
      entries_logged_ = true;  // once a run: the lines as first shown
      // MechWarrior 1 Remake: it needs MW3 and Pirate's Moon first (2026-11-16), and the 1989 game's folder.
      const std::string needs = mw1_remake_ ? mw1_needs() : std::string();
      {
        Panel& p = pn[2];
        if (games_on_ && !mw1_remake_) {
          install(p, 2, button(2));
          if (!p.soon) p.lines.push_back("Needs MW3 and Pirate's Moon to play"), fix_keep(p);
        } else if (!mw1_remake_) {
          later(p, kMw1, button(2));
        } else {
          p.lines.push_back("Remake " + (mw1_program_.empty() ? std::string("ready") : upgrades::update::game_version(mw1_program_)) +
                            " \xc2\xb7 " + (mw1_game_.empty() ? "1989 game not found yet" : "1989 game found"));
          if (!needs.empty()) {  // short on the card (it cut mid-word, MW1 dev 2's 1.2.0 pass); whole in the status line
            bool mw3 = false, pm = false;
            mw1_others(&mw3, &pm);
            p.lines.push_back(std::string("Needs ") + (!mw3 && !pm ? "MW3 and Pirate's Moon" : !mw3 ? "MechWarrior 3" : "Pirate's Moon"));
          } else if (!mw1_game_.empty()) {
            p.lines.push_back(mw1_game_);
          } else if (mw1_served()) {
            p.lines.push_back("PLAY finds your MechWarrior (1989)");
          } else if (!kit_known_[2]) {  // never "update" for a status unknown (mech1-remake-re #2)
            p.lines.push_back(checking(2) ? "Checking the Remake..." : "It did not answer: PLAY asks again");
          } else {
            p.lines.push_back("Update it to find the 1989 game");  // an older Remake: the finder was the launcher's (b5)
          }
          fix_keep(p);
          update_line(p, 2);
          p.id = kMw1, p.name = button(2), p.on = !work_, p.upd = 2;
          // What stops it is the button (2026-11-28, 2.3.0: a grayed PLAY said nothing): GET <GAME>, SET UP <GAME>,
          // GET GAME FILES; the first missing names it, the tooltip lists them all.
          if (const Blocked b = blocked(2); b.id) p.id = b.id, p.label = b.label, p.tip = b.tip;
        }
      }
      {  // MW1's ORIGINAL: MechWarrior 1 Rebuild (mech1-re), a kit game (the raw port's own entry went in b5)
        Panel& p = pn[3];
        if (!game_bin(3).empty()) kit(p, 3, button(3));
        else if (games_on_) install(p, 3, button(3));
        else later(p, kKitPlay + 3, button(3));
      }
      for (int i = 4; i < upgrades::update::game_count(); ++i) {  // Inception's two (the hawk, 2026-11-24), then a fetched catalog's new ones
        const char* name = button(i);
        Panel& p = pn[i];
        if (!game_bin(i).empty()) kit(p, i, name);
        else if (games_on_) install(p, i, name);
        else later(p, kKitPlay + i, name);
      }
      if (!mw1_logged_ && !checking(2)) {  // the lines the round entries had, for the log and the checks (once known)
        if (games_on_ && !mw1_remake_) {
          std::printf("mw3: launcher: entry MECHWARRIOR 1: Not installed\n");
        } else {
          const std::string line = !mw1_remake_            ? std::string("Coming later")
                                   : !needs.empty()        ? "Not ready: " + needs
                                   : mw1_game_.empty() && mw1_served() ? "Not found yet: click to find your MechWarrior (1989)"
                                   : mw1_game_.empty() && !kit_known_[2] ? "Did not answer: PLAY asks again"
                                   : mw1_game_.empty()     ? "Not set up: update MechWarrior 1 Remake to find your MechWarrior (1989)"
                                   : mw1_program_.empty()  ? "Ready: " + mw1_game_
                                                           : "Ready, " + mw1_program_ + ": " + mw1_game_;
          std::printf("mw3: launcher: entry MECHWARRIOR 1: %s\n", line.c_str());
        }
        auto words = [&](int i) {
          std::string w;
          for (const std::string& l : pn[i].lines) w += (w.empty() ? "" : w.back() == ':' ? " " : ": ") + l;
          return w;
        };
        std::printf("mw3: launcher: entry MECHWARRIOR 1 ORIGINAL: %s\n", pn[3].soon && !games_on_ ? "coming later" : words(3).c_str());
        std::printf("mw3: launcher: entry INCEPTION ORIGINAL: %s\n", words(4).c_str());
        std::printf("mw3: launcher: entry INCEPTION REMAKE: %s\n", words(5).c_str());
        for (int i = 6; i < upgrades::update::game_count(); ++i) std::printf("mw3: launcher: entry %s: %s\n", button(i), words(i).c_str());
        mw1_logged_ = true;
      }
      // The panels (2026-11-24, the download page's look; docs/launcher.md, The panels): one a game, top to bottom
      // as the page lists them, in a list that scrolls. Inception's remake gets its own once its first release is
      // out (or it is installed); until then Inception is one panel.
      // In the catalog's order (games.json, or a fetched one over it): its title and blurb. A coming_soon one with
      // panel_before_release false (Inception's remake) only once a release is found or it is installed (never on a
      // failed check); a removed one only while it is installed, which keeps playing (b7).
      struct Row {
        int game;
        const upgrades::update::CatalogGame* entry;
      };
      std::vector<Row> rows;
      for (const upgrades::update::CatalogGame& e : upgrades::update::active_catalog().games) {
        upgrades::update::Game g;
        if (!upgrades::update::game_of_key(e.key, &g)) continue;  // past kMaxGames
        const int i = static_cast<int>(g);
        if (e.state == upgrades::update::CatalogGame::kRemoved && game_bin(i).empty()) continue;
        if (offline_ && game_bin(i).empty()) continue;  // offline: the installed games only (2026-11-27)
        if (e.state == upgrades::update::CatalogGame::kComingSoon && !e.panel_before_release &&
            (pn[i].soon || !(checks_[i].kind == GC::kNewer || checks_[i].kind == GC::kUpToDate || !game_bin(i).empty())))
          continue;
        rows.push_back({i, &e});
      }
      // The covers (2.5.0, BT-102, docs/launcher.md, The covers): every game a cover, the featured one first; the picked
      // game (a cover pressed, else the catalog's featured one, else the first) in the banner above them with its
      // button, its UPDATE and its gear. The other games' buttons wait until they are picked.
      std::vector<std::string> shown;
      for (const Row& r : rows) shown.push_back(r.entry->key);
      const std::string featured = upgrades::update::featured_key(upgrades::update::active_catalog().featured, upgrades::update::today_date(), shown);
      if (featured != featured_logged_) featured_logged_ = featured, std::printf("mw3: launcher: featured %s\n", featured.empty() ? "none" : featured.c_str());
      size_t sel = 0;
      for (size_t k = 0; k < rows.size(); ++k)
        if (rows[k].entry->key == featured) sel = k;
      for (size_t k = 0; k < rows.size(); ++k)
        if (!picked_.empty() && rows[k].entry->key == picked_) sel = k;
      if (picked_logged_ != (rows.empty() ? std::string() : rows[sel].entry->key))
        picked_logged_ = rows.empty() ? std::string() : rows[sel].entry->key, std::printf("mw3: launcher: banner %s\n", picked_logged_.c_str());
      sel_panel_ = rows.empty() ? -1 : static_cast<int>(sel);
      // A featured game with an end date is a new one (NEW RELEASE); one without, FEATURED.
      std::string featured_tag = "FEATURED";
      for (const auto& f : upgrades::update::active_catalog().featured)
        if (f.key == featured) {
          if (!f.until.empty()) featured_tag = "NEW RELEASE";
          break;
        }
      cover_names_.clear();
      struct Cover {
        int game;
      };
      std::vector<Cover> covers(rows.size());
      for (size_t k = 0; k < rows.size(); ++k) {
        const Panel& p = pn[rows[k].game];
        UiPanel c;
        c.buttons = "banner", c.title = rows[k].entry->title, c.on = !p.soon;
        c.badge = rows[k].entry->cover.empty() ? std::string() : rows[k].entry->cover + "?76";  // never the badge (2.5.0)
        c.banner = rows[k].entry->banner.empty() ? std::string() : rows[k].entry->banner + "?413";
        c.section = rows[k].entry->section, c.eyebrow = series_of(*rows[k].entry), c.desc = rows[k].entry->description;
        c.tag = rows[k].entry->key == featured ? featured_tag : std::string();
        // Its button: `upd`, a game with a newer release, splits it: PLAY and, at its end, that game's UPDATE.
        // A game running (2026-11-26): RUNNING, grayed, until it exits; its UPDATE waits for that (pressed, it is
        // begun then).
        const int gi = rows[k].game;
        const bool pulling = original_auto_ && work_ && work_->kind == Work::kOriginal && work_game_ == gi;
        const bool split = !pulling && p.upd >= 0 && can_update(p.upd), run = running(gi);
        // Under the name (BT-110): its description; `lines` only while its game files come (then in their place).
        // Its version, status and where it is are on the game's page.
        panels_.push_back(std::move(c));
        const std::string label = pulling ? "CANCEL" : run ? "RUNNING" : p.label;
        if (!pulling)
          if (const std::string said = label + (split && !run ? ", UPDATE" : "") + (p.tip.empty() ? "" : " (" + p.tip + ")"); said != card_logged_[gi])
            card_logged_[gi] = said, std::printf("mw3: launcher: card %s: %s\n", p.name.c_str(), said.c_str());
        covers[k] = {gi};
        cover_names_.push_back({p.name, rows[k].entry->key});
        if (pulling && k == sel) original_panel_ = static_cast<int>(panels_.size()) - 1;
        if (pulling) {  // its original files on their way (auto_original): the line follows them (model)
          if (panels_.back().lines.empty()) panels_.back().lines.push_back({"", "amber"});
          panels_.back().lines[0] = {"Getting its game files...", "amber"};
        }
        if (k != sel) continue;
        if (pulling) {
          Button& b = add(kCancel, "banner", "CANCEL");
          b.kind = "amber", b.name = p.name + " CANCEL";
        } else {
          // One word (BT-110): what blocks it (GET <GAME>, SET UP <GAME>, GET GAME FILES) is SET UP; its tip says what.
          const bool fix = !run && p.id >= kFixGet && p.id < kFixFiles + upgrades::update::kMaxGames;
          Button& b = add(p.id, "banner", fix ? std::string("SET UP") : label, "", p.on && !run);
          b.kind = split ? "amber split" : "amber", b.name = p.name, b.tip = p.tip;
        }
        if (split) {
          Button& b = add(kGameUpdate + p.upd, "banner", "UPDATE TO " + upgrades::update::game_version(checks_[p.upd].release.tag), "",
                          !work_ && !update_after_[p.upd]);
          b.kind = "seg", b.name = p.name + " UPDATE";
        }
        // Its gear (2026-11-24): the game's page (where it is, link an install, uninstall), right of the button.
        // Not while its repo is still being asked about a game not here (it may turn out COMING SOON).
        if (games_on_ && !p.soon && (!game_bin(gi).empty() || checks_[gi].kind != GC::kAsking)) {
          Button& b = add(kGear + gi, "banner", "", "", !work_);
          b.kind = "gear", b.name = p.name + " SETTINGS";
        }
      }
      if (original_panel_ >= 0 && sel_panel_ != original_panel_) original_panel_ = -1;
      // The covers, the featured one first, then the catalog's order.
      std::vector<size_t> order;
      for (size_t k = 0; k < rows.size(); ++k)
        if (rows[k].entry->key == featured) order.push_back(k);
      for (size_t k = 0; k < rows.size(); ++k)
        if (rows[k].entry->key != featured) order.push_back(k);
      for (size_t k : order) {
        const upgrades::update::CatalogGame& e = *rows[k].entry;
        Button& b = add(kCover + covers[k].game, "covers", e.title, series_of(e), true);
        b.kind = std::string("cover") + (k == sel ? " sel" : "") + (pn[covers[k].game].soon ? " soon" : "");
        b.name = pn[covers[k].game].name + " COVER";
        b.img = e.cover.empty() ? std::string() : e.cover + "?134", b.tag = e.key == featured ? "FEATURED" : "";  // none: a plain cover
      }
      // UPDATES (docs/launcher.md, Updates); QUIT where a window has no X (Escape too). GAME FILES and INSTALL FROM A
      // DOWNLOADED FILE are on a game's page (2026-11-24).
      // Every update on that button (2026-11-30, the owner: UPDATE ALL (N), pulsing while any waits; launcher_ui.h,
      // updates_button). It opens the box that asks which; the cards keep their own UPDATE.
      // The launcher's settings (BT-152, Owen's layout B): a gear left of it in the top bar's flat style, unlike a game's.
      Button& gear = add(kSettings, "row", "");
      gear.kind = settings_open_ ? "gear top open" : "gear top", gear.name = "LAUNCHER SETTINGS";
      gear.tip = "The launcher's settings: its updates and the usage counts.";
      const UpdatesButton ub = updates_button(rechecking_, update_count(), work_ != nullptr || upd_box_ != kNoBox);
      add(kUpdates, "row", ub.label, "", ub.on).kind = ub.kind;  // logged and focused by its label
      add(kQuit, "row", "QUIT").kind = "flat";
      if (upd_box_ != kNoBox) {  // over the games, which wait
        for (Button& b : buttons_) b.enabled = false;
        if (upd_box_ == kAskBox) {  // a row each, ticked or not (a running game's can't be); then UPDATE ALL and CANCEL
          bool any = false;
          for (size_t k = 0; k < upd_rows_.size(); ++k) {
            const UpdateRow& r = upd_rows_[k];
            Button& b = add(kUpdateTick + static_cast<int>(k), "ticks", r.name, r.from.empty() ? r.to : r.from + " \xe2\x86\x92 " + r.to, !r.running);
            b.kind = r.ticked ? "tick ticked" : "tick", b.name = (r.ticked ? "[x] " : "[ ] ") + r.name, b.right = update_words(r);
            any = any || (r.ticked && !r.running);
          }
          add(kUpdateAll, "box", "UPDATE ALL", "", any).kind = "amber";
          first_focus = any ? static_cast<int>(buttons_.size()) - 1 : -1;
          add(kUpdateCancel, "box", "CANCEL").kind = "flat";
        } else if (upd_box_ == kRunBox) {
          add(kUpdateCancel, "box", "CANCEL").kind = "flat", first_focus = static_cast<int>(buttons_.size()) - 1;
        } else {
          bool waits = false;  // the launcher, after a failure: UPDATE LAUNCHER (it restarts) or CLOSE
          for (const UpdateRow& r : upd_rows_) waits = waits || (r.game < 0 && r.state == UpdateRow::kWaiting);
          if (waits) add(kUpdateLauncher, "box", "UPDATE LAUNCHER").kind = "amber", first_focus = static_cast<int>(buttons_.size()) - 1;
          add(kUpdateClose, "box", "CLOSE").kind = waits ? "flat" : "amber";
          if (!waits) first_focus = static_cast<int>(buttons_.size()) - 1;
        }
        if (first_focus < 0)  // nothing ticked: the first row
          for (size_t b = 0; b < buttons_.size() && first_focus < 0; ++b)
            if (buttons_[b].enabled) first_focus = static_cast<int>(b);
        for (size_t b = 0; b < buttons_.size() && upd_focus_ >= 0; ++b)  // a row just ticked keeps the focus
          if (buttons_[b].id == upd_focus_) asked_focus = static_cast<int>(b);
        upd_focus_ = -1;
      }
      if (settings_open_) {  // over the games, which wait; the gear puts it away
        for (Button& b : buttons_) b.enabled = b.id == kSettings;
        for (const UiButton& u : settings_list::buttons(kSettingsRow, true)) {
          Button& b = add(u.i, "settings", u.label, u.sub);
          b.kind = u.kind, b.name = u.label + (u.right == "ON" ? " [on]" : " [off]");
          if (first_focus < 0) first_focus = static_cast<int>(buttons_.size()) - 1;
        }
      }
      for (size_t b = 0; b < buttons_.size() && settings_focus_ >= 0; ++b)
        if (buttons_[b].id == settings_focus_) asked_focus = static_cast<int>(b);
      settings_focus_ = -1;
      break;
    }
    case kSetupScreen: {
      // Find the game (2026-11-02: one option): the search first (an
      // installed copy or a disc in a drive used at once), else one picker:
      // an image or a download, or any file of an installed copy (its
      // folder; pick_source). The 1.2 patch is built in (patch12.h).
      // PICK A FILE and PICK A FOLDER (2026-11-24) go to a picker whatever is on this computer. A kit game whose
      // files are in: those are no answer, so its search (which would find them again) is not offered.
      // The catalog's original files (2026-11-28, 2.3.0): offered first while the game's are not set up, RETRY after a
      // failed download (its reason on the status line).
      if (const int g = setup_game(); g >= 0 && !original_failed_[g].empty() && status_.empty())
        status_ = original_failed_[g], status_good_ = false;
      if (const int g = setup_game(); g >= 0 && kit_known_[g] && kit_status_[g].state == rekit::Status::kMissing && can_fetch_original(g)) {
        const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(g));
        const upgrades::update::CatalogGame::Original& o = e.original.empty() ? e.compact.front() : e.original.front();
        add(kGetOriginal, "find", original_failed_[g].empty() ? "DOWNLOAD THE GAME FILES" : "RETRY THE DOWNLOAD",
            (o.note.empty() ? std::string("The original game files") : o.note) + " \xc2\xb7 " + job::mb(static_cast<uint64_t>(o.size)));
      }
      if (kit_files_ >= 0 && kit_set_up(kit_files_)) {
        add(kPickFile, "find", "PICK A FILE", kit_ask_.find_sub);
        add(kPickFolder, "pick", "PICK A FOLDER");
      } else {
        add(kFind, "find", "FIND THE GAME",
            kit_files_ >= 0 ? kit_ask_.find_sub : "A disc image, a download (.zip .iso), or Mech3.exe in an installed copy");
        if (kit_files_ < 0 && from_files_ && (files_pm_ || !o_.write_dir_fixed)) {
          add(kPickFile, "pick", "PICK A FILE");
          add(kPickFolder, "pick", "PICK A FOLDER");
          add(kData, "pick", "MY DATA FOLDER");
        } else {
          add(kPickFile, "pick", "PICK A FILE");
          add(kPickFolder, "pick", "PICK A FOLDER");
        }
      }
      if (kit_files_ >= 0) {
      } else if (files_pm_ ? !pm_dir_.empty() && (pm_lacks_music_ || pm_lacks_sounds_)
                    : install_.ok && (lacks_music_ || lacks_movies_))  // what the install in use lacks, from the disc
        add(kAddDisc, "disc", "ADD FROM MY DISC", kAddDiscSub);
      add(kBack, "foot", !o_.setup_only ? "BACK" : o_.choose_again && have_files() ? "PLAY" : "QUIT");
      break;
    }
    case kCopies: {  // GAME FILES' list (2026-11-24): a row a copy, the one in use first, then PICK A FILE and BACK
      const int n = std::min<int>(static_cast<int>(copies_.size()), kCopyRows);
      for (int i = 0; i < n; ++i) {
        const Copy& c = copies_[i];
        std::string sub = (files_pm_ ? "Pirate's Moon " : "MechWarrior 3 ") + c.version;
        sub += c.missing.empty() ? " \xc2\xb7 nothing missing" : " \xc2\xb7 missing: ";
        for (size_t k = 0; k < c.missing.size(); ++k) sub += (k ? ", " : "") + c.missing[k];
        if (c.in_use) sub = "IN USE \xc2\xb7 " + sub;
        add(kCopy + i, "copies", c.path, sub, !c.in_use).name = c.in_use ? "IN USE" : "COPY " + std::to_string(i + 1);
      }
      add(kCopyPick, "pick", "PICK A FILE", "An image, a .zip, or Mech3.exe");
      add(kPickFolder, "pick", "PICK A FOLDER", "An installed copy's, or the disc's");
      add(kBack, "foot", "BACK");
      break;
    }
    case kGamePage: {  // a game's page (its gear, 2026-11-24): a row each for its game files and its copies, what each
                       // is and its buttons at its right
      const int i = page_game_;
      if (i < 0) break;
      const std::string key = upgrades::update::game_info(upgrades::update::game_at(i)).key;
      removal_[i] = linked_[i].empty() ? sdlfe::games::Removal() : sdlfe::games::removal_of(linked_[i], upgrades::update::game_at(i));
      rows_.clear(), files_.clear();
      if (page_confirm_) {
        const std::string own = own_files(i);
        own_rest_ = own.empty() ? rekit::InstallFiles() : rekit::install_files(own, sdlfe::games::kInstallMark);
        const bool files = own_rest_.listed;
        const std::vector<std::string>& rest = own_rest_.others;
        std::string stay = "Your pilots, saves, settings and mods still stay";
        if (!rest.empty()) {  // the player's own among them, named (BT-193)
          const auto named = [&](size_t n) { return text_.fit(rest[n], 13, 100); };
          stay = "Not the game's, to \"kept files\": " + named(0);
          if (rest.size() > 1) stay += rest.size() == 2 ? " and " + named(1) : ", " + named(1) + " and " + std::to_string(rest.size() - 2) + " more";
        }
        add(kUninstallGo, "plates", "UNINSTALL", !own.empty() || i > 1 ? "Your game files stay" : "");
        if (files) add(kUninstallAll, "plates", "UNINSTALL AND REMOVE GAME FILES", stay);
        add(kBack, "foot", "KEEP IT");
        buttons_.back().name = "KEEP IT";
        break;
      }
      // The tabs (2.2.0): SETTINGS (the rows below) and WHAT'S NEW (the release notes, page_notes_lines); drawn at
      // the top, last in the keys' order (after BACK), so the rows' order is as before.
      auto tabs = [&] {
        add(kPageTabGame, "tabs", "SETTINGS").kind = page_notes_ ? "flat tab" : "flat tab current";
        add(kPageTabNotes, "tabs", "WHAT'S NEW").kind = page_notes_ ? "flat tab current" : "flat tab";
      };
      tabs();  // the keys go down the page as drawn (BT-117, lead review): the tabs, THE REBUILD, GAME FILES, BACK
      if (page_notes_) {
        add(kBack, "foot", "BACK");
        break;
      }
      auto row = [&](const char* title, const std::string& text, const std::string& path) {
        UiPanel p;
        p.title = title, p.buttons = "r" + std::to_string(rows_.size());
        p.lines = {{text, "text"}, {path, "path", 3}};
        rows_.push_back(p);
      };
      auto button = [&](int id, const char* label, const char* name = "", bool on = true) {  // none under a running game
        Button& b = add(id, ("r" + std::to_string(rows_.size() - 1)).c_str(), label, "", on && !work_ && !running(i));
        b.kind = "flat", b.name = name;
      };
      auto ver = [](const std::string& t) { return t.empty() || t == "unknown" ? std::string() : "Version " + upgrades::update::game_version(t) + ", "; };
      auto sentence = [](std::string t) { return t.empty() ? t : (t[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(t[0]))), t); };
      bool need_missing = false;
      files_ = file_rows(i, &need_missing, &page_first_missing_);
      // THE REBUILD (BT-117, the owner 2026-12-17: "the rebuild should have some kind of clear difference from the
      // others since thats downloaded from github directly"): one panel for the copy PLAY starts, its cover, its state
      // and where it is, LOCATE (a copy already installed, or a release's file) and its one big button.
      {
        using GC = upgrades::update::GameCheck;
        const GC& c = checks_[i];
        const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(i));
        UiPanel p;
        p.title = e.title, p.badge = e.cover.empty() ? std::string() : e.cover + "?66", p.buttons = "r0";
        std::string state, at, at_kind = "path";
        auto folder_of = [](std::string f) {
          if (const size_t in = f.find(".app/Contents/MacOS/"); in != std::string::npos) f.resize(in + 4);
          return fs::path(f).make_preferred().string();
        };
        const bool update = !game_bin(i).empty() && c.kind == GC::kNewer;
        const std::string waiting = update ? " Update " + upgrades::update::game_version(c.release.tag) + " is ready." : std::string(", up to date.");
        if (source_[i] == kBeside) {
          state = sentence(ver(REKIT_LAUNCHER_VERSION) + "part of this package."), at = fs::path(folder_of(game_bin(i))).parent_path().string();
        } else if (source_[i] == kOwnCopy) {
          const std::string v = ver(installed_[i].tag);
          state = (v.empty() ? std::string("Installed") : v.substr(0, v.size() - 2)) + (update ? "." + waiting : waiting);
          if (!linked_[i].empty()) state += " Another copy is linked too.";
          at = "Linked: " + fs::path(folder_of(game_bin(i))).parent_path().make_preferred().string();
        } else if (source_[i] == kLinked) {
          const std::string v = ver(linked_tag_[i]);
          state = (v.empty() ? std::string("Linked") : v.substr(0, v.size() - 2) + ", linked") + "." +
                  (removal_[i].why.empty() ? std::string() : " " + sentence(removal_[i].why) + ".");
          at = "Linked: " + folder_of(linked_[i]);
        } else {
          state = c.kind == GC::kNewer ? "Not installed. Version " + upgrades::update::game_version(c.release.tag) + " is on GitHub."
                                       : c.kind == GC::kAsking  ? std::string("Not installed. Checking GitHub for the newest version...")
                                       : c.kind == GC::kFailed  ? std::string("Not installed. GitHub can't be reached right now.")
                                       : c.kind == GC::kNoRelease ? std::string("Not installed. No download for this computer yet.")
                                                                  : std::string("Not installed.");
          std::vector<std::string> lack;
          for (const std::string& k : e.needs)
            if (upgrades::update::Game g; upgrades::update::game_of_key(k, &g) && static_cast<int>(g) != i && need_where(static_cast<int>(g)).empty())
              lack.push_back(upgrades::update::catalog_game(g).name);
          std::string names;
          for (size_t k = 0; k < lack.size(); ++k) names += (k ? k + 1 == lack.size() ? " and " : ", " : "") + lack[k];
          if (need_missing && !names.empty()) at = "Locate " + names + " below first.", at_kind = "amber";
        }
        p.lines = {{state, "text"}, {at, at_kind, 3}};
        rows_.push_back(p);
        if (source_[i] != kBeside) add(kGameLocate, "r0", "LOCATE", "", !work_ && !running(i)).kind = "flat", buttons_.back().name = "LOCATE THE REBUILD";
        if (source_[i] == kOwnCopy) button(kGameUninstall, "UNINSTALL");
        else if (source_[i] == kLinked) button(kGameUnlink, "UNLINK");
        else if (source_[i] != kBeside)
          button(kGameInstall + i, "DOWNLOAD", "", c.kind == GC::kNewer && !need_missing), buttons_.back().kind = "amber";  // its needs' files first
      }
      // Its GAME FILES rows' buttons, under it: its own row's LOCATE named GAME FILES, a needed game's "<ITS FILES'
      // NAME> FILES", each DOWNLOAD that name and " DOWNLOAD".
      for (size_t k = 0; k < files_.size(); ++k)
        for (const UiLine& l : files_[k].lines) {
          const std::string name = k ? files_[k].title + " FILES" : std::string("GAME FILES");
          Button& b = add(std::atoi(l.kind.c_str()), files_[k].buttons.c_str(), l.text, "", l.keep && !work_ && !running(i));
          b.kind = l.text == "DOWNLOAD" ? "flat want" : "flat", b.name = l.text == "DOWNLOAD" ? name + " DOWNLOAD" : name;
        }
      if (cfg_offered(i)) {  // greyed while the game runs: the game writes its settings when it closes
        Button& b = add(kGameConfigure, "foot", "CONFIGURE", "", !running(i) && !work_);
        if (running(i)) b.tip = "Close the game first", std::printf("mw3: launcher: configure: CONFIGURE greyed: the game is running\n");
      }
      if (ctl_offered(i)) add(kGameControls, "foot", "CONTROLLERS");
      add(kBack, "foot", "BACK");
      break;
    }
    case kControls: {  // a device a plate: SET UP <IT>, what it has; none while the game runs (its exit would write
                       // its file over this one)
      if (ctl_cap_) {
        add(kCtlCancel, "foot", "CANCEL");
        break;
      }
      const bool run = ctl_game_ >= 0 && running(ctl_game_);
      for (size_t d = 0; d <= ctl_pads_.size() && d < 20; ++d) {
        std::string name = "KEYBOARD", state = ctl_toml_.has_table(rekit::kKeyboardTable) ? "Set up" : "The game's keys";
        if (d > 0) {
          const CtlPad& c = ctl_pads_[d - 1];
          name = caps(c.name);
          state = !c.gp ? "Not set up: an unknown controller" : ctl_toml_.has_table(std::string(rekit::kDeviceTable) + "." + c.guid)
                                                                ? "Set up" : "Ready (the game's buttons)";
        }
        Button& b = add(kCtlSetUp + static_cast<int>(d), "plates", "SET UP " + name, run ? "Close the game first" : state, !run);
        if (run) b.tip = "Close the game first";
      }
      if (run) std::printf("mw3: launcher: controls: SET UP greyed: the game is running\n");
      add(kBack, "foot", "BACK");
      break;
    }
    case kDataScreen:
      add(kDataPick, "plates", "MOVE IT TO ANOTHER FOLDER", "Copied, checked, then switched. The old copy goes only if you say so");
      if (data_elsewhere()) add(kDataUsual, "plates", "MOVE IT BACK TO THE USUAL FOLDER");
      add(kBack, "foot", "BACK");
      break;
    case kConfirm:
      if (confirm_go_ == 3) {
        add(kRemoveOld, "go", "REMOVE THE OLD COPY");
        add(kKeepOld, "go", "KEEP IT");
        break;
      }
      if (confirm_go_ == 6) {  // ours: INSTALL FROM A DOWNLOADED FILE, a file nothing could check
        add(kInstallFileGo, "go", "ADD ANYWAY");
        add(kBack, "go", "BACK");
        break;
      }
      if (confirm_go_ == 4) {  // ours: Vulkan
        add(kVulkanAgain, "go", "TRY AGAIN");
        add(kBack, "go", "BACK");
        break;
      }
      if (confirm_go_ == 2) add(kMoveGo, "go", "MOVE");
      else if (confirm_go_ == 1) {  // one plate shows the find; clicking it picks other files (2026-11-21)
        add(kPickOther, "found", found_name_, found_sub_);
        if (confirm_go_ == 1) {  // ours: CHANGE FOLDER, the game files' own folder (2026-11-22)
          add_go(kGo, "INSTALL");
        } else {
          add(kGo, "go", "INSTALL");
          add(kBack, "go", "BACK");
        }
        break;
      } else if (confirm_go_ == 7) {  // a card's first DOWNLOAD: where to (2026-11-22); LOCATE's file: INSTALL (BT-117)
        add_go(kPlaceGo, place_file_ ? "INSTALL" : "DOWNLOAD");
        break;
      } else if (confirm_go_ == 9) {  // ours (2.0.1): a DOWNLOAD's games it needs, and how much may come
        // 2026-11-28: a card's GET <GAME> installs the needs alone (INSTALL); needs that cannot come now leave the game
        // alone to install (INSTALL ANYWAY), or nothing to do from a card (BACK only).
        const bool none = needs_missing_.empty();
        if (!(none && needs_play_)) {
          add(kNeedsGo, "go", none ? "INSTALL ANYWAY" : needs_play_ ? "INSTALL" : "INSTALL ALL").kind = "amber";
          first_focus = static_cast<int>(buttons_.size()) - 1;
        }
        add(kBack, "go", none && needs_play_ ? "BACK" : "CANCEL");
        break;
      } else if (confirm_go_ == 8) {  // ours: no music came out of ADD FROM MY DISC's pick (2026-11-24)
        add(kPlayNoMusic, "plates", "PLAY WITHOUT MUSIC").kind = "amber";
        first_focus = 0;
        add(kPickOther, "pick", "PICK A FILE", "An image, a .zip, or any file of it");
        add(kPickFolder, "pick", "PICK A FOLDER", "The disc's, or its image's");
        add(kBack, "foot", "BACK");
        break;
      }
      add(kBack, "go", "BACK");
      break;
    case kWorking:
      add(kCancel, "foot", "CANCEL");
      break;
    case kUpdateScreen: {
      // Two buttons (2026-11-23: "just a back and an update button"); long notes scroll with the wheel.
      add(kUpdateGo, "foot", "UPDATE");
      add(kUpdateNotNow, "foot", "BACK");
      break;
    }
    case kNotes: {
      // Placed after the notes' measured height (notes_layout): the status line and the buttons never land on them.
      const NotesLayout n = notes_layout();
      std::printf("mw3: launcher: notes: %zu at size %d and width %d, the status line at y %d, ADD FROM MY DISC at %d, OK at %d, %s\n", notes_.size(), n.size,
                  n.width, n.status_y, n.add_y, n.ok_y, n.fits ? "above the buttons" : "into the buttons");  // for the checks
      if (n.add_y >= 0) add(kAddDisc, "disc", "ADD FROM MY DISC", kAddDiscSub);
      add(kNotesOk, "foot", "OK");
      break;
    }
  }
  if (quit_box_) {  // over any screen, which waits
    for (Button& b : buttons_) b.enabled = false;
    add(kQuitStay, "quit", "KEEP GOING").kind = "amber", first_focus = static_cast<int>(buttons_.size()) - 1, asked_focus = -1;
    add(kQuitStop, "quit", "QUIT AND STOP").kind = "flat";
  } else if (quit_from_ >= 0) {
    for (size_t b = 0; b < buttons_.size() && asked_focus < 0; ++b)
      if (buttons_[b].id == quit_from_ && buttons_[b].enabled) asked_focus = static_cast<int>(b);
    quit_from_ = -1;
  }
  {  // the screen and its plates (the checks follow them)
    static const char* const kNames[] = {"main", "find", "confirm", "work", "notes", "data", "update", "copies", "game", "controls"};
    std::string labels;
    for (const Button& b : buttons_) labels += (labels.empty() ? "" : ", ") + b.log_name();
    std::printf("mw3: launcher: screen %s: %s\n", kNames[screen_], labels.c_str());
    if (const int g = header_game(); g >= 0) std::printf("mw3: launcher: header %s\n", header_name(g));
    for (const UiPanel& f : screen_ == kGamePage ? files_ : std::vector<UiPanel>()) {  // BT-112/117: its GAME FILES rows
      std::string said;
      for (const UiLine& l : f.lines) said += (said.empty() ? "" : " ") + l.text + (l.keep ? "" : " (dim)");
      std::printf("mw3: launcher: game files: %s | %s | %s | %s\n", f.title.c_str(), f.tag.c_str(), f.desc.c_str(), said.c_str());
    }
    for (const Button& b : buttons_)
      if (screen_ == kGamePage && b.id >= kGameInstall && b.id < kGameInstall + upgrades::update::kMaxGames && b.log_name() == "DOWNLOAD") std::printf("mw3: launcher: game files: DOWNLOAD %s\n", b.enabled ? "lit" : "dim");
    for (const UiPanel& r : screen_ == kGamePage ? rows_ : std::vector<UiPanel>()) {  // BT-117: THE REBUILD
      std::string said;
      for (const Button& b : buttons_)
        if (b.group == r.buttons) said += (said.empty() ? "" : " ") + b.label + (b.enabled ? "" : " (dim)");
      std::printf("mw3: launcher: rebuild: %s | %s | %s | %s\n", r.title.c_str(), r.lines[0].text.c_str(), r.lines[1].text.c_str(), said.empty() ? "-" : said.c_str());
    }
  }
  int kept = -1, beside = -1;  // beside: its button gone (an UPDATE that was made): the first of its row
  for (size_t b = 0; b < buttons_.size() && same; ++b) {
    if (kept < 0 && buttons_[b].id == kept_id) kept = static_cast<int>(b);
    if (beside < 0 && buttons_[b].group == kept_group && buttons_[b].enabled) beside = static_cast<int>(b);
  }
  hot_ = -1, follow_ = false;
  focus_ = asked_focus >= 0 ? asked_focus : kept >= 0 && buttons_[kept].enabled ? kept : first_focus >= 0 ? first_focus : kept >= 0 ? kept : beside;
}

// The game a screen sets up (0 MechWarrior 3, 1 Pirate's Moon, 2 MW1 Remake, 3 MechWarrior (1989)), its full title in
// the header (2026-11-22); -1 the launcher's own (the cards, its update, a download picked before it is read).
int Launcher::header_game() const {
  switch (screen_) {
    case kMain:
    case kUpdateScreen: return -1;
    case kGamePage: return page_game_;
    case kControls: return ctl_game_;
    case kConfirm:
      if (confirm_go_ == 4 || confirm_go_ == 6) return -1;  // Vulkan's question; a game's download, checked
      if (confirm_go_ == 7) return place_game_;              // a card's INSTALL: where to
      if (confirm_go_ == 9) return needs_game_;              // a DOWNLOAD's games it needs (2.0.1)
      if (confirm_go_ == 8) return files_pm_ ? 1 : 0;        // no music in ADD FROM MY DISC's pick
      break;
    case kWorking:
      if (!work_) break;
      switch (work_->kind) {
        case Work::kUpdateDownload:
        case Work::kGameFileCheck: return -1;
        case Work::kGameInstall: return work_game_;
        case Work::kUninstall: return page_game_;
        default: break;
      }
      break;
    default: break;
  }
  return kit_files_ >= 0 ? kit_files_ : files_pm_ ? 1 : 0;
}

// BEFORE YOU PLAY by measure (the playtest, W3: the status line "No disc in a drive ..." was at a fixed
// place and landed on the last lines of a long note; several notes at once are the worst case). The buttons
// keep their places (the frame's bottom edge is just under OK). The notes are drawn at the first of six
// forms (wider first, then smaller) at which they and the status line (a line's room kept for it whenever ADD FROM MY DISC is there, so
// the notes do not change size when it speaks) end above the first button; the status line goes under the
// notes. `fits` false: even the smallest runs into the button (said in the log; no note is cut).
Launcher::NotesLayout Launcher::notes_layout() {
  const bool add = files_pm_ ? pm_lacks_music_ || pm_lacks_sounds_ : lacks_music_ || lacks_movies_;  // what the install lacks, from the disc (lead, 2026-11-02)
  const int status_lines = std::max(add ? 1 : 0, status_.empty() ? 0 : static_cast<int>(text_.wrap(status_, 13, 480).size()));
  const int status_h = status_lines * text_.line_skip(13);
  NotesLayout l;
  l.add_y = add ? 318 : -1, l.ok_y = 384;
  const int bottom = (add ? l.add_y : l.ok_y) - 6;
  // Wider before smaller: the panel is the frame's whole width at this height.
  static constexpr int kTries[][2] = {{14, 470}, {14, 600}, {14, 700}, {13, 700}, {12, 700}, {11, 700}};
  for (const auto& t : kTries) {
    const int size = t[0];
    l.size = size, l.width = t[1], l.gap = size >= 14 ? 14 : size >= 12 ? 10 : 7;
    int h = 0;
    for (const std::string& n : notes_) h += static_cast<int>(text_.wrap(n, size, l.width).size()) * text_.line_skip(size) + l.gap;
    l.status_y = kNotesTop + h - l.gap + (status_lines ? 8 : 0);
    l.fits = l.status_y + status_h <= bottom;
    if (l.fits) break;
  }
  return l;
}

// The line on a card fetching its game files: the step (its game's search names its own) and how far.
std::string Launcher::original_line() {
  own::Progress pr;
  if (work_) {
    std::lock_guard<std::mutex> g(work_->m);
    pr = work_->progress;
  }
  std::string w = pr.stage.empty() ? std::string("Getting its game files") : pr.stage;
  if (pr.fraction > 0) w += " \xc2\xb7 " + std::to_string(static_cast<int>(pr.fraction * 100 + 0.5)) + "%";
  return w;
}

// What the screens show now (assets/launcher/ui/launcher.rml places it).
UiModel Launcher::model() {
  static const char* const kNames[] = {"main", "find", "confirm", "work", "notes", "data", "update", "copies", "game", "controls"};
  UiModel m;
  m.screen = kNames[screen_];
  // Every message has an area of its own and never runs under a button (2026-11-28): wrapped there, and cut with
  // "..." past its last line, the whole of it in the log (once). Measured a little narrower than the area, so the
  // drawn lines at any scale are no more than counted.
  static std::set<std::string> cut_logged;
  auto cut = [&](const std::string& s, int size, int width, int lines, const char* where) {
    bool was = false;
    const std::string c = clip_lines(s, std::max(1, lines), width * 24 / 25, [&](const std::string& t) { return text_.width(t, size); }, &was);
    if (was && cut_logged.insert(std::string(where) + "\n" + s).second) std::printf("mw3: launcher: cut to fit (%s): %s\n", where, s.c_str());
    return c;
  };
  for (size_t i = 0; i < buttons_.size(); ++i) {
    const Button& b = buttons_[i];
    m.buttons[b.group].push_back({static_cast<int>(i), b.label, b.sub, b.kind, b.enabled, static_cast<int>(b.sub_keep), b.right, b.img, b.tag, b.act});
  }
  m.rows = rows_;
  m.files = screen_ == kGamePage ? files_ : std::vector<UiPanel>();  // its words fitted as drawn (<fit>)
  for (UiPanel& p : m.rows)
    for (UiLine& l : p.lines) l.text = body_.fit(l.text, 12, kRowWidth, l.keep);
  m.panels = panels_;  // kept on the other screens: the list stays as it was scrolled
  m.empty = panels_.empty() ? empty_words_ : std::string();
  if (screen_ == kMain && sel_panel_ >= 0 && sel_panel_ < static_cast<int>(m.panels.size())) m.banner = m.panels[sel_panel_];
  m.status = status_, m.status_kind = status_good_ ? "good" : "bad";
  if (screen_ == kMain && original_auto_ && work_ && original_panel_ >= 0 && original_panel_ < static_cast<int>(m.panels.size()) &&
      !m.panels[original_panel_].lines.empty())
    m.panels[original_panel_].lines[0].text = body_.fit(original_line(), 12, kAboutWidth);
  if (screen_ == kMain && original_panel_ >= 0 && original_panel_ == sel_panel_ && original_panel_ < static_cast<int>(m.panels.size()))
    m.banner = m.panels[original_panel_];
  // A game's own setup (mw3 or mw3pm started without the launcher): headed with that game, its badge and name (the kit
  // names no game). In the launcher every screen is headed BATTLETECH, the game a screen is for named under it
  // (2026-11-24: "launcher yes, game no").
  const int game = header_game();
  m.heading = sdlfe::family::get().title, m.head = screen_ == kMain ? "main" : "launcher";
  if (game >= 0 && (o_.setup_only || o_.pm)) {
    const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(game));
    m.head = "game", m.heading = e.heading, m.badge = e.cover.empty() ? std::string() : e.cover + "?64";  // its cover, never its badge (2.5.0)
    m.heading_kind = text_.width(m.heading, 36) > 520 ? "own long" : "own";  // the longer titles kept off the hazard stripes
  } else if (game >= 0) {
    m.game = header_name(game), m.heading_kind = "with";
    // Its cover in the emblem's place (2.5.0, BT-105); a catalog without covers keeps the emblem.
    const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(game));
    if (!e.cover.empty()) m.badge = e.cover + "?66";
  }
  auto upper = [](std::string n) {
    for (char& ch : n) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return n;
  };
  switch (screen_) {
    case kMain:
      m.package = package_words();  // the package's own version (the games' are on their panels)
      if (settings_open_) m.drop = "settings";
      if (upd_box_ == kAskBox) {
        m.variant = "updates", m.title = "UPDATE ALL?", m.text = "Untick any you want to leave for now.";
      } else if (upd_box_ != kNoBox) {  // each at work or done, in columns (2026-11-29: flush left), and the press's one bar
        m.variant = upd_box_ == kRunBox ? "updating" : "updated", m.title = upd_box_ == kRunBox ? "UPDATING" : "UPDATES";
        bool waits = false, failed = false;
        for (const UpdateRow& r : upd_rows_) {
          m.items.push_back({r.name, r.from.empty() ? r.to : r.from + " \xe2\x86\x92 " + r.to, update_words(r), update_kind(r)});
          waits = waits || (r.game < 0 && r.state == UpdateRow::kWaiting), failed = failed || r.state == UpdateRow::kFailed;
        }
        if (upd_box_ == kEndBox && waits && failed) m.text = "One didn't update, so the launcher waits for you: it restarts.";
        if (job_) m.fraction = static_cast<float>(std::clamp(job_->view(static_cast<double>(SDL_GetTicks()) / 1000.0).fraction, 0.0, 1.0));
      }
      break;
    case kSetupScreen:
      m.words = kit_files_ >= 0 ? kit_ask_.find_words : std::string(files_pm_ ? kFindWordsPm : kFindWords);
      if (!status_.empty()) break;
      m.status_kind = "use";
      if (kit_files_ >= 0) {
        if (kit_set_up(kit_files_))
          m.status = text_.fit("In use: " + (kit_status_[kit_files_].data.empty() ? std::string() : kit_status_[kit_files_].data + ", ") + kit_status_[kit_files_].where, 13, 480);
      } else if (files_pm_ ? !pm_dir_.empty() : install_.ok) {  // GAME FILES: the one in use, and what it lacks
        m.status = text_.fit(files_pm_ ? pm_in_use() : in_use(), 13, 480);
      }
      break;
    case kGamePage: {
      const int i = page_game_;
      if (i < 0) break;
      const std::string name = upper(upgrades::update::game_info(upgrades::update::game_at(i)).name);
      const std::string own_dir = (fs::path(game_root(i)) / upgrades::update::game_info(upgrades::update::game_at(i)).key).make_preferred().string();
      if (page_confirm_) {
        m.variant = "ask", m.title = "UNINSTALL " + name + "?";
        using Rm = sdlfe::games::Removal;
        if (!remove_linked_) m.lines.push_back({"Removes " + text_.fit(own_dir, 13, 400, 3), ""});
        else if (removal_[i].how == Rm::kSetup) m.lines.push_back({"Runs its own uninstaller: " + text_.fit(removal_[i].path, 13, 320, 3), ""});
        else m.lines.push_back({"Moves " + text_.fit(removal_[i].path, 13, 340, 3) + " to the trash", ""});
        const std::string files = own_files(i);
        if (!files.empty() && !own_rest_.listed) m.lines.push_back({"No list says which files are the game's, so these stay: " + text_.fit(files, 13, 200, 3), "dim"});
        else if (!files.empty()) m.lines.push_back({"Its game files: " + text_.fit(files, 13, 400, 3), "dim"});
        else if ((i == 0 || i == 1) && !game_bin(2).empty()) m.lines.push_back({"MechWarrior 1 Remake plays these game files too, so they stay.", "dim"});
        m.lines.push_back({std::string(has_installed_[i] && !linked_[i].empty() ? "Your other copy, p" : "Your p") + "ilots, saves, settings and mods stay.", "dim"});
      }
      if (m.lines.size() > 3) m.lines.resize(3);
      for (UiLine& l : m.lines) l.text = text_.fit(l.text, 13, 480);
      m.status = cut(status_, 13, 480, page_notes_ && !page_confirm_ ? 1 : 3, "game page");  // clear of "Scroll for more"
      if (page_notes_ && !page_confirm_) {
        m.variant = "notes", m.page_notes = page_notes_lines(i);
        static std::string logged;  // the lines in the log once a change (the checks read them)
        std::string all;
        for (const UiLine& l : m.page_notes) all += "mw3: launcher: whats new: " + l.kind + ": " + l.text + "\n";
        if (all != logged) logged = all, std::fputs(all.c_str(), stdout);
      }
      break;
    }
    case kCopies:
      m.title = files_pm_ ? "PIRATE'S MOON ON THIS COMPUTER" : "MECHWARRIOR 3 ON THIS COMPUTER";
      m.words = "Pick the copy to use: it is copied into the game's folder, with its music and movies.";
      break;
    case kNotes: {
      const NotesLayout l = notes_layout();
      m.notes = notes_;
      m.notes_size = l.size, m.notes_width = l.width, m.notes_gap = l.gap, m.notes_line = text_.line_skip(l.size);
      if (!l.fits && !m.status.empty())  // what is left above ADD / OK
        m.status = cut(m.status, 13, 480, ((l.add_y >= 0 ? l.add_y : l.ok_y) - 6 - l.status_y) / std::max(1, text_.line_skip(13)), "notes");
      break;
    }
    case kConfirm:
      m.words = confirm_text_, m.variant = "ask";
      if (confirm_go_ != 7) m.status.clear();
      if (confirm_go_ == 1) {  // over and under the find's plate; where to on a line of its own, fitted
        m.variant = "found", m.title = "USE THESE GAME FILES?";
        m.path = "Into " + text_.fit(confirm_into_, 14, 440, 3);
      } else if (confirm_go_ == 7 && place_game_ >= 0) {  // a card's first INSTALL: where to
        m.variant = "place";
        m.title = place_file_ ? "INSTALL " + upper(upgrades::update::game_info(upgrades::update::game_at(place_game_)).name) + " FROM " +
                                    upper(fs::u8path(install_file_).filename().string()) + "?"
                              : "DOWNLOAD " + upper(upgrades::update::game_info(upgrades::update::game_at(place_game_)).name) + " " +
                                    upgrades::update::game_version(checks_[place_game_].release.tag) + "?";
        m.words = "The game and its game files go into this folder. Your pilots, saves, settings and mods stay in your user folder.";
        if (place_files_) {  // BT-117: a files row's DOWNLOAD
          const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(place_game_));
          m.title = "DOWNLOAD " + upper(e.files_title.empty() ? e.title : e.files_title) + "?";
          m.words = "The original game files go into the install folder inside this one. Beside the game unless you change it.";
        }
        if (place_.empty() && !family_why_[place_game_].empty()) {  // the family folder's fallback (2026-11-28), said where it shows
          std::string why = family_why_[place_game_];
          why[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(why[0])));
          m.words += " " + why + ".";
        }
        m.path = text_.fit(fs::path(place_.empty() ? family_[place_game_] : place_).make_preferred().string(), 14, 440, 3);
      } else if (confirm_go_ == 9 && needs_game_ >= 0) {
        m.title = "DOWNLOAD " + upper(upgrades::update::catalog_game(upgrades::update::game_at(needs_game_)).name) + "?";
        m.variant = "ask titled";  // its question under the title
      } else if (confirm_go_ == 8) {
        m.variant = "nomusic", m.title = "NO MUSIC ADDED";
      } else if (confirm_go_ == 4 || confirm_go_ == 6) {
        m.variant = "ask long";
      }
      break;
    case kUpdateScreen: {  // the newer release's notes (the wheel scrolls them) and the question
      const std::string version = update_ ? upgrades::update::plain_version(update_->release.tag) : std::string();
      m.title = sdlfe::family::get().title + " LAUNCHER " + version;
      m.notes = update_lines_;
      m.words = !status_.empty() ? cut(status_, 13, 500, 2, "update") : "Update the launcher to " + version + "? Your games, mods, pilots, saves and settings are kept.";
      if (status_.empty()) m.status_kind = "good";
      break;
    }
    case kControls: {
      const std::string game = ctl_game_ >= 0 ? upgrades::update::catalog_game(upgrades::update::game_at(ctl_game_)).name : std::string();
      m.title = "CONTROLLERS";
      if (!ctl_cap_) {
        m.words = "Set up a controller or the keyboard for " + game + ": press each button it asks for. Hold a button to skip one "
                  "that can be skipped. In the game, the controller's hotkey and its top button open the menu; the hotkey and "
                  "Start held a second quit.";
        if (ctl_pads_.empty()) m.path = "No controller is connected.";
        break;
      }
      const rekit::Capture& c = *ctl_cap_;
      const std::string who = ctl_dev_ == 0 ? std::string("THE KEYBOARD") : caps(ctl_pads_[static_cast<size_t>(ctl_dev_ - 1)].name);
      m.words = "Setting up " + who + (ctl_generic_ ? ": its layout first, then the game's buttons." : ".");
      if (!c.done()) {
        const rekit::CaptureStep& s = c.steps()[c.at()];
        m.path = (s.stick ? "MOVE THE STICK FOR " : "PRESS ") + s.label;
        m.words += " Step " + std::to_string(c.at() + 1) + " of " + std::to_string(c.steps().size()) + "." +
                   (s.skippable ? ctl_dev_ == 0 ? " Hold any key to skip this one." : " Hold any button to skip this one." : "");
        const double held = c.hold(SDL_GetTicks());
        if (held > 0) m.path += "  " + std::string(static_cast<size_t>(held * 10), '|');
      }
      m.words += ctl_dev_ == 0 ? " Every key is the game's here: CANCEL with the mouse or a controller's B." : " Esc on the keyboard stops it.";
      if (!ctl_said_.empty()) status_ = ctl_said_, status_good_ = !ctl_said_bad_;
      m.status = status_, m.status_kind = status_good_ ? "good" : "bad";
      break;
    }
    case kDataScreen:
      m.words = "Your settings, pilots, saved games and converted movies are in:";
      m.path = text_.fit(files_wd(), 14, 480);
      break;
    case kWorking: {
      own::Progress p;
      if (work_) {
        std::lock_guard<std::mutex> g(work_->m);
        p = work_->progress, m.title = work_->title;
      }
      if (job_) {  // a press's one bar: its line, its part
        const job::View v = job_->view(static_cast<double>(SDL_GetTicks()) / 1000.0);
        p.fraction = v.fraction, p.stage = v.line, p.message = v.part;
      }
      m.fraction = static_cast<float>(std::clamp(p.fraction, 0.0, 1.0));
      m.percent = std::to_string(std::lround(p.fraction * 100)) + "%", m.stage = p.stage, m.message = p.message;
      break;
    }
  }
  if (!shot_words_.empty()) m.words = shot_words_;
  switch (screen_) {  // each message cut to its area (launcher.rcss places them)
    case kMain:  // the top line: right of BATTLETECH, 3 lines
      m.status = cut(m.status, 12, 768 - 46 - 12 - text_.width(m.heading, 30) - 20, 3, "top");
      break;
    case kSetupScreen:  // the box (3 lines), the slot above FIND THE GAME (2)
      m.words = cut(m.words, 13, 480, 3, "find words"), m.status = cut(m.status, 13, 480, 2, "find");
      break;
    case kDataScreen:  // under the plates: two plates leave a line
      if (m.buttons.count("plates") && m.buttons["plates"].size() > 1) m.variant = "two";
      m.status = cut(m.status, 13, 480, m.variant == "two" ? 1 : 2, "data");
      break;
    case kConfirm: {  // the answer's words, its folder and its status above the answers' buttons
      const bool found = m.variant == "found", place = m.variant == "place", nomusic = m.variant == "nomusic";
      const bool long_ask = m.variant == "ask long", titled = m.variant == "ask titled";
      const int top = found ? 144 : place ? 88 : nomusic ? 64 : titled ? 76 : 40, below = found ? 247 : place ? 237 : nomusic ? 153 : long_ask ? 241 : 203;
      const int size = found ? 14 : nomusic ? 15 : place ? 14 : 16, line = (size * 157 + 50) / 100;  // .part's line-height 1.57
      int room = below - top - 4;
      if (!m.path.empty()) room -= (place ? 22 : 7) + 22;
      if (!m.status.empty()) {
        m.status = cut(m.status, 13, 460, room >= 6 + 2 * 21 + 2 * line ? 2 : 1, "ask");
        room -= 6 + static_cast<int>(wrap_lines(m.status, 460 * 24 / 25, [&](const std::string& t) { return text_.width(t, 13); }).size()) * 21;
      }
      m.words = cut(m.words, size, found ? 540 : 460, room / line, "ask words");
      break;
    }
    case kWorking:  // a line for the step, five for its part
      m.stage = cut(m.stage, 13, 640, 1, "work"), m.message = cut(m.message, 10, 640, 5, "work part");
      break;
    default:
      break;
  }
  if (quit_box_) {  // its bar: the one it covers, still moving
    m.quit = "QUIT NOW?", m.quit_text = quit_words();
    double at = 0;
    if (work_) {
      std::lock_guard<std::mutex> g(work_->m);
      at = work_->progress.fraction;
    }
    if (job_) at = job_->view(static_cast<double>(SDL_GetTicks()) / 1000.0).fraction;
    m.quit_fraction = static_cast<float>(std::clamp(at, 0.0, 1.0));
  }
  // Left on screen while the system's picker comes up.
  if (ask_pending_) m.picker = ask_is_folder_ ? "Opening the folder picker..." : "Opening the file picker...";
  return m;
}

// The screen as it is now, laid out and drawn (not yet shown).
void Launcher::draw() {
  sync_ui();
  ui_.render();
}

// What the document shows brought up to date: before it is drawn, and before the mouse asks what it is over.
void Launcher::sync_ui() {
  if (follow_ && focus_ < 0) hot_ = ui_.over();
  const int hot = focus_ >= 0 ? focus_ : hot_;
  const int lit = hot >= 0 && hot < static_cast<int>(buttons_.size()) && buttons_[hot].enabled ? hot : -1;
  ui_.show(model(), lit);
  if (ui_.update()) ui_.show(model(), lit), ui_.update();
  ui_stale_ = false;
}

// A frame at the layout's own size, saved (checks).
void Launcher::save_frame(const std::string& path) {
  SDL_Texture* t = SDL_CreateTexture(ren_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W, H);
  SDL_SetRenderTarget(ren_, t);
  draw();
  SDL_Surface* s = t ? SDL_RenderReadPixels(ren_, nullptr) : nullptr;
  SDL_SetRenderTarget(ren_, nullptr);
  if (SDL_Surface* c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_XRGB8888) : nullptr) SDL_SaveBMP(c, path.c_str()), SDL_DestroySurface(c);
  if (s) SDL_DestroySurface(s);
  if (t) SDL_DestroyTexture(t);
  sync_ui();
}

// MW3_LAUNCHER_MOUSE (checks): "move 712,130;click 712,130;wheel -2;down 800,120;up 800,300;still 712,130" (a click with
// no move before it), "key Escape;wait /file" (a key; held until that file is there) and "close;quit" (BT-196), a step a few frames, at
// the layout's 854x480, as the window's own events.
void Launcher::mouse_steps() {
  static const char* const at = sdlfe::family::sdl_env("LAUNCHER_MOUSE");
  static std::string left = at ? at : "";
  if (left.empty() || frames_ % 6 != 5) return;
  const size_t end = left.find(';');
  const std::string step = left.substr(0, end);
  std::error_code ec;
  if (step.rfind("wait ", 0) == 0 && !fs::exists(step.substr(5), ec)) return;  // held until that file is there
  left = end == std::string::npos ? std::string() : left.substr(end + 1);
  if (step == "close" || step == "quit") {  // the window's X; the Mac's Cmd+Q or its Dock's Quit
    std::printf("mw3: launcher: step %s\n", step.c_str());
    SDL_Event e{};
    e.type = step == "close" ? SDL_EVENT_WINDOW_CLOSE_REQUESTED : SDL_EVENT_QUIT;
    if (step == "close") e.window.windowID = SDL_GetWindowID(win_);
    SDL_PushEvent(&e);
    return;
  }
  if (step.rfind("key ", 0) == 0) {  // a key pressed, by SDL's name for it ("key Escape")
    const int at = focus_ >= 0 ? focus_ : hot_;
    std::printf("mw3: launcher: %s, at %s\n", step.c_str(), at >= 0 && at < static_cast<int>(buttons_.size()) ? buttons_[at].log_name().c_str() : "(none)");
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN, e.key.windowID = SDL_GetWindowID(win_), e.key.key = SDL_GetKeyFromName(step.c_str() + 4), e.key.down = true;
    SDL_PushEvent(&e);
    e.type = SDL_EVENT_KEY_UP, e.key.down = false;
    SDL_PushEvent(&e);
    return;
  }
  char what[16] = {};
  float x = 0, y = 0;
  if (std::sscanf(step.c_str(), "%15s %f,%f", what, &x, &y) < 2) return;
  int w = W, h = H;
  SDL_GetWindowSize(win_, &w, &h);
  const float k = std::min(static_cast<float>(w) / W, static_cast<float>(h) / H);
  const std::string_view v = what;
  const Uint8 v_clicks = v == "dclick" ? 2 : 1;  // dclick: a double-click's second (2.5.0, a cover)
  auto push = [&](Uint32 type) {
    SDL_Event e{};
    e.type = type;
    if (type == SDL_EVENT_MOUSE_WHEEL) e.wheel.windowID = SDL_GetWindowID(win_), e.wheel.y = x;
    else if (type == SDL_EVENT_MOUSE_MOTION) e.motion.windowID = SDL_GetWindowID(win_), e.motion.x = x * k, e.motion.y = y * k;
    else
      e.button.windowID = SDL_GetWindowID(win_), e.button.button = SDL_BUTTON_LEFT, e.button.x = x * k, e.button.y = y * k,
      e.button.clicks = v_clicks;
    SDL_PushEvent(&e);
  };
  std::printf("mw3: launcher: mouse: %s, over %s\n", step.c_str(), hot_ >= 0 ? buttons_[hot_].log_name().c_str() : "nothing");
  if (v == "wheel") return push(SDL_EVENT_MOUSE_WHEEL);
  if (v != "still") push(SDL_EVENT_MOUSE_MOTION);  // still: a click with no move before it
  if (v == "down" || v == "click" || v == "dclick" || v == "still") push(SDL_EVENT_MOUSE_BUTTON_DOWN);
  if (v == "up" || v == "click" || v == "dclick" || v == "still") push(SDL_EVENT_MOUSE_BUTTON_UP);
}

void Launcher::ask_file(int what, const SDL_DialogFileFilter* filters, int n) {
  {
    std::lock_guard<std::mutex> g(pick_.m);
    pick_.what = what, pick_.path.clear(), pick_.answered = pick_.cancelled = false;
  }
  asking_ = ask_pending_ = true, ask_shown_ = ask_is_folder_ = false;
  ask_link_ = what == kGameLink || what == kGameLocate;
  ask_filters_ = filters, ask_filter_count_ = n;
}
void Launcher::ask_folder(int what) {
  {
    std::lock_guard<std::mutex> g(pick_.m);
    pick_.what = what, pick_.path.clear(), pick_.answered = pick_.cancelled = false;
  }
  asking_ = ask_pending_ = ask_is_folder_ = true, ask_shown_ = false;
  ask_link_ = false;
}
// The system's picker, once the frame with its notice is on screen (run).
// MW3_LAUNCHER_PICKER=cancel (checks): no window, the ask answered as cancelled
// (=path:<file>, answered with that file);
// MW3_LAUNCHER_PICKER_SHOT: the frame on screen at the ask, saved.
void Launcher::open_picker() {
  if (const char* shot = sdlfe::family::sdl_env("LAUNCHER_PICKER_SHOT")) save_frame(shot);
  ask_pending_ = false, ask_at_ = SDL_GetTicksNS();
  std::printf("mw3: launcher: the %s picker asked for\n", ask_is_folder_ ? "folder" : "file");
  const char* check = sdlfe::family::sdl_env("LAUNCHER_PICKER");
  if (check && std::strcmp(check, "cancel") == 0) Pick::done(&pick_, nullptr, 0);
  else if (check && std::strncmp(check, "path:", 5) == 0) {  // checks: the picker's answer as given
    const char* list[] = {check + 5, nullptr};
    Pick::done(&pick_, list, 0);
  }
  else {
    std::string start;  // only for the system's picker: a check reads nothing of the computer's
    if (ask_link_ && page_game_ >= 0) {
      const upgrades::update::Game g = upgrades::update::game_at(page_game_);
      const sdlfe::pick_start::Start s = sdlfe::pick_start::find(g, sdlfe::pick_start::looks());
      std::printf("mw3: launcher: games: %s: the picker starts at %s (%s)\n", upgrades::update::game_info(g).key,
                  s.path.empty() ? "its own default" : s.path.c_str(), s.source.c_str());
      start = s.path;
    }
    if (!sdlfe::open_picker({ask_is_folder_ ? sdlfe::PickerKind::kOpenFolder : sdlfe::PickerKind::kOpenFile, Pick::done,
                             &pick_, win_, ask_filters_, ask_filter_count_, start.empty() ? nullptr : start.c_str()}))
      std::printf("mw3: launcher: no picker in a run no player is at: cancelled\n");
  }
  std::printf("mw3: launcher: the picker's call took %.0f ms\n", static_cast<double>(SDL_GetTicksNS() - ask_at_) / 1e6);
}

// A picked path: what the button that asked does with it.
void Launcher::picked(int what, const std::string& path) {
  // Before Windows 10 1903 such a name cannot be used (docs/program.md, Names on Windows).
  if (!own::narrow_paths_utf8() && !std::all_of(path.begin(), path.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) {
    status_ = "This version of Windows needs a folder with plain English letters in its name.", status_good_ = false;
    layout();
    return;
  }
  if (what == kGameLink) return link_picked(path);
  if (what == kGameLocate) {  // BT-117: a release's file is installed (into a folder asked for), anything else linked
    if (!release_file(path)) return link_picked(path);
    what = kInstallFile, locate_game_ = page_game_, place_file_ = false;
  }
  if (what == kInstallFile) {  // its SHA256SUMS line looked for on the worker (the file may be large)
    install_file_ = path;
    work_ = std::make_unique<Work>();
    work_->kind = Work::kGameFileCheck;
    auto check = file_check_ = std::make_shared<sdlfe::games::FileCheck>();
    work_->start("CHECKING THE FILE", [path, check](const own::ProgressFn& f) {
      f(own::Progress{"Checking " + fs::path(path).filename().string(), 0.5, ""});
      *check = sdlfe::games::check_file(path);
      own::Result r;
      r.ok = check->kind != sdlfe::games::FileCheck::kMismatch, r.summary = check->words;
      return r;
    });
    screen_ = kWorking, layout();
    return;
  }
  if (what == kInstallTo) {  // the game's own folder: the card INSTALL's (confirm 7) or the game files' (confirm 1)
    const int game = confirm_go_ == 7 ? place_game_ : kit_files_ >= 0 ? kit_files_ : files_pm_ ? 1 : 0;
    if (game < 0) return layout();
    const std::string dir = fs::path(sdlfe::games::game_folder_in(path, upgrades::update::game_at(game))).make_preferred().string();
    std::printf("mw3: launcher: %s goes into %s\n", upgrades::update::game_info(upgrades::update::game_at(game)).name, dir.c_str());
    if (confirm_go_ == 7) place_ = dir;
    else files_into_ = dir, files_confirm_text();
    status_.clear(), focus_ = -1;  // INSTALL picked next, not CHANGE FOLDER again
    return layout();
  }
  if (what == kDataPick)
    return ask_move(rekit::data_folder::destination(path, files_usual(), files_pm_ ? "Pirate's Moon Data" : "MechWarrior 3 Data"));
  if (what == kPoint && kit_files_ >= 0) return kit_look(path);  // the game knows what a pick is
  if (what == kPoint) return look_at(path);  // b6: the game's --look takes any pick, as a kit game's does
  if (what == kAddDisc) return add_disc(path);
  layout();
}

// What the install lacks (the movies left on the CD, the music), taken from
// The disc, a disc image or the disc's folder (setup::add_from_disc).
void Launcher::add_disc(const std::string& source) {
  if (screen_ != kConfirm) disc_back_ = screen_;  // PICK A FILE on the no-music dialog: where the first pick came from
  disc_music_ = files_pm_ ? pm_lacks_music_ : lacks_music_;
  if (extras_served()) return served_work(Work::kAddDisc, "ADDING FROM YOUR DISC", {"--add", source});
  older_game(files_pm_ ? 1 : 0);  // b6: only a game that serves its setup adds from its disc
}

// The notes for the install now there (launcher_notes): what it lacks.
void Launcher::notes_refresh() {
  notes_.clear();
  lacks_music_ = lacks_movies_ = false;
  if (!install_.ok) return;
  status_refresh(0);
  if (!status_for(0, install_.dir)) return notes_refresh_older();
  // b2: its status's: the start check's notes_once first, then launcher_notes', shown here in the order before (the
  // music's folder shortened to fit), the check's last.
  const rekit::Status& s = kit_status_[0];
  lacks_music_ = std::find(s.lacks.begin(), s.lacks.end(), "music") != s.lacks.end();
  lacks_movies_ = std::find(s.lacks.begin(), s.lacks.end(), "movies") != s.lacks.end();
  if (!s.lacks.empty()) std::printf("mw3: launcher: games: mw3: lacks %s\n", own_join(s.lacks).c_str());
  const std::string md = media();
  const std::string dir = (md.empty() ? fs::path("music") : fs::path(md) / "music").make_preferred().string();
  const size_t once = static_cast<size_t>(s.notes_once);
  mw3_check_notes_.assign(s.notes.begin(), s.notes.begin() + static_cast<std::ptrdiff_t>(once));
  for (size_t k = once; k < s.notes.size(); ++k) {
    std::string n = s.notes[k];
    std::printf("mw3: launcher: note: %s\n", n.c_str());
    if (const size_t at = n.find(dir); at != std::string::npos) n.replace(at, dir.size(), text_.fit(dir, 14, 440));
    notes_.push_back(n);
  }
  for (const std::string& n : mw3_check_notes_) std::printf("mw3: launcher: note: %s\n", n.c_str()), notes_.push_back(n);
}

void Launcher::notes_refresh_older() { mw3_check_notes_.clear(); }  // b6: an older program has no notes here

// The start check's notes counted as shown (mw3_notes=, as notes_once keeps them): the notes screen has them.
void Launcher::mw3_notes_seen() {
  std::string all;
  for (const std::string& n : mw3_check_notes_) all += n + "\n";
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08x", own::crc32(0, reinterpret_cast<const uint8_t*>(all.data()), all.size()));
  if (mw3_check_notes_.empty() || o_.cfg_mw3_notes == crc) return;
  o_.cfg_mw3_notes = crc;
  own::save_config_value(o_.write_dir, "mw3_notes", crc);
}

// Pirate's Moon's usual settings folder, as mw3pm finds it: BattleTech/Pirate's Moon, a player's earlier
// MicroProse/Pirate's Moon moved across once (usual_folder; MW3_USUAL_FOLDER's sibling in checks).
std::string Launcher::pm_usual() const {
  if (sdlfe::family::env("USUAL_FOLDER")) {
    const std::string mw3 = own::usual_folder();
    return mw3.empty() ? std::string() : (fs::path(mw3).parent_path() / "Pirate's Moon").string();
  }
  static const std::string pm = own::usual_folder("Pirate's Moon");  // moved at most once a run
  return pm;
}

// Its folder in use: MW3_PM_WRITE_DIR (checks), else the usual one or where
// its pointer leads (rekit/data_folder.h), as mw3pm resolves it.
std::string Launcher::pm_wd() {
  if (o_.pm_write_dir.empty() && !pm_usual().empty())  // a portable one follows no pointer (rekit/portable.h)
    o_.pm_write_dir = rekit::portable().on ? pm_usual() : rekit::data_folder::resolve(pm_usual(), own::data_game()).dir;
  return o_.pm_write_dir;
}

// What Pirate's Moon lacks that its disc has: the music, a soundsH.zbd with
// sounds in it (setup::check_install's note).
void Launcher::pm_refresh() {
  pm_lacks_music_ = pm_lacks_sounds_ = false;
  if (pm_dir_.empty()) return;
  status_refresh(1);
  if (!status_for(1, pm_dir_)) return pm_refresh_older();
  const rekit::Status& s = kit_status_[1];  // b2: what it lacks in its --copies words
  pm_lacks_music_ = std::find(s.lacks.begin(), s.lacks.end(), "music") != s.lacks.end();
  pm_lacks_sounds_ = std::find(s.lacks.begin(), s.lacks.end(), "full-quality sounds") != s.lacks.end();
  pm_data_ = s.data.empty() ? "unknown" : s.data;
  if (!s.lacks.empty()) std::printf("mw3: launcher: games: pm: lacks %s\n", own_join(s.lacks).c_str());
}

void Launcher::pm_refresh_older() { pm_data_.clear(); }  // b6: an older program, not checked here

std::string Launcher::pm_in_use() const {
  std::string s = "Using Pirate's Moon at " + pm_dir_;
  if (pm_lacks_music_ && pm_lacks_sounds_) s += ". No music, low-quality sounds.";
  else if (pm_lacks_music_) s += ". No music.";
  else if (pm_lacks_sounds_) s += ". Low-quality sounds.";
  return s;
}

// The launcher's own earlier `install`, used no more: the game's files in it go, the player's to "kept files" beside it
// (BT-193). One with no list of its files stays.
void Launcher::clear_old_files(const std::string& own, const char* what) {
  int kept = 0;
  std::string why;
  if (rekit::remove_install(own, sdlfe::games::kInstallMark, &kept, &why))
    std::printf("mw3: launcher: the earlier %s in %s is no longer used: removed (%d files that are not the game's kept)\n", what, own.c_str(), kept);
  else
    std::printf("mw3: launcher: the earlier %s in %s is no longer used, and stays: %s\n", what, own.c_str(), why.c_str());
}

// A Pirate's Moon found or installed in GAME FILES: saved as pm_install=,
// the launcher's own earlier copy (<its settings>/install) removed once no
// longer pointed at, then back to the games (or, from its click, started).
void Launcher::use_pm(const std::string& dir, const std::string& summary) {
  const std::string before = pm_dir_;
  pm_dir_ = dir, o_.cfg_pm_install = dir, pm_found_.clear();
  own::save_config_value(o_.write_dir, o_.pm ? "install" : "pm_install", dir);  // mw3pm's own mw3.cfg: install=
  status_ = summary, status_good_ = true;
  const fs::path own = fs::path(pm_wd()) / "install";
  std::error_code ec;
  if (!pm_wd().empty() && !before.empty() && fs::equivalent(before, own, ec) && !fs::equivalent(dir, own, ec) &&
      fs::exists(own / sdlfe::games::kInstallMark, ec)) {
    clear_old_files(own.string(), "Pirate's Moon copy");
  }
  pm_refresh();
  if (o_.pm) {  // mw3pm's own start: on into the game with these files
    std::printf("mw3: launcher: Pirate's Moon at %s: on into the game\n", dir.c_str());
    choice_ = {LauncherChoice::kPlay, dir};
    done_ = true;
    return;
  }
  // W13: back to the games after an install (or GAME FILES), Pirate's Moon started by its own click.
  if (back_to_files_page()) return;
  from_files_ = false;
  screen_ = kMain, layout();
  if (auto_play_) auto_play_ = false, activate(kPm);  // checks: PIRATE'S MOON pressed
}

// GAME FILES' line: the install in use and what it lacks.
std::string Launcher::in_use() const {
  std::string s = "Using MechWarrior 3 " + install_.version + " at " + install_.dir;
  if (lacks_movies_ && lacks_music_) s += ". No movies or music.";
  else if (lacks_movies_) s += ". No movies.";
  else if (lacks_music_) s += ". No music.";
  return s;
}

// A newer release found: its notes as plain lines wrapped to the screen, the first page, the question.
void Launcher::show_update() {
  read_update_notes();
  status_.clear();
  screen_ = kUpdateScreen, layout();
  if (sdlfe::family::sdl_env("LAUNCHER_UPDATE_GO")) activate(kUpdateGo);  // checks: UPDATE pressed
}

void Launcher::read_update_notes() {
  update_lines_.clear();
  // 2.2.0: every version after this one up to the newest, newest first, each under its version (WHAT'S NEW's lines).
  using namespace upgrades::update;
  std::vector<Notes> show = notes_to_show(update_->notes, REKIT_LAUNCHER_VERSION, update_->release.tag);
  if (show.empty()) show.push_back({update_->release.tag, update_->release.notes});
  for (const Notes& n : show) {
    std::vector<std::string> lines;
    if (!update_lines_.empty()) lines.emplace_back();
    if (show.size() > 1) lines.push_back("VERSION " + plain_version(n.tag));
    for (const NoteLine& l : whats_new_lines(n.text)) lines.push_back(l.text);
    for (const std::string& line : lines) {
      update_lines_.push_back(line);
      for (const std::string& w : text_.wrap(line, 13, kUpdateWidth)) std::printf("mw3: launcher: update notes: %s\n", w.c_str());
    }
  }
  if (update_lines_.empty()) update_lines_.push_back("(No notes with this release.)");
}

// Ours (docs/linux.md, Vulkan): the game cannot draw without Vulkan on Linux; this screen says what
// to install. TRY AGAIN checks again (the packages installed meanwhile), BACK to the main screen.
void Launcher::show_vulkan() {
  confirm_text_ = vulkan_help(vulkan_);
  confirm_go_ = 4;
  std::printf("mw3: launcher: %s\n", confirm_text_.c_str());
  screen_ = kConfirm, layout();
}

// MechWarrior 3 started: by mw3launcher as the game's own program, else
// (a plain mw3 start, or no game_bin) the window handed on.
void Launcher::play() {
  if (!mw3_ready()) return;
  if (vulkan_ != Vulkan::kOk && (vulkan_ = vulkan_check()) != Vulkan::kOk) return show_vulkan();  // installed meanwhile: on
  // The movies converted here first, with the bar (a first start sat
  // 44 s on "Starting MechWarrior 3..." while mw3 did it); mw3's own import
  // stays the fallback for a start without the launcher.
  if (!converted_ && movies_pending()) {
    converted_ = true;
    convert_movies([this] { play(); });
    return;
  }
  if (!o_.setup_only && !o_.bins[kMw3At].empty()) {
    screen_ = kMain, layout();
    if (!running(0)) start_game();
    return;
  }
  choice_ = {LauncherChoice::kPlay, install_.dir};
  done_ = true;
}

// The movies the install and the write dir (ADD FROM MY DISC's) have not
// converted for the player (mw3import); none on Windows, whose helper plays
// the AVIs as they are, or without the importer or with MW3_NO_IMPORT.
int Launcher::movies_to_convert() const { return 0; }  // b6: an older program converts its movies at its own start

// mw3import on the worker, the bar following its "progress" lines; CANCEL
// stops it (the movies done stay; the rest wait for the next start).
// b4: its status's pending "movies" (setup: 1), unless this launcher was told not to (--no-import, MW3_NO_IMPORT);
// else the launcher's own count (the older programs' path, ends at b6).
bool Launcher::movies_pending() {
  if (!status_for(0, install_.dir)) return movies_to_convert() > 0;
  if (o_.no_import || sdlfe::family::sdl_env("NO_IMPORT")) return false;
  status_refresh(0);
  const std::vector<std::string>& p = kit_status_[0].pending;
  return std::find(p.begin(), p.end(), "movies") != p.end();
}

void Launcher::convert_movies(std::function<void()> then) {
  after_convert_ = std::move(then);
  if (status_for(0, install_.dir) && kit_status_[0].play >= rekit::kPlayOptions)  // b4; --first-run: extras_served
    return served_work(Work::kConvert, "CONVERTING THE MOVIES", {"--first-run", "movies"}, 0);
  std::function<void()> then_now = std::move(after_convert_);  // b6: nothing here converts an older program's movies
  after_convert_ = nullptr;
  if (then_now) then_now();
}

bool Launcher::data_elsewhere() {
  std::error_code ec;
  const std::string usual = files_usual(), wd = files_wd();
  return !usual.empty() && !fs::equivalent(wd, usual, ec) && wd != usual;
}

// The player's folder to `to` (docs/program.md, The data folder): asked first,
// with the sizes; a move that cannot be done is said and nothing starts.
void Launcher::ask_move(const std::string& to) {
  const rekit::data_folder::Plan p = rekit::data_folder::plan(files_wd(), to, files_usual(), own::data_game());
  if (!p.error.empty()) {
    status_ = p.error, status_good_ = false;
    screen_ = kDataScreen, layout();
    return;
  }
  char size[64];
  std::snprintf(size, sizeof size, "%.2f GB, %.1f GB free there", static_cast<double>(p.bytes) / 1e9, static_cast<double>(p.free) / 1e9);
  move_to_ = to;
  confirm_text_ = "Move your data to " + to + "?\n\n" + std::to_string(p.files) + " files, " + size +
                  ". The old copy stays until you choose.";
  confirm_go_ = 2;
  screen_ = kConfirm, layout();
}

void Launcher::start_move() {
  work_ = std::make_unique<Work>();
  work_->kind = Work::kMoveData;
  const std::string from = files_wd(), to = move_to_, usual = files_usual();
  move_from_ = from;
  auto copied = std::make_shared<std::vector<std::string>>();
  move_copied_out_ = copied;
  work_->start("MOVING YOUR DATA", [from, to, usual, copied](const own::ProgressFn& f) {
    own::Result r;
    const rekit::data_folder::Moved m = rekit::data_folder::move_data(from, to, usual, own::data_game(), [&](double at, const std::string& name) {
      return f(own::Progress{"Copying and checking", at, name});
    });
    *copied = m.copied;
    r.ok = m.ok, r.cancelled = m.cancelled;
    r.summary = m.ok ? "Your data is now in " + to + "." : m.cancelled ? "Stopped. Nothing was changed." : m.error;
    return r;
  });
  screen_ = kWorking, layout();
}

// The move done: this run goes on with the new folder (its own log stays in
// the old one until the next start), and the old copy is the player's to remove.
void Launcher::moved(const own::Result& r) {
  if (!r.ok) {
    status_ = r.summary, status_good_ = r.cancelled;
    screen_ = kDataScreen, layout();
    return;
  }
  move_copied_ = *move_copied_out_;
  using rekit::data_folder::moved_path;
  const std::string from = move_from_, to = move_to_;
  if (files_pm_) {  // Pirate's Moon's: its install inside it follows; mw3pm finds the folder by its pointer
    const std::string dir = moved_path(pm_dir_, from, to);
    if (dir != pm_dir_) pm_dir_ = o_.cfg_pm_install = dir, own::save_config_value(o_.write_dir, "pm_install", dir);
    o_.pm_write_dir = to;
    pm_refresh();
    confirm_text_ = r.summary + "\n\nThe old copy is still in " + from + ".\nRemove it? Log files stay there.";
    confirm_go_ = 3;
    screen_ = kConfirm, layout();
    if (const char* a = sdlfe::family::sdl_env("LAUNCHER_MOVE_OLD"))  // checks: the answer
      activate(std::strcmp(a, "remove") == 0 ? kRemoveOld : kKeepOld);
    return;
  }
  if (install_.ok) install_.dir = moved_path(install_.dir, from, to);
  o_.cfg_install = moved_path(o_.cfg_install, from, to);
  mw1_game_ = moved_path(mw1_game_, from, to);
  o_.write_dir = to;
  bool named = false;
  for (size_t i = 0; i + 1 < o_.game_args.size(); ++i)
    if (o_.game_args[i] == "--write-dir") o_.game_args[i + 1] = to, named = true;
  if (!named) o_.game_args.push_back("--write-dir"), o_.game_args.push_back(to);
  notes_refresh();
  confirm_text_ = r.summary + "\n\nThe old copy is still in " + from + ".\nRemove it? Log files stay there.";
  confirm_go_ = 3;
  screen_ = kConfirm, layout();
  if (const char* a = sdlfe::family::sdl_env("LAUNCHER_MOVE_OLD"))  // checks: the answer
    activate(std::strcmp(a, "remove") == 0 ? kRemoveOld : kKeepOld);
}

// A found install used: saved to mw3.cfg, then back to the games (W13
// 2026-11-12, replacing 2026-11-02's straight on into the game); when it lacks
// the movies or the music, or its data is odd, the notes first, their OK back.
void Launcher::use_install(const std::string& dir, const std::string& version, const std::string& summary) {
  const std::string before = install_.ok ? install_.dir : std::string();
  install_ = {true, dir, version, summary};
  own::save_install(o_.write_dir, dir);
  status_ = summary, status_good_ = true;
  // GAME FILES moved to a copy used where it is: the launcher's own earlier
  // copy (<write dir>/install) is no longer pointed at, so it goes (a disc
  // or archive install replaces it in place, setup::swap_in_folder).
  const fs::path own = fs::path(o_.write_dir) / "install";
  std::error_code ec;
  if (!o_.write_dir.empty() && !before.empty() && fs::equivalent(before, own, ec) && !fs::equivalent(dir, own, ec) &&
      fs::exists(own / sdlfe::games::kInstallMark, ec)) {
    clear_old_files(own.string(), "copy");
  }
  notes_refresh();
  if (!update_queue_.empty()) {  // a DOWNLOAD's needs still to go (2.0.1): its notes wait for PLAY (mw3_ready, unseen)
    screen_ = kMain, layout();
    return;
  }
  if (from_files_) {  // GAME FILES: back to the games (BT-112: or the page that asked), the new files in use
    if (back_to_files_page()) return;
    from_files_ = false;
    screen_ = kMain, layout();
    return;
  }
  // W13 (2026-11-12): an install ends on the games, not in the game, so Pirate's Moon can be added
  // before playing either; the notes first when there are any, their OK back to the games. A plain mw3
  // start (setup_only: no games screen, only the find screen) goes on into the game as before.
  if (o_.setup_only && notes_.empty()) return play();
  if (!notes_.empty()) {
    play_after_notes_ = o_.setup_only, status_.clear();
    mw3_notes_seen();
    screen_ = kNotes, layout();
    if (auto_ok_) {  // checks (MW3_LAUNCHER_PICK): the notes' OK pressed
      auto_ok_ = false;
      activate(kNotesOk);
    }
  } else {
    screen_ = kMain, layout();
  }
  if (auto_play_ && !o_.setup_only) auto_play_ = false, activate(kMw3);  // checks (MW3_LAUNCHER_PICK): MECHWARRIOR 3 pressed, as a player would
}

// What the player pointed at, looked into on the worker (an archive's look
// can take seconds: the MW3 disc's installer header is 209 MB into its image).
void Launcher::look_at(const std::string& path) {
  pending_source_ = path;
  if (files_served()) return served_work(Work::kLook, "LOOKING AT YOUR GAME", {"--look", path});
  older_game(files_pm_ ? 1 : 0);  // b6: only a game that serves its setup looks at a pick
}

// GAME FILES' list (2026-11-24): every copy of the game this computer holds where the launcher looks (the game's own
// folder, mw3.cfg's, the user folder's, the installer's places and a drop-in), each once, the one in use first; each
// with what the game would lack with it: the music and the movies (MW3), the music and the full sounds (Pirate's
// Moon). Music or movies the user folder already holds count for every copy.
void Launcher::find_copies() {
  if (extras_served()) return find_copies_served();
  copies_.clear();
}

// b3: the served asks of GAME FILES (docs/launcher-split.md): the game's --setup verb with its user folder.
std::vector<std::string> Launcher::served_args(std::vector<std::string> ask, int game) {
  for (const std::string& a : status_args(game >= 0 ? game : files_pm_ ? 1 : 0)) ask.push_back(a);
  return ask;
}

// A served ask on the worker, its stages on the work screen: a look's answer is its words, an install's or an
// add's its summary; the answer kept (served_said_) for its finish.
void Launcher::served_work(int kind, const std::string& title, std::vector<std::string> ask, int game) {
  if (game < 0) game = files_pm_ ? 1 : 0;
  auto said = served_said_ = std::make_shared<rekit::SetupMessage>();
  served_work_ = true, served_game_ = game;
  work_ = std::make_unique<Work>();
  work_->kind = static_cast<Work::Kind>(kind);
  const std::string bin = game_bin(game);
  const bool look = kind == Work::kLook;
  ask = served_args(std::move(ask), game);
  std::printf("mw3: launcher: games: %s: --setup %s\n", game == 1 ? "pm" : "mw3", ask.front().c_str());
  work_->start(title, [bin, ask, said, look](const own::ProgressFn& f) {
    own::Result r;
    // Every step on the work screen, as the launcher's own work had them (a quick one's steps come in one read).
    const bool answered = sdlfe::games::kit_setup(
        bin, ask, 0, [&f](const rekit::SetupMessage& m) { return f(own::Progress{m.stage, m.fraction, m.message}); }, said.get(),
        [&f](const rekit::SetupMessage& m) {
          if (m.copy.empty()) f(own::Progress{m.stage, m.fraction, m.message});
        });
    r.ok = answered && said->ok, r.cancelled = said->cancelled;
    r.summary = r.ok && look ? said->words : said->summary, r.install_dir = said->where;
    return r;
  });
  screen_ = kWorking, layout();
}

// GAME FILES' list from the game (--copies): each copy's folder, data, whether in use and what it lacks.
void Launcher::find_copies_served() {
  copies_.clear();
  rekit::SetupMessage done;
  const bool said = sdlfe::games::kit_setup(
      game_bin(files_pm_ ? 1 : 0), served_args({"--copies"}), 60, [](const rekit::SetupMessage&) { return true; }, &done,
      [this](const rekit::SetupMessage& m) {
        if (m.copy.empty()) return;
        Copy c;
        c.path = m.copy, c.version = m.copy_data.empty() ? "unknown" : m.copy_data, c.in_use = m.copy_in_use, c.missing = m.copy_missing;
        std::string missing;
        for (const std::string& x : c.missing) missing += (missing.empty() ? "" : " and ") + x;
        std::printf("mw3: launcher: copy %s: %s%s%s\n", c.path.c_str(), c.version.c_str(), c.in_use ? ", in use" : "",
                    c.missing.empty() ? ", nothing missing" : (", missing " + missing).c_str());
        copies_.push_back(std::move(c));
      });
  if (!said || !done.ok) std::printf("mw3: launcher: games: %s: --copies: %s\n", files_pm_ ? "pm" : "mw3", done.summary.c_str());
}

// The automatic search: an installed copy (mw3.cfg's, the installer's
// places), else a disc in a drive (looked into as if picked).
void Launcher::search() {
  if (kit_files_ >= 0) return kit_look("");
  if (files_pm_) {  // Pirate's Moon's: found again where it is, as at the start
    const std::string had = pm_dir_;
    pm_dir_.clear(), o_.cfg_pm_install = had;
    find_pm();
    if (pm_dir_.empty() && !pm_found_.empty()) return look_at(pm_found_);  // offered, to copy in or pass over
    if (!pm_dir_.empty() && !from_files_ && !o_.choose_again) return use_pm(pm_dir_, "Found Pirate's Moon at " + pm_dir_ + ".");
  } else {
    find_install();
  }
  if (!files_pm_ && install_.ok && install_.elsewhere) return look_at(install_.dir);  // offered, to copy in or pass over
  if (!files_pm_ && install_.ok && !from_files_ && !o_.choose_again) {  // SETUP's own copy (or mw3.cfg's): in use as before
    use_install(install_.dir, install_.version, install_.summary);
    return;
  }
  // GAME FILES, the player choosing again: the copy in use is no answer; the picker for another (2026-11-21).
  const std::string in_use = files_pm_ ? pm_dir_ : install_.ok ? install_.dir : "";
  if ((from_files_ || o_.choose_again) && !in_use.empty()) {  // every copy on this computer, what each lacks (2026-11-24)
    find_copies();
    status_.clear();
    screen_ = kCopies, layout();
    return;
  }
  if (files_served()) {  // the game's search (its copy, else a disc in a drive); its copy is the status's, so a disc
    rekit::SetupMessage found;
    if (sdlfe::games::kit_setup(game_bin(files_pm_ ? 1 : 0), served_args({"--search"}), settings::whole(settings::kSearchSeconds), [](const rekit::SetupMessage&) { return true; }, &found) &&
        found.ok && !found.path.empty())
      return look_at(found.path);
  }
  status_ = std::string(files_pm_ ? "Pirate's Moon was not" : "Not") +
            " found on this computer or in a disc drive. Pick it: a disc image, a download, or Mech3.exe.";
  status_good_ = true;
  screen_ = kSetupScreen;
  layout();
  ask_file(kPoint, kGameFiles, kGameFilesCount);  // the one picker (an installed copy by any of its files)
}

void Launcher::finish_work() {
  own::Result r;
  {
    std::lock_guard<std::mutex> g(work_->m);
    r = work_->result;
  }
  if (work_->th.joinable()) work_->th.join();
  const Work::Kind kind = work_->kind;
  if (job_ && r.ok) {  // its parts of the bar done, though it ended between two frames
    if (!work_->job_key.empty()) job_->done(work_->job_key);
    if (!work_->setup_key.empty()) job_->done(work_->setup_key);
  }
  work_.reset();
  const bool served = std::exchange(served_work_, false);
  if (served) status_fresh_[served_game_] = false;  // what the game did: its status asked again
  std::printf("mw3: launcher: %s%s%s\n", r.summary.c_str(), r.detail.empty() ? "" : " | ", r.detail.c_str());
  if (kind == Work::kRemoveData) {
    status_ = r.summary, status_good_ = r.ok;
    from_files_ = false, screen_ = kMain, layout();
    return;
  }
  if (kind == Work::kMoveData) return moved(r);
  if (kind == Work::kKitLook) return kit_looked(r);
  if (kind == Work::kKitInstall) {
    if (r.ok) return kit_ready(r.summary);
    status_ = r.summary, status_good_ = r.cancelled;
    screen_ = kSetupScreen;
    return layout();
  }
  if (kind == Work::kUninstall) {  // the game's page again: what PLAY starts now (a linked copy, or nothing)
    const int i = page_game_;
    if (i >= 0) {
      if (uninstall_files_ && r.ok) {  // the removed game files no longer named as the ones in use
        if (i == 0) own::save_config_value(o_.write_dir, "install", "");
        if (i == 1) own::save_config_value(o_.write_dir, "pm_install", ""), own::save_config_value(pm_wd(), "install", "");
      }
      if (remove_linked_ && r.ok) own::save_config_value(o_.write_dir, std::string("link_") + upgrades::update::game_info(upgrades::update::game_at(i)).key, "");
      resolve_game(i, true);
    }
    status_ = r.summary, status_good_ = r.ok, page_confirm_ = false, screen_ = kGamePage;
    layout();
    return;
  }
  if (kind == Work::kOriginal) return got_original(r);
  if (kind == Work::kGameInstall) {  // games on demand: in use at once, or why not on the status line
    status_ = r.summary, status_good_ = r.ok || r.cancelled, screen_ = kMain;
    if (r.ok) start_catalog_fetch("an install or update");  // put in use once the work is done (catalog_waits_for)
    // An UPDATE or a DOWNLOAD, installed and checked (docs/launcher.md, Counts); a file's below, its game known then.
    if (r.ok && game_done_ && work_game_ == static_cast<int>(game_done_->game) && !count_to_.empty() &&
        (count_kind_ == "update" || count_kind_ == "install"))
      count_update(count_kind_, upgrades::update::game_info(game_done_->game).key, upgrades::update::game_version(count_from_),
                   upgrades::update::game_version(count_to_), game_done_->github ? "github" : "mirror");
    const std::string counted = std::exchange(count_kind_, std::string());
    count_from_.clear(), count_to_.clear();
    if (std::exchange(asked_update_, false) && game_done_) {  // the game's own: its linked copy read again (version, card)
      resolve_game(static_cast<int>(game_done_->game), true);
      layout();
      after_game_work(r);
      return;
    }
    if (r.ok && game_done_) {
      const int g = static_cast<int>(game_done_->game);
      const bool first = !has_installed_[g] && work_game_ == g;  // a card's DOWNLOAD: not an UPDATE, not a file of the player's
      game_installed(*game_done_);
      if (counted == "file")  // INSTALL FROM A FILE: the player downloaded it, so src=none; the version its record names
        count_update("install", upgrades::update::game_info(game_done_->game).key, "", upgrades::update::game_version(tag_of(g)), "none");
      if (first && get_original(g)) return;  // its original files first; the queue after them
    }
    layout();
    after_game_work(r);
    return;
  }
  if (kind == Work::kGameFileCheck) {  // matches: installed; no SHA256SUMS: asked; does not match: refused
    using FC = sdlfe::games::FileCheck;
    const FC c = file_check_ ? *file_check_ : FC{};
    if (c.kind == FC::kMatches) return install_file_go();
    if (c.kind == FC::kMismatch) {
      status_ = c.words, status_good_ = false, screen_ = kMain;
      layout();
      return;
    }
    confirm_go_ = 6, screen_ = kConfirm, status_.clear();
    confirm_text_ = c.words + " Install it anyway? Only install a file from someone you trust.";
    layout();
    if (sdlfe::family::sdl_env("LAUNCHER_INSTALL_ANYWAY")) activate(kInstallFileGo);  // checks: ADD ANYWAY pressed
    return;
  }
  if (kind == Work::kUpdateDownload) {  // installed: the new launcher started and this one gone; else why, on the screen
    std::printf("mw3: launcher: update: %s\n", r.summary.c_str());
    if (r.ok && update_)  // counted by the new launcher at its first start (count_update), never by this one
      sdlfe::write_update_note(o_.write_dir, sdlfe::own_version(), upgrades::update::plain_version(update_->release.tag), update_github_ && *update_github_);
    status_ = r.summary, status_good_ = r.ok || r.cancelled;
    if (upd_box_ == kRunBox && upd_at_ >= 0) update_row_done(r.ok, r.cancelled, r.summary);  // UPDATE ALL's last: its row
    else screen_ = kUpdateScreen, layout();
    if (r.ok && !sdlfe::family::sdl_env("UPDATE_NO_RESTART")) {  // checks keep this launcher
      const std::string next = update_file_ ? *update_file_ : std::string();
      if (!next.empty() && !start_detached(next)) status_ = "Installed. Start the " + sdlfe::family::get().launcher + " again.";
      else done_ = true;  // Windows: the Setup replaces this program once it is gone
    }
    return;
  }
  if (kind == Work::kConvert) {  // on where it was going
    std::function<void()> then = std::move(after_convert_);
    after_convert_ = nullptr;
    if (then) then();
    return;
  }
  if (kind == Work::kAddDisc) {  // back to the notes, saying what was added
    status_ = r.summary, status_good_ = r.ok || r.cancelled;
    for (const std::string& w : r.warnings) status_ += " " + w;
    notes_refresh();
    if (files_pm_) {
      pm_refresh();
      if (disc_back_ == kNotes) notes_ = pm_notes();
    }
    Screen back = disc_back_ == kSetupScreen ? kSetupScreen : kNotes;
    // Served (b3): no count of what came; the status says whether the music is still wanting.
    const bool no_music = served ? disc_music_ && !r.cancelled && (files_pm_ ? pm_lacks_music_ : lacks_music_)
                                 : disc_music_ && r.music_tracks == 0 && !r.cancelled;
    if (no_music) {  // no error: the game plays without it (2026-11-24)
      confirm_text_ = status_ + " The game plays fine without its music.";
      std::printf("mw3: launcher: no music added: %s\n", status_.c_str());
      status_.clear(), confirm_go_ = 8, back = kConfirm;
    }
    const bool movies = served ? !files_pm_ && std::find(kit_status_[0].pending.begin(), kit_status_[0].pending.end(), "movies") !=
                                                   kit_status_[0].pending.end()
                               : r.movies > 0;  // Pirate's Moon has none
    if (r.ok && movies && (served ? movies_pending() : movies_to_convert() > 0)) {  // the movies just added, converted at once
      const std::string said = status_;
      convert_movies([this, back, said] { status_ = said, screen_ = back, layout(); });  // the dialog (kConfirm) after
      return;
    }
    screen_ = back, layout();
    if (back == kConfirm) nav_steps(sdlfe::family::sdl_env("LAUNCHER_NAV_DIALOG"));  // checks: the dialog's own keys
    return;
  }
  if (kind == Work::kLook && served) {  // b3: the game's look
    const rekit::SetupMessage& m = *served_said_;
    if (!r.ok) {
      status_ = r.summary, status_good_ = r.cancelled, screen_ = kSetupScreen;
      return layout();
    }
    if (m.in_place) {  // this folder's own copy: in use as it is
      const int i = files_pm_ ? 1 : 0;
      status_refresh(i);
      const std::string v = kit_status_[i].data.empty() ? "unknown" : kit_status_[i].data;
      if (files_pm_) return use_pm(m.where, own::found_words("", m.where, true));
      return use_install(m.where, v, own::found_words(v, m.where, false));
    }
    return found_plate(m.path.empty() ? pending_source_ : m.path, r.summary);
  }
  status_ = r.summary, status_good_ = r.ok;
  for (const std::string& w : r.warnings) status_ += " " + w;
  if (files_pm_ && kind == Work::kInstallIt) {  // Pirate's Moon's own folder, never MW3's install=
    if (r.ok) return use_pm(r.install_dir, status_);
    screen_ = kSetupScreen, layout();
    return;
  }
  if (r.ok && !r.install_dir.empty())  // the new copy first in the search below, not the start's mw3.cfg
    own::save_install(o_.write_dir, r.install_dir), o_.cfg_install = r.install_dir;
  find_install();
  if (kind == Work::kInstallIt && r.ok && install_.ok) return use_install(install_.dir, install_.version, status_);
  screen_ = install_.ok && r.ok ? kMain : kSetupScreen;
  layout();
}

// USE THESE GAME FILES? for a find (`path`, said in `words`): copied in by GO.
void Launcher::found_plate(const std::string& path, const std::string& words) {
  found_name_ = fs::path(path).filename().string();
  if (found_name_.empty()) found_name_ = path;  // a drive's top ("D:\\")
  found_sub_ = "Click to pick other files";
  std::printf("mw3: launcher: found plate: %s (%s)\n", found_name_.c_str(), words.c_str());
  files_words_ = words;
  files_into_ = games_place_[files_pm_ ? 1 : 0];  // where its card's INSTALL put the program, if it was asked
  files_confirm_text();
  confirm_go_ = 1;
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_FILES_TO"); to && *to) picked(kInstallTo, to);  // checks: CHANGE FOLDER's pick
  screen_ = kConfirm;
  if (pick_other_) {  // checks (MW3_LAUNCHER_PICK_OTHER, with MW3_LAUNCHER_PICKER=path:): passed over for the pick
    pick_other_ = false;
    layout();
    activate(kPickOther);
    return;
  }
  if (auto_go_) {
    auto_go_ = false;
    activate(kGo);
    return;
  }
  layout();
}

void Launcher::activate(int id) {
  const int count = upgrades::update::game_count();
  if (id >= kCover && id < kCover + count) {  // a cover (2.5.0, BT-102): its game shown in the banner, the focus kept on it
    const bool focused = focus_ >= 0, hot = hot_ >= 0;
    picked_ = upgrades::update::game_info(upgrades::update::game_at(id - kCover)).key;
    layout();
    // The mouse stays on the cover; keys and a pad go to the banner's button (pressed again: PLAY, DOWNLOAD, ...).
    bool moved = false;
    for (size_t b = 0; b < buttons_.size(); ++b) {
      if (hot && buttons_[b].id == id) hot_ = static_cast<int>(b);
      if (focused && !moved && buttons_[b].group == "banner") focus_ = static_cast<int>(b), moved = true;
    }
    if (moved) std::printf("mw3: launcher: focus %s\n", buttons_[focus_].log_name().c_str());
    return;
  }
  if (id >= kPageFiles && id < kPageFiles + count) return open_files(id - kPageFiles);  // BT-112: a GAME FILES row
  if (id >= kPageOpen && id < kPageOpen + count) return open_game_page(id - kPageOpen);
  // The banner's SET UP (BT-110/112): the game's page, at its first missing GAME FILES row. A row's DOWNLOAD (its
  // catalog's files) is kFixFiles pressed on the page.
  if (id >= kFixGet && id < kFixFiles + count && screen_ == kMain) {
    for (int g = 0; g < count; ++g)
      if (blocked(g).id == id) {
        open_game_page(g);
        for (size_t b = 0; b < buttons_.size(); ++b)
          if (page_first_missing_ && buttons_[b].id == page_first_missing_) focus_ = static_cast<int>(b);
        if (focus_ >= 0 && focus_ < static_cast<int>(buttons_.size())) std::printf("mw3: launcher: focus %s\n", buttons_[focus_].log_name().c_str());
        return;
      }
  }
  if (id >= kFixGet && id < kFixGet + count) {  // GET <GAME>: the needs question of the card it blocks
    for (int g = 0; g < count; ++g)
      if (blocked(g).id == id) return void(ask_needs(g, true));
    return install_game(id - kFixGet);
  }
  if (id >= kFixSetUp && id < kFixSetUp + count) return open_files(id - kFixSetUp);
  if (id >= kFixFiles && id < kFixFiles + count) {  // GET GAME FILES: downloaded now on its card; after a failure, its files screen
    const int g = id - kFixFiles;
    if (!original_failed_[g].empty() || !can_fetch_original(g)) return open_files(g);
    if (screen_ == kGamePage && !place_files_) {  // BT-117: a page's DOWNLOAD asks where first (beside the game)
      place_game_ = g, place_files_ = true, place_ = files_place_[g].empty() ? game_root(g) : files_place_[g];
      confirm_go_ = 7, screen_ = kConfirm, status_.clear();
      layout();
      if (const char* to = sdlfe::family::sdl_env("LAUNCHER_FILES_PLACE"); to) {  // checks: that folder picked ("" kept), then DOWNLOAD
        if (*to) picked(kInstallTo, to);
        activate(kPlaceGo);
      }
      return;
    }
    place_files_ = false;
    original_state_changed(g), original_auto_ = true;
    if (!get_original(g)) original_auto_ = false, layout();
    return;
  }
  if (id == kGetOriginal) {  // the files screen's DOWNLOAD THE GAME FILES / RETRY: on the work screen
    const int g = setup_game();
    if (g < 0) return;
    original_state_changed(g), original_auto_ = false, status_.clear();
    if (!get_original(g)) screen_ = kMain, layout();
    return;
  }
  if (id >= kSettingsRow && id < kSettingsRow + static_cast<int>(settings_list::rows().size()) && settings_open_) {  // a switch (BT-152)
    std::vector<std::string> lines;
    const settings_list::Row& r = settings_list::rows()[static_cast<size_t>(id - kSettingsRow)];
    const bool saved = settings_list::flip(static_cast<size_t>(id - kSettingsRow), o_.write_dir, &lines);
    std::printf("mw3: launcher: setting %s: %s%s\n", r.name, settings::on(r.id) ? "on" : "off", saved ? ", saved" : ", not saved");
    for (const std::string& l : lines) std::printf("mw3: launcher: settings: %s\n", l.c_str());
    settings_focus_ = id;
    return layout();
  }
  if (id >= kUpdateTick && id < kUpdateTick + static_cast<int>(upd_rows_.size()) && upd_box_ == kAskBox) {  // a row ticked or not
    UpdateRow& r = upd_rows_[id - kUpdateTick];
    if (r.running) return;
    r.ticked = !r.ticked, upd_focus_ = id;
    std::printf("mw3: launcher: update all: %s %s\n", r.name.c_str(), r.ticked ? "ticked" : "unticked");
    return layout();
  }
  if (id >= kGameInstall && id < kGameInstall + upgrades::update::game_count()) return install_game(id - kGameInstall);
  if (id >= kGameUpdate && id < kGameUpdate + upgrades::update::game_count()) return install_game(id - kGameUpdate);
  if (id >= kKitPlay && id < kKitPlay + upgrades::update::game_count()) {
    files_pm_ = false;
    if (gone(id - kKitPlay)) return layout();
    return run_kit(id - kKitPlay);
  }
  if (id >= kGear && id < kGear + upgrades::update::game_count()) return open_game_page(id - kGear);
  if (id >= kCtlSetUp && id < kCtlCancel) return ctl_start(id - kCtlSetUp);
  if (screen_ == kGamePage) {  // its page (Escape is BACK; on the confirm, KEEP IT)
    if (id == kBack && page_confirm_) id = kUninstallBack;
    switch (id) {
      case kBack: screen_ = kMain, status_.clear(); return layout();
      case kGameLink: return ask_file(kGameLink, nullptr, 0);
      case kGameLocate: return ask_file(kGameLocate, nullptr, 0);
      case kGameUnlink: return unlink_game();
      case kGameUninstall:
      case kGameRemove:
        page_confirm_ = true, remove_linked_ = id == kGameRemove, status_.clear(), layout();
        for (const Button& b : buttons_)
          if (b.id == kUninstallAll && !own_rest_.others.empty()) std::printf("mw3: launcher: its game files: %s\n", b.sub.c_str());
        return;
      case kInstallFile: break;
      case kUninstallBack: page_confirm_ = false; return layout();
      case kPageTabGame:
      case kPageTabNotes: page_notes_ = id == kPageTabNotes; return layout();
      case kGameControls: return open_controls(page_game_);
      case kGameConfigure: return configure_game(page_game_);
      case kCtlCancel: return ctl_cancel("CANCEL");
      case kUninstallGo:
      case kUninstallAll: return uninstall_go(id == kUninstallAll);
      default: return;
    }
  }
  if (id >= kCopy && id < kCopy + static_cast<int>(copies_.size()) && id < kCopy + kCopyRows) {  // a copy from GAME FILES' list
    const Copy& c = copies_[id - kCopy];
    if (c.in_use) return;
    return look_at(c.path);  // "Use these game files?", then copied in as any find
  }
  static const SDL_DialogFileFilter kZip[] = {{"The 1.2 patch (.zip, .exe)", "zip;exe"}, {"All files", "*"}};
  switch (id) {
    case kMw3:
      files_pm_ = false;
      if (gone(0)) return layout();
      if (games_on_ && o_.bins[kMw3At].empty()) {  // not installed: its card's INSTALL (games on demand)
        status_ = "MechWarrior 3 isn't installed yet: press INSTALL on its card.", status_good_ = false;
        layout();
        break;
      }
      if (install_.ok && install_.elsewhere) {  // copied in first
        if (sdlfe::family::sdl_env("LAUNCHER_GO")) auto_go_ = auto_ok_ = true;  // checks: its INSTALL (and notes' OK) pressed
        from_files_ = false, status_.clear(), look_at(install_.dir);
      } else if (install_.ok) play();
      else if (!status_for(0)) older_game(0, kMw3);  // b6: only its update finds its files
      else from_files_ = false, screen_ = kSetupScreen, status_.clear(), layout();  // its files to find first
      break;
    case kQuit: ask_quit("QUIT"); break;
    case kQuitStay: close_quit_box("kept going"); break;
    case kQuitStop:
      if (work_ && work_->done) finish_work();  // it ended as this was pressed: never thrown away
      if (!quit_loses_work()) return close_quit_box("the work had ended");
      std::printf("mw3: launcher: quit: QUIT AND STOP\n");
      done_ = true;
      break;
    case kData:
      status_.clear();
      screen_ = kDataScreen, layout();
      break;
    case kDataPick: ask_folder(kDataPick); break;
    case kDataUsual: ask_move(files_usual()); break;
    case kMoveGo: start_move(); break;
    case kRemoveOld: {
      work_ = std::make_unique<Work>();
      work_->kind = Work::kRemoveData;
      const std::string old = move_from_, now = files_wd(), usual = files_usual();
      const std::vector<std::string> copied = move_copied_;
      work_->start("REMOVING THE OLD COPY", [old, now, usual, copied](const own::ProgressFn&) {
        own::Result r;
        const rekit::data_folder::Removed d = rekit::data_folder::remove_old(old, now, copied, usual, own::data_game());
        r.ok = d.error.empty() && d.failed.empty();
        r.summary = !d.error.empty()     ? d.error
                    : d.failed.empty()   ? "The old copy is removed."
                                         : std::to_string(d.failed.size()) + " files of the old copy could not be removed, in " + old + ".";
        return r;
      });
      screen_ = kWorking, layout();
      break;
    }
    case kVulkanAgain:
      vulkan_ = vulkan_check();
      std::printf("mw3: launcher: Vulkan checked again: %s\n", vulkan_ == Vulkan::kOk ? "found" : "still missing");
      if (vulkan_ != Vulkan::kOk) return show_vulkan();
      status_ = "Vulkan found: MechWarrior 3 can start.", status_good_ = true;
      screen_ = kMain, layout();
      break;
    case kKeepOld:
      status_ = "The old copy stays in " + move_from_ + ".", status_good_ = true;
      from_files_ = false, screen_ = kMain, layout();
      break;
    case kUpdateNotNow:
      status_.clear(), screen_ = kMain, layout();
      break;
    case kUpdateGo: {  // the platform's package and SHA256SUMS on the worker, the package checked against its line
      if (!update_) break;
      work_ = std::make_unique<Work>();
      work_->kind = Work::kUpdateDownload;
      const upgrades::update::Release release = update_->release;
      auto file = update_file_ = std::make_shared<std::string>();
      auto from_github = update_github_ = std::make_shared<bool>(false);
      std::error_code ec;
      const std::string dir = (fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "update")).string();  // ours alone, never a settings folder
      if (!job_ || !job_->has("launcher")) {
        const upgrades::update::Asset* a = sdlfe::self_asset(release);
        start_job("The " + sdlfe::family::get().launcher, {{"launcher", "the launcher's update", a ? static_cast<uint64_t>(a->size) : 0}});
      }
      work_->job_key = "launcher";
      Work* w = work_.get();
      work_->start("DOWNLOADING THE UPDATE", [release, dir, file, from_github, w, wd = o_.write_dir](const own::ProgressFn& f) {
        const Downloaded d = download_update(release, dir, [&](double x, uint64_t got, bool checking) {
          w->got = got, w->phase = checking ? 2 : 1;
          return f(own::Progress{checking ? std::string("Checking the download")
                                          : "Downloading MechWarrior 3 Rebuild " + upgrades::update::plain_version(release.tag),
                                 x * 0.9, ""});
        });
        w->phase = 2;
        own::Result r;
        r.ok = d.ok, r.cancelled = d.cancelled, r.summary = d.words;
        if (!d.ok) return r;
        *from_github = d.github;
        std::printf("mw3: launcher: update: %s\n", d.words.c_str());
        f(own::Progress{"Installing", 0.95, ""});  // sitting 4: the platform's own way
        const Installed in = install_update(d.path, true, wd);
        r.ok = in.ok, r.summary = in.words;
        *file = in.restart;
        return r;
      });
      screen_ = upd_box_ == kRunBox ? kMain : kWorking, layout();  // UPDATE ALL's: its box shows it
      break;
    }
    case kSelfUpdate:  // the start's newer release: its notes and the question, as UPDATES would show them
      if (!self_update_ || work_) break;
      update_ = self_update_;
      show_update();
      break;
    case kSettings:  // the gear (BT-152): its panel dropped down, or put away (a click outside, Escape, B)
      if (upd_box_ != kNoBox) break;
      settings_open_ = !settings_open_;
      std::printf("mw3: launcher: settings %s\n", settings_open_ ? "open" : "closed");
      if (!settings_open_) settings_focus_ = kSettings;
      layout();
      break;
    case kUpdates:
      if (work_ || upd_box_ != kNoBox) break;
      if (update_count() > 0) open_update_box();  // UPDATE ALL (N)
      else recheck();
      break;
    case kUpdateAll:
      update_all_go();
      break;
    case kUpdateLauncher:  // after a failure, the launcher's update on its own
      if (upd_box_ != kEndBox || work_ || !self_update_) break;
      upd_launcher_go_ = true, upd_box_ = kRunBox;
      if (!job_) {
        const upgrades::update::Asset* a = sdlfe::self_asset(self_update_->release);
        start_job("The " + sdlfe::family::get().launcher, {{"launcher", "the launcher's update", a ? static_cast<uint64_t>(a->size) : 0}});
      }
      update_next();
      break;
    case kUpdateCancel:
      if (upd_box_ == kRunBox) {
        if (work_) work_->cancel = true;  // the one at work stops; the rest are canceled with it (update_row_done)
        else if (std::exchange(upd_bg_, false)) update_row_done(false, true, "");  // only the wait: the background update goes on
        break;
      }
      upd_box_ = kNoBox, upd_rows_.clear(), layout();
      break;
    case kUpdateClose: {  // what was updated, on the status line
      std::string done, failed;
      for (const UpdateRow& r : upd_rows_) {
        if (r.state == UpdateRow::kDone) done += (done.empty() ? "" : ", ") + r.name + " " + r.to;
        if (r.state == UpdateRow::kFailed) failed += (failed.empty() ? "" : ", ") + r.name;
      }
      status_ = (done.empty() ? std::string() : "Updated: " + done + ".") + (failed.empty() ? "" : (done.empty() ? "" : " ") + std::string("Not updated: ") + failed + ".");
      status_good_ = failed.empty();
      upd_box_ = kNoBox, upd_rows_.clear(), layout();
      break;
    }
    case kPm:
      if (gone(1)) return layout();
      if (o_.bins[kPmAt].empty()) break;
      if (pm_dir_.empty() && !pm_found_.empty()) {  // the search's find: offered to be copied in
        files_pm_ = true, from_files_ = false, status_.clear();
        if (sdlfe::family::sdl_env("LAUNCHER_GO")) auto_go_ = auto_ok_ = true;  // checks: its INSTALL pressed
        look_at(pm_found_);
      } else if (pm_dir_.empty()) {  // its files to find first, as MechWarrior 3's
        if (!status_for(1)) {  // b6: only its update finds its files
          older_game(1, kPm);
          break;
        }
        files_pm_ = true, from_files_ = false, status_.clear();
        screen_ = kSetupScreen, layout();
      } else {
        start_pm();
      }
      break;
    case kMw1:
      if (!mw1_remake_) break;  // no remake in this package: its button is greyed
      if (!mw1_needs().empty()) {  // MW1: the other two games first, said (before its own folder too)
        status_ = "MechWarrior 1 " + mw1_needs() + ".", status_good_ = false;
        layout();
      } else if (!kit_known_[2] && mw1_game_.empty()) {
        not_answered(2, kMw1);  // its status unknown: asked again, never "older" (mech1-remake-re #2)
      } else if (mw1_served() && !kit_set_up(2)) {
        open_kit_files(2, true);  // its MechWarrior (1989) through its own setup, on the launcher's screens (b5)
      } else if (!mw1_served() && mw1_game_.empty()) {
        mw1_too_old();
      } else {
        run_mw1_remake();
      }
      break;
    case kInstallFile:  // a game's own download, picked: checked against a SHA256SUMS beside it first
      status_ = "Pick a game's download: a .zip on Windows, a .dmg on the Mac, an .AppImage on Linux.", status_good_ = true;
      ask_file(kInstallFile, kPackageFiles, 1);
      break;
    case kInstallFileGo:  // ADD ANYWAY: a file nothing could check, the player's choice
      install_file_go();
      break;
    case kBack:
      if (screen_ == kConfirm && confirm_go_ == 6) {
        confirm_go_ = 0, screen_ = kMain, status_.clear(), layout();
        break;
      }
      if (screen_ == kNotes) return activate(kNotesOk);  // Escape on the notes: as OK
      if (o_.setup_only && screen_ == kSetupScreen && o_.choose_again && have_files())  // Shift's: on with these
        return files_pm_ ? use_pm(pm_dir_, pm_in_use()) : play();
      if (o_.setup_only && screen_ == kSetupScreen) done_ = true;  // a plain start's QUIT
      else if (screen_ == kConfirm && confirm_go_ == 3) return activate(kKeepOld);  // Escape: nothing removed
      else if (screen_ == kConfirm && confirm_go_ == 2) screen_ = kDataScreen, layout();
      else if (screen_ == kConfirm && confirm_go_ == 4) screen_ = kMain, layout();  // Vulkan's: the main screen
      else if (screen_ == kConfirm && confirm_go_ == 8) screen_ = disc_back_ == kSetupScreen ? kSetupScreen : kNotes, layout();
      else if (screen_ == kConfirm && confirm_go_ == 7 && place_files_)  // a files DOWNLOAD's where: nothing fetched, its page
        place_game_ = -1, place_files_ = false, page_game_ >= 0 ? open_game_page(page_game_) : (screen_ = kMain, layout());
      else if (screen_ == kConfirm && confirm_go_ == 7 && place_file_)  // LOCATE's file: nothing installed, its page again
        place_game_ = locate_game_ = -1, place_file_ = false, page_game_ >= 0 ? open_game_page(page_game_) : (screen_ = kMain, layout());
      else if (screen_ == kConfirm && confirm_go_ == 7) place_game_ = -1, screen_ = kMain, layout();  // INSTALL's where: nothing done
      else if (screen_ == kConfirm && confirm_go_ == 9) needs_game_ = -1, needs_missing_.clear(), screen_ = kMain, layout();  // nothing done
      else if (screen_ == kConfirm) screen_ = kSetupScreen, layout();
      else if (screen_ == kDataScreen) screen_ = kSetupScreen, status_.clear(), layout();
      else if (screen_ == kControls) ctl_cancel(""), open_game_page(ctl_game_);
      else if (screen_ == kCopies) screen_ = kSetupScreen, status_.clear(), layout();
      else if (screen_ == kSetupScreen && files_page_ >= 0) from_files_ = false, open_game_page(files_page_);  // its page
      else screen_ = kMain, from_files_ = false, status_.clear(), layout();
      break;
    case kNotesOk:
      status_.clear();
      if (play_after_notes_ && pm_after_notes_) {
        play_after_notes_ = pm_after_notes_ = false;
        notes_refresh();  // MW3's again
        screen_ = kMain, layout();
        start_game(true);
      } else if (play_after_notes_) {
        play_after_notes_ = false;
        play();
      } else {
        screen_ = kMain, layout();
      }
      break;
    case kFind: search(); break;  // the usual places and the drives first, then the one picker
    case kPickFile:
    case kCopyPick:
      status_ = "Pick the copy to use: " + (kit_files_ >= 0 ? kit_ask_.pick_words : std::string("a disc image, a download, or Mech3.exe")) + ".";
      status_good_ = true;
      screen_ = kSetupScreen, layout();
      ask_file(kPoint, kGameFiles, kGameFilesCount);
      break;
    case kPickFolder:  // a folder where the picker takes files only: an installed copy's, the disc's
      ask_folder(screen_ == kConfirm ? kAddDisc : kPoint);
      break;
    case kPlayNoMusic:  // the no-music dialog: on into the game it was for
      status_.clear();
      if (play_after_notes_) return screen_ = kNotes, activate(kNotesOk);
      if (o_.setup_only && have_files()) return files_pm_ ? use_pm(pm_dir_, pm_in_use()) : play();
      screen_ = kMain, layout();
      if (files_pm_) start_pm();
      else play();
      break;
    case kPickOther:  // the found copy passed over: the one picker
      if (confirm_go_ == 8) {  // another than the one without music
        ask_file(kAddDisc, kDiscFiles, kDiscFilesCount);
        break;
      }
      status_ = "Pick the copy to use: " + (kit_files_ >= 0 ? kit_ask_.pick_words : std::string("a disc image, a download, or Mech3.exe")) + ".";
      status_good_ = true;
      screen_ = kSetupScreen, layout();
      ask_file(kPoint, kGameFiles, kGameFilesCount);
      break;
    case kAddDisc: {  // a disc in a drive first, then one picker: its image or any file of the disc
      const std::vector<std::string> discs;  // b6: the drives' look is the game's (its disc's files); the picker here
      if (!discs.empty()) {
        add_disc(discs.front());
      } else {
        status_ = "No disc in a drive. Pick its image (.cue .iso), a download (.zip) or any file of the disc.", status_good_ = true;
        layout();
        ask_file(kAddDisc, kDiscFiles, kDiscFilesCount);
      }
      break;
    }
    case kPatch: ask_file(kPatch, kZip, 2); break;  // unreachable: no plate (the patch is built in)
    case kInstallTo:  // CHANGE FOLDER: the game's folder, picked (picked: game_folder_in)
      status_ = "Pick where the game goes. A folder that holds other files gets a folder of the game's own inside it.", status_good_ = true;
      ask_folder(kInstallTo);
      break;
    case kNeedsGo: needs_go(); break;
    case kPlaceGo: {  // the card's INSTALL, once asked where (LOCATE's file: installed from it, BT-117)
      const int i = place_game_;
      if (i < 0 || i >= upgrades::update::game_count()) break;
      if (!place_.empty()) {
        std::string error;
        if (!sdlfe::games::claim_game_folder(place_, upgrades::update::game_at(i), &error)) {
          status_ = (place_files_ ? "Nothing was downloaded: " : "Nothing was installed: ") + error + ".", status_good_ = false;
          std::printf("mw3: launcher: %s\n", status_.c_str());
          layout();
          break;
        }
      }
      if (place_file_) {
        install_file_go();
        break;
      }
      if (place_files_) {  // a files row's DOWNLOAD: kept for its next one and the card's own fetch, then fetched
        const std::string key = std::string("files_") + upgrades::update::game_info(upgrades::update::game_at(i)).key;
        files_place_[i] = place_ == game_root(i) ? std::string() : place_, own::save_config_value(o_.write_dir, key, files_place_[i]);
        std::printf("mw3: launcher: games: %s's game files go into %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key,
                    (fs::path(place_) / "install").make_preferred().string().c_str());
        place_game_ = -1;
        return activate(kFixFiles + i);
      }
      install_game_now(i);
      break;
    }
    case kGo: {
      if (kit_files_ >= 0) {  // the game claims its folder itself
        kit_install();
        break;
      }
      if (!files_into_.empty()) {  // the game's own folder, made the game's before anything goes in
        std::string error;
        if (!sdlfe::games::claim_game_folder(files_into_, upgrades::update::game_at(files_pm_ ? 1 : 0), &error)) {
          status_ = "Nothing was copied: " + error + ".", status_good_ = false;
          std::printf("mw3: launcher: %s\n", status_.c_str());
          layout();
          break;
        }
      }
      if (files_served()) {  // the game copies its files in (the folder claimed above, as it claims it too)
        std::vector<std::string> ask{"--install", pending_source_};
        if (!files_into_.empty()) ask.insert(ask.end(), {"--folder", files_into_});
        served_work(Work::kInstallIt, files_pm_ ? "INSTALLING PIRATE'S MOON" : "INSTALLING MECHWARRIOR 3", ask);
        break;
      }
      older_game(files_pm_ ? 1 : 0);  // b6: only a game that serves its setup copies its files in
      break;
    }
    case kCancel:
      if (work_) work_->cancel = true;
      break;
    default: break;
  }
}

// Work a quit stops: what the player pressed for, or a game's original files on its card. A look at a pick changes
// nothing; the old copy's removal ends before we do; the launcher's own update restarts it.
bool Launcher::quit_loses_work() const {
  if (work_ && work_->kind == Work::kUpdateDownload) return false;
  if (upd_box_ == kRunBox) return true;
  if (!work_) return false;
  switch (work_->kind) {
    case Work::kOther:
    case Work::kLook:
    case Work::kKitLook:
    case Work::kRemoveData: return false;
    default: return true;
  }
}

void Launcher::ask_quit(const char* how) {
  if (quit_box_) return void(std::printf("mw3: launcher: quit: %s: asked already\n", how));
  if (!quit_loses_work()) return void(done_ = true);
  quit_box_ = true, quit_from_ = focus_ >= 0 && focus_ < static_cast<int>(buttons_.size()) ? buttons_[focus_].id : -1;
  std::printf("mw3: launcher: quit: %s: asked: %s\n", how, quit_words().c_str());
  layout();
  if (o_.hidden || !win_) return;
  if (SDL_GetWindowFlags(win_) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(win_);  // Quit from the Dock or the taskbar: the question seen
  SDL_RaiseWindow(win_);
}

void Launcher::close_quit_box(const char* why) {
  quit_box_ = false;
  std::printf("mw3: launcher: quit: %s\n", why);
  layout();
}

// What stops, and what is left then (each work's own cancel).
std::string Launcher::quit_words() {
  if (upd_box_ == kRunBox) return "Your updates are still being installed. If you quit now, the one at work stops, and what is not updated yet keeps the version it has.";
  if (!work_) return "";
  const auto name = [](int i) { return i >= 0 ? std::string(upgrades::update::game_info(upgrades::update::game_at(i)).name) : std::string("The game"); };
  switch (work_->kind) {
    case Work::kGameInstall:
      return work_game_ >= 0 && !game_bin(work_game_).empty()
                 ? name(work_game_) + " is still being updated. If you quit now, the update stops and the version you have stays."
                 : name(work_game_) + " is still being installed. If you quit now, the install stops and is undone.";
    case Work::kGameFileCheck: return "The game is still being installed. If you quit now, the install stops and is undone.";
    case Work::kOriginal: return name(work_game_) + "'s game files are still coming. If you quit now, that stops, and it starts over the next time.";
    case Work::kInstallIt:
    case Work::kKitInstall: return "Your game files are still being copied in. If you quit now, the copy stops and is undone.";
    case Work::kAddDisc: return "The files from your disc are still being added. If you quit now, that stops.";
    case Work::kConvert: return "The movies are still being converted. If you quit now, that stops, and it goes on the next time.";
    case Work::kMoveData: return "Your data is still being moved. If you quit now, the move stops and everything stays where it was.";
    case Work::kUninstall: return name(page_game_) + " is still being uninstalled. If you quit now, a part of it may stay.";
    default: return "";
  }
}

void Launcher::nav(int action) {
  const int n = static_cast<int>(buttons_.size());
  const int at = focus_ >= 0 ? focus_ : hot_;
  if (action == 1 || action == -1) {
    int f = at;
    for (int i = 0; i < n; ++i) {
      f = ((f < 0 ? (action > 0 ? -1 : 0) : f) + action + n) % n;
      if (buttons_[f].enabled) break;
    }
    focus_ = f;
    if (f >= 0) sync_ui(), ui_.into_view(f);  // a panel scrolled out of the list comes into it
  } else if (action == 2 && at >= 0 && at < n && buttons_[at].enabled) {
    activate(buttons_[at].id);
  } else if (action == 3) {
    activate(quit_box_ ? kQuitStay : screen_ != kMain ? kBack : upd_box_ == kEndBox ? kUpdateClose : upd_box_ != kNoBox ? kUpdateCancel : settings_open_ ? kSettings : kQuit);
  }
}

void Launcher::nav_dir(int dir, bool wrap) {
  const int n = static_cast<int>(buttons_.size());
  const int at = focus_ >= 0 ? focus_ : hot_;
  const int linear = dir == 0 || dir == 2 ? -1 : 1;
  float ax, ay, aw, ah;
  if (at < 0 || at >= n) return nav(linear);
  sync_ui();
  if (!ui_.button_box(at, &ax, &ay, &aw, &ah)) return nav(linear);
  const float cx = ax + aw / 2, cy = ay + ah / 2;
  int best = -1;
  float best_score = 0;
  for (int b = 0; b < n; ++b) {
    float x, y, w, h;
    if (b == at || !buttons_[b].enabled || !ui_.button_box(b, &x, &y, &w, &h)) continue;
    const float dx = x + w / 2 - cx, dy = y + h / 2 - cy;
    const float along = dir == 0 ? -dy : dir == 1 ? dy : dir == 2 ? -dx : dx;
    const float across = dir < 2 ? std::fabs(dx) : std::fabs(dy);
    if (along < 1 || across > along) continue;  // within 45 degrees of the way pressed
    const float score = along + 2 * across;
    if (best < 0 || score < best_score) best = b, best_score = score;
  }
  if (best < 0) return wrap ? nav(linear) : void();
  focus_ = best;
  sync_ui(), ui_.into_view(best);
}

// Keys and a pad while a download or an install is at work (BT-175): Escape or B cancels; anything else picks CANCEL
// first and presses it only once picked, so a second A on DOWNLOAD never stops what the first began.
void Launcher::work_keys(const SDL_Event& e) {
  bool back = false, press = false;
  if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
    const SDL_Keycode k = e.key.key;
    back = k == SDLK_ESCAPE, press = k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE;
    if (!back && !press && k != SDLK_TAB && k != SDLK_UP && k != SDLK_DOWN && k != SDLK_LEFT && k != SDLK_RIGHT) return;
  } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
    const int b = e.gbutton.button;
    back = b == SDL_GAMEPAD_BUTTON_EAST || b == SDL_GAMEPAD_BUTTON_BACK, press = b == SDL_GAMEPAD_BUTTON_SOUTH || b == SDL_GAMEPAD_BUTTON_START;
  } else {
    if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) pad_event(e);  // the stick; a held d-pad let go
    return;
  }
  if (back) return activate(kCancel);
  if (press && focus_ >= 0) return nav(2);
  nav(1);
}

// A pad's buttons heard (closed with the subsystem). A check (--hidden) opens no real one.
void Launcher::open_pad(SDL_JoystickID id) {
  if (o_.hidden && !SDL_IsJoystickVirtual(id)) return;
  SDL_OpenGamepad(id);
}

void Launcher::pad_hold(int dir, bool stick) {
  pad_dir_ = dir, pad_stick_ = stick, pad_next_ = SDL_GetTicks() + kPadRepeatFirstMs;
  pad_move(dir, true);
}

// WHAT'S NEW showing: up and down scroll the notes (held: on), left and right move along the buttons; else nav_dir.
void Launcher::pad_move(int dir, bool wrap) {
  if (dir < 2 && notes_shown()) return ui_.scroll_notes(dir ? 1.0f : -1.0f);
  nav_dir(dir, wrap);
}

void Launcher::pad_tick() {
  if (pad_dir_ < 0 || SDL_GetTicks() < pad_next_) return;
  pad_next_ = SDL_GetTicks() + kPadRepeatMs;
  pad_move(pad_dir_, false);
}

// --- CONTROLLERS (BT-164). The recipe and the file are the game's (`game --controls`); the capture is the kit's, as
// the in-game page's (rekit/sdl/controls_input.h), so either writes the same file.
bool Launcher::cfg_offered(int i) {
  return i >= 0 && kit_known_[i] && kit_status_[i].configure >= rekit::kServedConfigure && !game_bin(i).empty();
}

// CONFIGURE (BT-133; the kit's rekit/sdl/configure.h): the game's `--setup --configure`, its settings in the kit's own
// window, no play. Tracked as a run of the game, so PLAY and CONFIGURE wait while it is open, its output to a file of
// ours as run_kit's, its status read again when it closes. Not counted as a play.
void Launcher::configure_game(int i) {
  if (!cfg_offered(i) || running(i) || work_) return;
  const std::string bin = game_bin(i), name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  const char* key = upgrades::update::game_info(upgrades::update::game_at(i)).key;
  const char* args[] = {bin.c_str(), "--setup", "--configure", nullptr};
  std::error_code ec;
  const fs::path dir = !o_.write_dir.empty() ? fs::path(o_.write_dir) : fs::temp_directory_path(ec);
  const std::string out = (dir / (std::string(key) + "-configure-output.log")).string();
  SDL_IOStream* io = SDL_IOFromFile(out.c_str(), "wb");
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(args));
  if (io) {
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, io);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  }
  SDL_Process* p = nullptr;
  {
    const sdlfe::ChildEnv own(props, bin, say_update(i));
    p = sdlfe::create_process(props);
  }
  SDL_DestroyProperties(props);
  if (io) SDL_CloseIO(io);
  if (!p) {
    status_ = name + " did not start: " + SDL_GetError(), status_good_ = false;
    std::printf("mw3: launcher: %s\n", status_.c_str());
    return layout();
  }
  std::printf("mw3: launcher: configure %s: %s --setup --configure started%s\n", key, bin.c_str(), io ? (", its output to " + out).c_str() : "");
  track(i, p, name, true);
  runs_[i].configure = true, status_ = "The settings window is open.";
  if (io) runs_[i].out = out;
  layout();
}

bool Launcher::ctl_offered(int i) {
  return i >= 0 && kit_known_[i] && kit_status_[i].controls >= rekit::kServedControls && !game_bin(i).empty();
}

void Launcher::open_controls(int i) {
  if (!ctl_offered(i)) return;
  std::string why;
  rekit::Controls c;
  std::string file;
  if (!sdlfe::games::kit_controls(game_bin(i), &c, &file, 10, &why)) {
    std::printf("mw3: launcher: controls: %s gave no setup (%s)\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, why.c_str());
    status_ = "This game's controller setup could not be read.", status_good_ = false;
    return layout();
  }
  ctl_ = c, ctl_file_ = file, ctl_game_ = i, ctl_toml_ = rekit::Toml{};
  ctl_toml_.text = rekit::sdl::read_controls_text(ctl_file_);
  rekit::sdl::add_gamepad_mappings(ctl_toml_, [](const std::string& s) { std::printf("mw3: launcher: %s\n", s.c_str()); });
  std::printf("mw3: launcher: controls: %s, %zu entries, file %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, c.entries.size(), file.c_str());
  ctl_find_pads();
  const bool keys = focus_ >= 0;
  status_.clear(), ctl_said_.clear(), screen_ = kControls;
  layout();
  for (const char* group : {"plates", "foot"})  // keys or a pad: the first device's SET UP (all greyed: BACK)
    for (size_t b = 0; keys && b < buttons_.size() && focus_ < 0; ++b)
      if (buttons_[b].group == group && buttons_[b].enabled) focus_ = static_cast<int>(b);
}

void Launcher::ctl_find_pads() {
  int n = 0;
  SDL_JoystickID* ids = SDL_GetJoysticks(&n);
  std::vector<CtlPad> pads;
  for (int k = 0; ids && k < n; ++k) {
    if (vpad_ && !SDL_IsJoystickVirtual(ids[k])) continue;  // a check (LAUNCHER_VPAD) sees its own pad only
    CtlPad c;
    c.id = ids[k], c.guid = rekit::sdl::joystick_guid(ids[k]);
    const char* name = SDL_GetJoystickNameForID(ids[k]);
    c.name = name && *name ? name : "Controller";
    if (SDL_IsGamepad(ids[k])) {
      c.gp = SDL_GetGamepadFromID(ids[k]);
      if (!c.gp) c.gp = SDL_OpenGamepad(ids[k]);  // closed with the subsystem
    }
    c.js = c.gp ? SDL_GetGamepadJoystick(c.gp) : SDL_GetJoystickFromID(ids[k]);
    if (!c.js) c.js = SDL_OpenJoystick(ids[k]);
    pads.push_back(c);
  }
  SDL_free(ids);
  ctl_pads_ = pads;
  std::string said;
  for (const CtlPad& c : ctl_pads_) said += (said.empty() ? "" : ", ") + c.name + (c.gp ? "" : " (unknown)");
  std::printf("mw3: launcher: controls: controllers: %s\n", said.empty() ? "none" : said.c_str());
}

void Launcher::ctl_start(int dev) {
  if (screen_ != kControls || ctl_game_ < 0 || running(ctl_game_) || dev < 0 || dev > static_cast<int>(ctl_pads_.size())) return;
  ctl_dev_ = dev, ctl_said_.clear(), status_.clear(), pad_dir_ = -1;
  ctl_rd_.reset();
  if (dev == 0) {
    ctl_generic_ = false;
    ctl_cap_ = std::make_unique<rekit::Capture>(rekit::capture_steps(ctl_, rekit::Input::kKeyboard), rekit::Input::kKeyboard);
  } else {
    const CtlPad& c = ctl_pads_[static_cast<size_t>(dev - 1)];
    ctl_generic_ = !c.gp;
    ctl_rd_.rest_from(c.js);
    ctl_cap_ = ctl_generic_ ? std::make_unique<rekit::Capture>(rekit::generic_capture_steps(), rekit::Input::kJoystick)
                            : std::make_unique<rekit::Capture>(rekit::capture_steps(ctl_, rekit::Input::kPad), rekit::Input::kPad);
  }
  std::printf("mw3: launcher: controls: set up %s%s\n", dev ? ctl_pads_[static_cast<size_t>(dev - 1)].name.c_str() : "the keyboard",
              ctl_generic_ ? " (its layout first)" : "");
  ctl_asked_.clear();
  ctl_layout(kCtlCancel);
}

void Launcher::ctl_cancel(const char* why) {
  if (!ctl_cap_) return;
  if (*why) std::printf("mw3: launcher: controls: setting up stopped (%s)\n", why);
  const int dev = ctl_dev_;
  ctl_cap_.reset(), ctl_dev_ = -1, ctl_said_.clear();
  ctl_layout(kCtlSetUp + dev);
}

// CONTROLLERS laid out again, a key's or a pad's focus kept: on `id` (CANCEL while one is set up; after, the device's
// SET UP), else where it was.
void Launcher::ctl_layout(int id) {
  const int was = focus_ >= 0 && focus_ < static_cast<int>(buttons_.size()) ? buttons_[focus_].id : -1;
  layout();
  if (was < 0) return;
  focus_ = -1;
  for (int want : {id, was})
    for (size_t b = 0; b < buttons_.size() && focus_ < 0; ++b)
      if (buttons_[b].id == want && buttons_[b].enabled) focus_ = static_cast<int>(b);
}

// An input while one is set up: the device's (true: taken); the mouse's never (CANCEL stays clickable). A pad other than
// the one set up: its B or Back stops a keyboard's setup.
bool Launcher::ctl_event(const SDL_Event& e) {
  if (!ctl_cap_) return false;
  const uint64_t now = SDL_GetTicks();
  auto in = [&](rekit::Input::Device d, const std::string& name, bool down) {
    if (name.empty() || !ctl_cap_) return;
    const std::string s = down ? ctl_cap_->press({d, name}, now) : ctl_cap_->release({d, name}, now);
    if (!s.empty()) ctl_said_ = s, ctl_said_bad_ = s != "SKIPPED";
    else if (down) ctl_said_.clear();
    ctl_step_done();
  };
  const bool key = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP;
  if (ctl_dev_ == 0) {
    if (key && !(e.type == SDL_EVENT_KEY_DOWN && e.key.repeat)) in(rekit::Input::kKeyboard, SDL_GetKeyName(e.key.key), e.type == SDL_EVENT_KEY_DOWN);
    else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK))
      ctl_cancel("a controller's B");
    return key || (e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type < SDL_EVENT_FINGER_DOWN);
  }
  if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !e.key.repeat) return ctl_cancel("Esc"), true;
  const size_t k = static_cast<size_t>(ctl_dev_ - 1);
  if (k >= ctl_pads_.size()) return false;
  const CtlPad& c = ctl_pads_[k];
  ctl_rd_.pad(e, c.id, c.gp, ctl_generic_, in);
  return key || (e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type < SDL_EVENT_FINGER_DOWN);
}

// A capture finished: a generic pass's layout added (then the game's pass on the pad it makes), or the bindings saved.
void Launcher::ctl_step_done() {
  if (!ctl_cap_) return;
  if (!ctl_cap_->done()) {
    const rekit::CaptureStep& s = ctl_cap_->steps()[ctl_cap_->at()];
    if (s.label == ctl_asked_) return sync_ui();
    ctl_asked_ = s.label, std::printf("mw3: launcher: controls: asks %s (step %zu of %zu)\n", s.label.c_str(), ctl_cap_->at() + 1, ctl_cap_->steps().size());
    return sync_ui();
  }
  if (ctl_generic_) {
    CtlPad& c = ctl_pads_[static_cast<size_t>(ctl_dev_ - 1)];
    const std::string mapping = rekit::generic_mapping(*ctl_cap_, c.guid, c.name);
    ctl_toml_.set(rekit::kMappingTable, c.guid, rekit::toml_quote(mapping));
    const bool added = SDL_AddGamepadMapping(mapping.c_str()) >= 0;
    std::printf("mw3: launcher: controls: %s's layout %s\n", c.name.c_str(), added ? "added" : "refused by SDL");
    if (added && !rekit::sdl::write_controls_text(ctl_file_, ctl_toml_.text)) std::printf("mw3: launcher: controls: the layout not saved\n");
    if (added && SDL_IsGamepad(c.id)) c.gp = SDL_OpenGamepad(c.id), c.js = c.gp ? SDL_GetGamepadJoystick(c.gp) : c.js;
    if (!added || !c.gp) {
      ctl_cancel("");
      status_ = "This controller could not be set up.", status_good_ = false;
      return sync_ui();
    }
    const int dev = ctl_dev_;
    ctl_start(dev);
    ctl_said_ = "LAYOUT SAVED", ctl_said_bad_ = false;
    return sync_ui();
  }
  const bool kb = ctl_dev_ == 0;
  const CtlPad* c = kb ? nullptr : &ctl_pads_[static_cast<size_t>(ctl_dev_ - 1)];
  rekit::save_capture(&ctl_toml_, *ctl_cap_, kb ? rekit::Input::kKeyboard : rekit::Input::kPad, kb ? "" : c->guid, kb ? "" : c->name);
  const std::string who = kb ? std::string("The keyboard") : c->name;
  const int dev = ctl_dev_;
  ctl_cap_.reset(), ctl_dev_ = -1, ctl_said_.clear();
  if (rekit::sdl::write_controls_text(ctl_file_, ctl_toml_.text)) {
    std::printf("mw3: launcher: controls: %s saved in %s\n", who.c_str(), ctl_file_.c_str());
    status_ = who + " is set up.", status_good_ = true;
  } else {
    std::printf("mw3: launcher: controls: not saved\n");
    status_ = "Could not save " + ctl_file_ + ".", status_good_ = false;
  }
  ctl_layout(kCtlSetUp + dev);
}

void Launcher::ctl_tick() {
  if (!ctl_cap_ || screen_ != kControls) return;
  const std::string s = ctl_cap_->tick(SDL_GetTicks());
  if (!s.empty()) ctl_said_ = s, ctl_said_bad_ = s != "SKIPPED";
  if (ctl_cap_->hold(SDL_GetTicks()) > 0 || !s.empty()) sync_ui();  // the hold's bar
  ctl_step_done();
}

// A pad's d-pad held, its left stick and its shoulders (BT-164); its A, B, Start and Back as before (the run loop).
void Launcher::pad_event(const SDL_Event& e) {
  if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
    if (e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTX && e.gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
    SDL_Gamepad* g = SDL_GetGamepadFromID(e.gaxis.which);
    const int x = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX ? e.gaxis.value : g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX) : 0;
    const int y = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY ? e.gaxis.value : g ? SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY) : 0;
    const int m = std::max(std::abs(x), std::abs(y));
    const int dir = std::abs(y) >= std::abs(x) ? (y < 0 ? 0 : 1) : (x < 0 ? 2 : 3);
    if (m > kStickOn && !(pad_stick_ && pad_dir_ == dir)) pad_hold(dir, true);
    else if (m < kStickOff && pad_stick_) pad_dir_ = -1, pad_stick_ = false;
    return;
  }
  const int b = e.gbutton.button;
  const int dir = b == SDL_GAMEPAD_BUTTON_DPAD_UP ? 0 : b == SDL_GAMEPAD_BUTTON_DPAD_DOWN ? 1 : b == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? 2
                  : b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT ? 3 : -1;
  if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
    if (dir >= 0 && dir == pad_dir_ && !pad_stick_) pad_dir_ = -1;
    return;
  }
  if (dir >= 0) return pad_hold(dir, false);
  if ((b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || b == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) && screen_ == kGamePage && !page_confirm_) {
    const bool was = page_notes_;
    activate(b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ? kPageTabGame : kPageTabNotes);  // the page's tabs
    for (size_t k = 0; k < buttons_.size() && page_notes_ != was; ++k)  // the tab opened, picked
      if (buttons_[k].kind == "flat tab current") focus_ = static_cast<int>(k);
  }
}

// LAUNCHER_VPAD (checks, BT-164): a virtual pad, then its buttons pressed in turn ("down,south,hold:down:700,
// stick:right,lb"; "unplug": out and in again; "wait:/file": held until it is there), a few frames apart, each step's
// focus logged; through SDL's own pad events, so the window's focus rule (LAUNCHER_PAD_BACKGROUND) applies as to a real pad.
void Launcher::vpad_steps() {
  static const char* const steps = sdlfe::family::sdl_env("LAUNCHER_VPAD");
  if (!steps) return;
  if (!vpad_) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD, d.naxes = SDL_GAMEPAD_AXIS_COUNT, d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.name = "Launcher check pad";
    vpad_ = SDL_AttachVirtualJoystick(&d);
    std::printf("mw3: launcher: virtual pad %s\n", vpad_ ? "attached" : SDL_GetError());
    if (sdlfe::family::sdl_env("LAUNCHER_VJOY")) {  // and a joystick SDL has no layout for (CONTROLLERS' generic pass)
      SDL_VirtualJoystickDesc r;
      SDL_INIT_INTERFACE(&r);
      r.type = SDL_JOYSTICK_TYPE_UNKNOWN, r.naxes = 4, r.nbuttons = 12, r.nhats = 1, r.name = "Launcher check joystick";
      vjoy_ = SDL_AttachVirtualJoystick(&r);
      std::printf("mw3: launcher: virtual joystick %s\n", vjoy_ ? "attached" : SDL_GetError());
    }
    vpad_wait_ = 10;
    return;
  }
  SDL_Joystick* j = SDL_GetJoystickFromID(vpad_);
  if (!j || vpad_wait_-- > 0) return;
  if (!vpad_held_.empty()) {
    if (SDL_GetTicks() < vpad_until_) return;
    const std::string h = vpad_held_;
    vpad_held_.clear();
    SDL_Joystick* r = vjoy_ ? SDL_GetJoystickFromID(vjoy_) : nullptr;
    if (h.rfind("stick", 0) == 0) SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTX, 0), SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTY, 0);
    else if (h.rfind("jb", 0) == 0 && r) SDL_SetJoystickVirtualButton(r, std::atoi(h.c_str() + 2), false);
    else if (h == "jh" && r) SDL_SetJoystickVirtualHat(r, 0, SDL_HAT_CENTERED);
    else SDL_SetJoystickVirtualButton(j, std::atoi(h.c_str()), false);
    vpad_wait_ = 4;
    return;
  }
  const std::string all = steps;
  if (vpad_logged_ != vpad_at_ && vpad_at_ > 0) {  // the last step's focus, once
    vpad_logged_ = vpad_at_;
    const int f = focus_ >= 0 ? focus_ : hot_;
    std::printf("mw3: launcher: pad focus %s%s\n", f >= 0 && f < static_cast<int>(buttons_.size()) ? buttons_[f].log_name().c_str() : "(none)",
                notes_shown() ? (" (notes at line " + std::to_string(ui_.notes_top()) + ")").c_str() : "");
  }
  if (vpad_at_ > all.size()) return;
  const size_t comma = std::min(all.find(',', vpad_at_), all.size());
  std::string s = all.substr(vpad_at_, comma - vpad_at_);
  std::error_code ec;
  if (s.rfind("wait:", 0) == 0 && !fs::exists(s.substr(5), ec)) return;  // held until that file is there
  vpad_at_ = comma + 1;
  Uint64 hold = 80;
  if (s.rfind("hold:", 0) == 0) {
    const size_t c = s.find(':', 5);
    hold = c == std::string::npos ? 700 : std::strtoull(s.c_str() + c + 1, nullptr, 10);
    s = s.substr(5, c == std::string::npos ? std::string::npos : c - 5);
  }
  std::printf("mw3: launcher: pad step %s\n", s.c_str());
  if (s == "unplug") {  // the next frame plugs one in again
    SDL_DetachVirtualJoystick(vpad_), vpad_ = 0;
    return;
  }
  if (s.rfind("stick:", 0) == 0) {
    const std::string w = s.substr(6);
    const bool x = w == "left" || w == "right";
    SDL_SetJoystickVirtualAxis(j, x ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_LEFTY, w == "left" || w == "up" ? -32768 : 32767);
    vpad_held_ = "stick";
  } else if ((s.rfind("jb", 0) == 0 || s.rfind("jh", 0) == 0) && vjoy_) {  // the joystick's button n, its hat at a mask
    SDL_Joystick* r = SDL_GetJoystickFromID(vjoy_);
    if (!r) r = SDL_OpenJoystick(vjoy_);
    if (s[1] == 'b') SDL_SetJoystickVirtualButton(r, std::atoi(s.c_str() + 2), true), vpad_held_ = s;
    else SDL_SetJoystickVirtualHat(r, 0, static_cast<Uint8>(std::atoi(s.c_str() + 2))), vpad_held_ = "jh";
  } else {
    static const std::pair<const char*, int> names[] = {
        {"up", SDL_GAMEPAD_BUTTON_DPAD_UP},     {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN}, {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
        {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT}, {"south", SDL_GAMEPAD_BUTTON_SOUTH},  {"east", SDL_GAMEPAD_BUTTON_EAST},
        {"start", SDL_GAMEPAD_BUTTON_START},    {"back", SDL_GAMEPAD_BUTTON_BACK},      {"lb", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {"rb", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}};
    int b = -1;
    for (const auto& [n, v] : names)
      if (s == n) b = v;
    if (b < 0) return;
    SDL_SetJoystickVirtualButton(j, b, true);
    vpad_held_ = std::to_string(b);
  }
  vpad_until_ = SDL_GetTicks() + hold;
}

// A file or a folder dropped on the window (2026-11-24): what this screen's picker would have answered.
void Launcher::dropped(const std::string& path) {
  int what = 0;
  if (screen_ == kSetupScreen || screen_ == kCopies || (screen_ == kConfirm && confirm_go_ == 1)) what = kPoint;
  else if (screen_ == kNotes && notes_layout().add_y >= 0) what = kAddDisc;
  else if (screen_ == kConfirm && confirm_go_ == 8) what = kAddDisc;
  else if (screen_ == kGamePage && !page_confirm_)  // LOCATE's, while it is offered: a release's file is installed (BT-176)
    what = work_ || running(page_game_) || source_[page_game_] == kBeside ? kGameLink : kGameLocate;
  std::printf("mw3: launcher: dropped: %s%s\n", path.c_str(), what ? "" : " (nothing asked for here)");
  if (what) picked(what, path);
}

// The least a vsynced frame takes: the display's refresh, a tenth under so that vsync does the pacing; 60 Hz unknown.
Uint64 Launcher::display_frame() const {
  const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win_));
  const float hz = m && m->refresh_rate >= 24.0f ? std::min(m->refresh_rate, 500.0f) : 60.0f;
  return static_cast<Uint64>(0.9e9 / hz);
}

LauncherChoice Launcher::run() {
  const bool shot = !o_.shot.empty();
  // Where the start's time goes ("pretty slow"), in the log.
  const Uint64 t0 = SDL_GetTicksNS();
  auto ms = [](Uint64 a, Uint64 b) { return static_cast<double>(b - a) / 1e6; };
  // Each game's program and its --status first (b2): the asks run beside the fonts and the rest, and are waited for
  // where the checks of MechWarrior 3's and Pirate's Moon's files were, so the first frame has every panel's lines.
  if (o_.pm) files_pm_ = true, o_.pm_write_dir = o_.write_dir, o_.cfg_pm_install = o_.cfg_install;  // mw3pm's own start
  starting_ = true;
  resolve_games();
  const std::string dir = assets_dir();
  const Uint64 t_art = SDL_GetTicksNS();
  const std::string font = font_path(dir);
  std::printf("mw3: launcher: font %s\n", font.empty() ? "none found: its text will be blank" : font.c_str());
  const std::string body_font = body_font_path(dir);
  std::printf("mw3: launcher: small lines' font %s\n", body_font.empty() ? "none found" : body_font.c_str());
  if (!ui_.init(dir, font, body_font)) std::fprintf(stderr, "mw3: launcher: its screens cannot be set up (RmlUi)\n");
  ui_.art_from(sdlfe::catalog::cache_dir(o_.write_dir));  // a fetched catalog's badges the package does not carry
  const Uint64 t_font = SDL_GetTicksNS();
  // Ours: the game draws with Vulkan on Linux, this window does not; said here, before PLAY.
  vulkan_ = vulkan_check();
  const bool vulkan_said = vulkan_ != Vulkan::kOk;
  status_collect();
  find_install();
  const Uint64 t_install = SDL_GetTicksNS();
  find_pm();
  pm_refresh();
  find_mw1(true);  // after the two it needs: its status is asked with their copies (b5), on its own thread
  if (!o_.shot.empty() || o_.play_mw1 || o_.play_pm || o_.play || quit_after_ > 0) asks_wait();  // checks, shots: known
  // Each game's program's own version, read from its file (the package's
  // programs come from different tags: mw3 and this one from main's, mw3pm
  // from pm's).
  mw3_program_ = o_.bins[kMw3At].empty() ? (games_on_ ? std::string() : std::string(REKIT_LAUNCHER_VERSION)) : program_tag(0);
  if (!o_.bins[kPmAt].empty()) pm_program_ = program_tag(1);
  if (mw1_remake_) mw1_program_ = program_tag(2);  // MechWarrior 1 Remake's, from a mw1-vX.Y.Z tag on mw1
  std::printf("mw3: launcher: programs: MechWarrior 3 %s", mw3_program_.empty() ? "unknown" : mw3_program_.c_str());
  if (!o_.bins[kPmAt].empty()) std::printf(", Pirate's Moon %s", pm_program_.empty() ? "unknown" : pm_program_.c_str());
  if (mw1_remake_) std::printf(", MechWarrior 1 %s", mw1_program_.empty() ? "unknown" : mw1_program_.c_str());
  std::printf("\n");
  start_games_check();
  start_self_check();  // the launcher's own update, quietly (2026-11-23)
  {  // the launcher's own update, counted here (the new one) once: the old one's note taken, whatever comes of it (2.1.0)
    SelfCount c;
    bool github = false;
    const bool noted = sdlfe::take_update_note(o_.write_dir, &c.from, &c.to, &github);
    if (noted) {
      c.src = github ? "github" : "mirror";
      if (c.to == sdlfe::own_version()) self_count_.push_back(c);
      else std::printf("mw3: launcher: counts: an update note to %s, but this is %s: not sent\n", c.to.c_str(), sdlfe::own_version().c_str());
    }
    // Its own install, or an update put in place by hand (docs/launcher.md, Counts), from its version record.
    std::string last;
    if (!own_setup())
      switch (sdlfe::launcher_start(o_.write_dir, o_.launcher_seen, noted, sdlfe::own_version(), &last)) {
        case sdlfe::LauncherStart::kInstall: self_count_.push_back({"install", "", sdlfe::own_version(), "none", "launcher"}); break;
        case sdlfe::LauncherStart::kHand: self_count_.push_back({"update", last, sdlfe::own_version(), "none", "hand"}); break;
        case sdlfe::LauncherStart::kNone: break;
      }
  }
  {  // the catalog: a player's start fetches on a thread, the list on screen meanwhile (a check run fetched first, but
     // MW3_CATALOG_START=late leaves it to this, as a player's start)
    const char* start = sdlfe::family::sdl_env("CATALOG_START");
    if ((!check_run_ && settings::on(settings::kCatalogAtStart)) || (start && std::strcmp(start, "late") == 0)) {
      start_catalog_fetch("the start");
      catalog_start_wait_ = catalog_asking_;
    }
    else catalog_next_ms_ = SDL_GetTicks() + catalog_every_ms();
  }
  self_count_try(!catalog_asking_);  // the catalog in use names counts now, or no fetch will come
  report_start_try(!catalog_asking_);
  std::printf("mw3: launcher: art %.0f ms, font %.0f ms, the statuses and the install search %.0f ms\n", ms(t0, t_art),
              ms(t_art, t_font), ms(t_font, t_install));
  // The first start's notes (no install= in mw3.cfg yet: PLAY saves one),
  // on their own screen before the main one; logged on every start.
  notes_refresh();
  const bool first_start = o_.cfg_install.empty() && !notes_.empty();
  if (shot) {
    if (vulkan_said && (o_.screen.empty() || o_.screen == "main")) show_vulkan();  // as the start below shows it
    if (o_.screen == "setup" || o_.screen == "pick" || o_.screen == "files")
      screen_ = kSetupScreen, from_files_ = o_.screen == "files";
    if (o_.screen == "pick") status_ = "Not found on this computer or in a disc drive. Pick it: a disc image, a download, or Mech3.exe.";
    if (o_.screen == "notes" || o_.screen == "disc") screen_ = kNotes;
    // Pirate's Moon's notes as its start shows them (start_pm), and with ADD FROM MY DISC's answer.
    if (o_.screen == "pmnotes" || o_.screen == "pmdisc") {
      files_pm_ = true;
      notes_ = pm_notes(nullptr);
      for (const std::string& n : notes_) std::printf("mw3: launcher: note: %s\n", n.c_str());
      screen_ = kNotes;
    }
    if (o_.screen == "pmdisc") status_ = "No disc in a drive. Pick its image (.cue .iso), a download (.zip) or any file of the disc.";
    if (o_.screen == "data") screen_ = kDataScreen;
    if (o_.screen == "found") {  // a find offered: its plate (click: other files), INSTALL, BACK
      screen_ = kConfirm, confirm_go_ = 1, found_name_ = "MechWarrior 3", found_sub_ = "Click to pick other files";
      files_words_ = "An installed copy of MechWarrior 3 version 1.2.";
      files_confirm_text();
    }
    if (o_.screen == "found")
      if (const char* to = sdlfe::family::sdl_env("LAUNCHER_FILES_TO"); to && *to) picked(kInstallTo, to);  // CHANGE FOLDER's pick, shown
    if (o_.screen == "place" || o_.screen.rfind("place:", 0) == 0) {  // a card's first INSTALL asking where ("place:<key>":
      int g = 0;                                                         // that game's, BT-117; MW3_LAUNCHER_INSTALL_TO: a pick shown)
      for (int i = 0; i < upgrades::update::game_count(); ++i)
        if (o_.screen.size() > 6 && o_.screen.substr(6) == upgrades::update::game_info(upgrades::update::game_at(i)).key) g = i;
      if (checks_[g].release.tag.empty()) checks_[g].release.tag = g ? upgrades::update::catalog_game(upgrades::update::game_at(g)).tag_prefix + "1.3.1" : "v1.3.1";
      place_game_ = g, place_ = games_place_[g], confirm_go_ = 7, screen_ = kConfirm;
      if (const char* to = sdlfe::family::sdl_env("LAUNCHER_INSTALL_TO"); to && *to) picked(kInstallTo, to);
    }
    if (o_.screen == "nomusic") {
      files_pm_ = true, screen_ = kConfirm, confirm_go_ = 8;
      confirm_text_ = "That disc image has no CD audio tracks, so there is no music in it. The game plays fine without its music.";
    }
    if (o_.screen == "update") {  // the check (MW3_UPDATE_API in shots) and a newer release's screen
      update_ = std::make_shared<upgrades::update::Verdict>(check_for_updates(REKIT_LAUNCHER_VERSION));
      if (update_->kind == upgrades::update::Verdict::kNewer) show_update();
    }
    if (o_.screen == "settings") settings_open_ = true;  // the top bar's gear's panel (BT-152)
    if (o_.screen == "updatebox") upd_open_after_check_ = true, recheck();  // CHECK FOR UPDATES, then UPDATE ALL (N) pressed (MW3_UPDATE_API)
    if (o_.screen == "disc") status_ = "No disc in a drive. Pick its image (.cue .iso), a download (.zip) or any file of the disc.";
    if (o_.screen.rfind("game:", 0) == 0)  // a game's page (its gear): "game:" and its key
      for (int i = 0; i < upgrades::update::game_count(); ++i)
        if (o_.screen.substr(5) == upgrades::update::game_info(upgrades::update::game_at(i)).key) open_game_page(i);
    if (o_.screen == "chifiles") open_kit_files(4, false);  // a kit game's find screen (MW3_CHI_BIN)
    if (o_.screen == "copies" || o_.screen == "pmcopies")  // GAME FILES' list, MW3's or Pirate's Moon's
      files_pm_ = o_.screen == "pmcopies", from_files_ = true, find_copies(), screen_ = kCopies;
    for (int i = 0; i < upgrades::update::game_count(); ++i)  // a game's page (its gear): game:<key>, game:<key>:uninstall
      if (const std::string k = std::string("game:") + upgrades::update::game_info(upgrades::update::game_at(i)).key;
          o_.screen == k || o_.screen == k + ":uninstall" || o_.screen == k + ":notes") {
        if (screen_ != kGamePage || page_game_ != i) open_game_page(i);  // once (the loop above opens game:<key>): WHAT'S NEW lands once
        page_confirm_ = o_.screen == k + ":uninstall", page_notes_ = page_notes_ || o_.screen == k + ":notes";
      }
    if (o_.screen == "work") {
      screen_ = kWorking;
      work_ = std::make_unique<Work>();
      work_->title = "INSTALLING MECHWARRIOR 3";
      work_->progress = {"Copying the movies", 0.62, "VIDEO\\C1M3.AVI"};
    }
    if (o_.screen == "needs") {  // INSTALL's ask for what a game needs (MechWarrior 1 Remake's: both others)
      needs_game_ = 2, confirm_go_ = 9, screen_ = kConfirm;
      confirm_text_ = "MechWarrior 1 Remake needs MechWarrior 3 and Pirate's Moon. Install all three? Up to 1.4 GB.";
    }
    // Checks of the messages' room: MW3_LAUNCHER_SHOT_STATUS the screen's message, _WORDS its words (an ask's question)
    if (const char* t = sdlfe::family::sdl_env("LAUNCHER_SHOT_STATUS")) status_ = t, status_good_ = false;
    if (const char* t = sdlfe::family::sdl_env("LAUNCHER_SHOT_WORDS")) (screen_ == kConfirm ? confirm_text_ : shot_words_) = t;
    if (const char* g = sdlfe::family::sdl_env("LAUNCHER_SHOT_GAME")) picked_ = g;  // checks: the banner's game (BT-107)
    layout();
    if (!buttons_.empty()) hot_ = 0;
    if (sdlfe::family::sdl_env("LAUNCHER_SHOT_STATUS")) hot_ = -1;  // its message, not a hovered card's tip
    const Uint64 td = SDL_GetTicksNS();
    // Drawn without a window; MW3_LAUNCHER_SHOT_SIZE (checks): as in a window of that many pixels (1708x960).
    int sw = W, sh = H;
    if (const char* size = sdlfe::family::sdl_env("LAUNCHER_SHOT_SIZE")) std::sscanf(size, "%dx%d", &sw, &sh);
    SDL_Surface* canvas = SDL_CreateSurface(std::clamp(sw, 64, 8192), std::clamp(sh, 64, 8192), SDL_PIXELFORMAT_XRGB8888);
    ren_ = canvas ? SDL_CreateSoftwareRenderer(canvas) : nullptr;
    if (!ren_ || !ui_.attach(ren_)) std::fprintf(stderr, "mw3: launcher: its screens cannot be drawn\n");
    draw();
    if (const char* y = sdlfe::family::sdl_env("LAUNCHER_LIST_Y")) ui_.scroll_list(static_cast<float>(std::atof(y)));  // checks: a shot scrolled
    draw();
    SDL_RenderPresent(ren_);
    if (sdlfe::family::sdl_env("LAUNCHER_SHOT_GAME") && sel_panel_ >= 0)  // its line, else its description (BT-110)
      std::printf("mw3: launcher: banner line: %s\n", (panels_[sel_panel_].lines.empty() ? panels_[sel_panel_].desc : panels_[sel_panel_].lines[0].text).c_str());
    if (sdlfe::family::sdl_env("LAUNCHER_SHOT_GAME"))  // BT-110b: a blocked card's tip stays off it
      std::printf("mw3: launcher: header status: %s\n", ui_.text("#top .status").c_str());
    if (sdlfe::family::sdl_env("LAUNCHER_SHOT_GAME"))  // checks: where the banner's lines and buttons are drawn (BT-107)
      for (const char* s : {"#banner fit.title", "#banner .ver", "#banner btn", "#banner btn.gear img", "#banner btn fit.label", "btn.cover",
                            "btn.cover .name", "btn.cover .foot", "btn.cover fit.series", "#banner .desc", ".gamepage .tabs", ".gamepage .tabs btn"})
        for (const std::string& b : ui_.boxes(s)) std::printf("mw3: launcher: box %s: %s\n", s, b.c_str());
    if (settings_open_)  // checks: where the gear and its panel's rows are drawn (BT-152)
      for (const char* s : {"#row btn", "#row btn.gear img", "#drop .box", "#drop btn.switch", "#drop btn.switch fit.label", "#drop btn.switch fit.sub",
                            "#drop btn.switch .toggle"})
        for (const std::string& b : ui_.boxes(s)) std::printf("mw3: launcher: box %s: %s\n", s, b.c_str());
    if (hot_ >= 0)
      std::printf("mw3: launcher: hover %s:%s\n", buttons_[hot_].log_name().c_str(), buttons_[hot_].enabled ? " edge" : "");
    std::printf("mw3: launcher: first frame drawn %.0f ms after the start (its draw %.1f ms)\n", ms(t0, SDL_GetTicksNS()),
                ms(td, SDL_GetTicksNS()));
    SDL_SaveBMP(canvas, o_.shot.c_str());
    ui_.detach();
    SDL_DestroyRenderer(ren_), ren_ = nullptr;
    SDL_DestroySurface(canvas);
    work_.reset();
    return {};
  }
  // A game without its files opens the find screen only when it is chosen;
  // a plain mw3 start that found none shows that screen alone.
  if (o_.setup_only) screen_ = kSetupScreen;
  else if (install_.ok && !install_.elsewhere && first_start) screen_ = kNotes, mw3_notes_seen();  // a find elsewhere: after its copy
  if (o_.choose_again && sdlfe::family::sdl_env("LAUNCHER_GO")) auto_go_ = auto_ok_ = true;  // checks: a pick's INSTALL (and notes' OK)
  if (o_.choose_again && have_files())  // Shift at a plain start: what is in use, and the way on
    status_ = "In use: " + files_dir() + ". FIND THE GAME to choose other files, or PLAY to go on.", status_good_ = true;
  if (vulkan_said) show_vulkan();  // ours: before anything else, so PLAY never reaches the game's box
  layout();
  // A game's own start is not high pixel density: the game takes that window (one window into the
  // game), and its sizes are the window's points (SdlWindow, SdlInput).
  SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
  if (!o_.setup_only && !o_.pm) flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
  if (o_.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
  if (o_.hidden) flags |= SDL_WINDOW_HIDDEN;
  win_ = SDL_CreateWindow(o_.setup_only || o_.pm ? (o_.pm ? "Pirate's Moon" : "MechWarrior 3") : sdlfe::family::get().window_title.c_str(), o_.win_w, o_.win_h, flags);
  if (!win_ || !(ren_ = SDL_CreateRenderer(win_, nullptr)) || !ui_.attach(ren_)) {
    std::fprintf(stderr, "mw3: launcher: no window (%s): straight to the game\n", SDL_GetError());
    return install_.ok ? LauncherChoice{LauncherChoice::kPlay, install_.dir} : LauncherChoice{};
  }
  // Drawn while its edge is dragged too: the system holds the loop below then (the Mac, Windows) and only asks for the
  // window's picture.
  SDL_AddEventWatch(&Launcher::exposed, this);
  SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");  // its X is the window's event alone, never a quit beside it (BT-196)
  listen_for_quits();
  // Paced by the display ("pretty slow"): a fixed SDL_Delay(15) was
  // 16 to 31 ms on Windows' 15.6 ms timer, and no vsync let frames tear.
  // MW3_LAUNCHER_NOVSYNC (checks): the timed sleep instead, to compare.
  vsync_ = !sdlfe::family::sdl_env("LAUNCHER_NOVSYNC") && settings::on(settings::kVsync) && SDL_SetRenderVSync(ren_, 1);
  if (vsync_ && sdlfe::family::sdl_env("LAUNCHER_UNPACED")) SDL_SetRenderVSync(ren_, 0);  // checks: a present that does not wait, as a window not on screen
  // A pad steps through the plates too (nav); never while another window has the keyboard (a game the launcher
  // started, played with the same pad: BT-164). LAUNCHER_PAD_BACKGROUND (checks): a window that never gets the focus.
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, sdlfe::family::sdl_env("LAUNCHER_PAD_BACKGROUND") ? "1" : "0");
  SDL_InitSubSystem(SDL_INIT_GAMEPAD);
  if (o_.play) auto_ok_ = true, activate(kMw3);  // its notes' OK pressed too
  // Checks: keys or a pad as a list ("next,next,press"), each step logged; with MW3_LAUNCHER_NAV_LATE, once the
  // start's own update check has answered (its footer button is there to reach).
  if (!sdlfe::family::sdl_env("LAUNCHER_NAV_LATE")) nav_steps();
  // Checks: GAME FILES opened on Pirate's Moon, or MechWarrior 1's, as from its page.
  if (const char* g = sdlfe::family::sdl_env("LAUNCHER_FILES"); g && std::strcmp(g, "pm") == 0) open_files(1);
  else if (g && std::strcmp(g, "mw1") == 0) open_files(2);
  // Checks: a pick as if made in the find screen's dialog (after any NAV
  // steps: GAME FILES), INSTALL and the notes' OK pressed.
  if (const char* to = sdlfe::family::sdl_env("LAUNCHER_MOVE_TO")) {  // checks: the data folder's move, its MOVE pressed
    from_files_ = true;
    picked(kDataPick, to);
    if (screen_ == kConfirm && confirm_go_ == 2) activate(kMoveGo);
  }
  if (const char* add = sdlfe::family::sdl_env("LAUNCHER_ADD")) add_disc(add);  // checks: ADD FROM MY DISC's pick
  if (!o_.look_first.empty()) {  // a plain start's find, offered to be copied in
    if (sdlfe::family::sdl_env("LAUNCHER_GO")) auto_go_ = auto_ok_ = true;  // checks: its INSTALL (and notes' OK) pressed
    look_at(o_.look_first);
  }
  const char* pick = sdlfe::family::sdl_env("LAUNCHER_PICK");
  // --launcher-pm with none yet and a pick: its find screen, the pick installed, then started.
  const bool pm_pick = o_.play_pm && !o_.bins[kPmAt].empty() && pm_dir_.empty() && pick;
  if (pm_pick) auto_play_ = true, activate(kPm), o_.quit_after_game = true;
  if (pick && (screen_ == kSetupScreen || !install_.ok))  // MW3_LAUNCHER_NO_PLAY (checks): the game's button left to the player
    auto_go_ = auto_ok_ = true, auto_play_ = !sdlfe::family::sdl_env("LAUNCHER_NO_PLAY"), look_at(pick);
  if (o_.play_mw1) {
    // checks: MECHWARRIOR 1 pressed; its own setup's screens (b5), with MW3_LAUNCHER_PICK as the pick, then the game
    if (pick && mw1_served() && !kit_set_up(2)) auto_go_ = true;
    activate(kMw1);
    if (pick && kit_files_ == 2 && screen_ == kSetupScreen) kit_look(pick);
    done_ = !asking_ && !work_ && !any_checking();
    quit_after_mw1_ = !done_;  // a pick, an install or its status still to come: ended once done (the loop below)
  }
  if (o_.play_pm && !pm_pick) {  // never the picker: a check has nobody to answer it
    if (pm_dir_.empty() && !pm_found_.empty() && sdlfe::family::sdl_env("LAUNCHER_GO"))  // checks: the find offered, INSTALL
      auto_play_ = true, o_.quit_after_game = true, activate(kPm);           // pressed, copied in, then started
    else if (pm_dir_.empty()) done_ = true;
    else auto_ok_ = true, activate(kPm), o_.quit_after_game = true, done_ = !running(1);  // its notes' OK; refused: quit
  }
  while (!done_) {
    for (bool& f : status_fresh_) f = false;  // a status asked again when a panel's lines are made after now (b2)
    asks_collect();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      SDL_ConvertEventToRenderCoordinates(ren_, &e);
      if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(win_)) ask_quit("the window's close button");
      if (e.type == SDL_EVENT_QUIT) {  // the Mac's Cmd+Q and Dock, or the computer's (sdl_quit.h)
        if (system_quits_) done_ = true, std::printf("mw3: launcher: quit: told to by the system: not asked\n");
        else ask_quit("the app's Quit");
      }
      if (e.type == SDL_EVENT_GAMEPAD_ADDED) open_pad(e.gdevice.which);  // plugged in at any time: a download, a game's start (BT-175)
      if (asking_ && !ask_shown_ && e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {  // the panel up (a sheet takes the focus)
        ask_shown_ = true;
        std::printf("mw3: launcher: the picker took the focus %.0f ms after it was asked for\n",
                    static_cast<double>(SDL_GetTicksNS() - ask_at_) / 1e6);
      }
      if (any_starting() && !quit_box_) continue;  // a game is starting: the launcher waits for its first frame
      if (asking_ || (screen_ == kWorking && !quit_box_)) {
        if (screen_ == kWorking && e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
          sync_ui();
          ui_.mouse_move(e.button.x, e.button.y);
          if (const int h = ui_.over(); h >= 0) activate(buttons_[h].id);
        }
        if (!asking_) work_keys(e);
        continue;
      }
      if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {  // a file or a folder dropped: as picked on this screen
        if (!quit_box_) dropped(e.drop.data);
        continue;
      }
      if (screen_ == kControls && ctl_event(e)) continue;  // a device being set up takes its own inputs
      if (screen_ == kControls && (e.type == SDL_EVENT_JOYSTICK_ADDED || e.type == SDL_EVENT_JOYSTICK_REMOVED) && !ctl_cap_) {
        ctl_find_pads(), layout();
        continue;
      }
      if (e.type == SDL_EVENT_MOUSE_MOTION) {
        if (ui_stale_) sync_ui();
        ui_.mouse_move(e.motion.x, e.motion.y);
        const int h = ui_.over();
        if (h != hot_) {
          hot_ = h, focus_ = -1;
        }
      } else if (e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        ui_.mouse_leave();
      } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
        if (ui_stale_) sync_ui();
        ui_.mouse_move(e.button.x, e.button.y);
        ui_.mouse_button(true);
        follow_ = ui_.over() < 0;  // the scrollbar, it may be
        hot_ = ui_.over();         // asked again: the mouse may not have moved since the last layout (BT-175)
        if (hot_ >= 0) focus_ = -1;
        press_ = hot_ >= 0 ? buttons_[hot_].id : -1;
      } else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
        if (ui_stale_) sync_ui();
        ui_.mouse_button(false);
        ui_.mouse_move(e.button.x, e.button.y);
        hot_ = ui_.over();
        if (hot_ >= 0 && buttons_[hot_].id != press_) continue;  // not the button pressed: dragged to, or drawn there since
        // The settings' panel (BT-152): a click outside it puts it away (on the gear: the gear's own press does).
        if (settings_open_ && !quit_box_ && !ui_.over_any("#drop .box") && !(hot_ >= 0 && buttons_[hot_].id == kSettings)) {
          activate(kSettings);
          continue;
        }
        // A press, never a scrollbar drag's end over a button.
        if (!follow_ && hot_ >= 0 && buttons_[hot_].enabled) {
          const int id = buttons_[hot_].id;
          activate(id);
          // A cover double-clicked (2.5.0): its game's button, as the banner shows it (PLAY, DOWNLOAD, ...).
          if (id >= kCover && id < kCover + upgrades::update::game_count() && e.button.clicks >= 2 && screen_ == kMain)
            for (const Button& b : buttons_)
              if (b.group == "banner") {
                const bool on = b.enabled && b.kind != "gear" && b.kind != "seg";
                std::printf("mw3: launcher: cover double-clicked: %s%s\n", b.log_name().c_str(), on ? "" : " (off: nothing done)");
                if (on) activate(b.id);
                break;
              }
        }
      } else if (e.type == SDL_EVENT_MOUSE_WHEEL) {  // the panels, the notes
        ui_.mouse_wheel(e.wheel.y);
        follow_ = screen_ == kMain;
      } else if (notes_scroll(e) != 0) {
        ui_.scroll_notes(notes_scroll(e));  // WHAT'S NEW (2.2.0): up and down scroll the notes, left and right the buttons (a pad: pad_move)
      } else if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        pad_event(e);
      } else if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        // Keys and a pad alike: the arrows or the d-pad (and the left stick, held: repeated) move to the nearest
        // button that way (BT-164), Tab steps through them in order, Enter or A presses, Escape or B goes back.
        enum { kNone, kNext, kPrev, kPress, kEscape } a = kNone;
        if (e.type == SDL_EVENT_KEY_DOWN) {
          const SDL_Keycode k = e.key.key;
          if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT) {
            nav_dir(k == SDLK_UP ? 0 : k == SDLK_DOWN ? 1 : k == SDLK_LEFT ? 2 : 3);
            continue;
          }
          if (k == SDLK_TAB) a = (e.key.mod & SDL_KMOD_SHIFT) ? kPrev : kNext;
          else if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) a = kPress;
          else if (k == SDLK_ESCAPE) a = kEscape;
        } else {
          const int b = e.gbutton.button;
          if (b == SDL_GAMEPAD_BUTTON_SOUTH || b == SDL_GAMEPAD_BUTTON_START) a = kPress;
          else if (b == SDL_GAMEPAD_BUTTON_EAST || b == SDL_GAMEPAD_BUTTON_BACK) a = kEscape;
          else pad_event(e);
        }
        nav(a == kNext ? 1 : a == kPrev ? -1 : a == kPress ? 2 : a == kEscape ? 3 : 0);
      }
    }
    if (asking_ && !ask_pending_) {
      int what = 0;
      std::string path;
      bool answered = false, cancelled = false;
      {
        std::lock_guard<std::mutex> g(pick_.m);
        answered = pick_.answered, cancelled = pick_.cancelled, what = pick_.what, path = pick_.path;
      }
      if (answered) {
        asking_ = false;
        std::printf("mw3: launcher: the picker answered (%s) %.0f ms after it was asked for\n", cancelled ? "cancelled" : "a pick",
                    static_cast<double>(SDL_GetTicksNS() - ask_at_) / 1e6);
        if (!cancelled) picked(what, path);
      } else {
        // While the panel is up the launcher stops drawing and waits in the
        // run loop: on the Mac the panel is another process answering through
        // the main run loop, which a vsync frame loop served once a frame
        // (the picker took a long time to open).
        SDL_WaitEventTimeout(nullptr, 50);
        continue;
      }
    }
    if (work_ && work_->done) finish_work();
    take_games_check();
    take_self_check();
    take_bg_game();
    update_bg_row();
    if (quit_box_ && !quit_loses_work()) close_quit_box("the work ended: the launcher stays open");
    auto_update_games();
    take_notes_ask();
    take_catalog();
    job_tick();
    for (int i = 0; i < upgrades::update::kMaxGames && !work_; ++i)  // an UPDATE that waited for its game's end
      if (update_after_[i] && !running(i)) update_after_[i] = false, install_game(i);
    if (needs_wait_ >= 0 && !work_ && screen_ == kMain && !needs_asking(needs_wait_)) {  // a DOWNLOAD that waited for a need's check
      const int g = needs_wait_;
      needs_wait_ = -1;
      if (needs_wait_play_) ask_needs(g, true);
      else install_game(g);
    }
    auto_original();
    update_hooks();
    if (const char* name = sdlfe::family::sdl_env("LAUNCHER_PRESS"); name && !press_done_ && screen_ == kMain) {  // work too: a card's CANCEL  // checks: a button by its log name, once it can be
      const char* when = sdlfe::family::sdl_env("LAUNCHER_PRESS_WHEN");  // checks: and once that file is there
      std::error_code ec;
      int id = -1;
      for (const Button& b : buttons_)
        if (b.enabled && b.log_name() == name) id = b.id;
      if (id < 0)  // a game not in the banner (2.5.0): its cover picked first, so its buttons are there next time
        for (const auto& [n, key] : cover_names_)
          if (picked_ != key && (name == n || name == n + " UPDATE" || name == n + " SETTINGS" || name == n + " CANCEL"))
            picked_ = key, std::printf("mw3: launcher: picked %s for %s\n", key.c_str(), name), layout();
      if (id >= 0 && (!when || fs::exists(when, ec))) {
        press_done_ = true;
        if (original_auto_ && work_) std::printf("mw3: launcher: pressed %s (its card: %s)\n", name, original_line().c_str());
        else std::printf("mw3: launcher: pressed %s\n", name);
        activate(id);
      }
    }
    // checks (BT-112): after MW3_LAUNCHER_PRESS, these names ("|" between) pressed in turn on any screen, once each can be
    if (const char* then = sdlfe::family::sdl_env("LAUNCHER_PRESS_THEN"); then && press_done_ && !work_) {
      std::vector<std::string> names;
      for (std::string s = then; !s.empty();) {
        const size_t bar = s.find('|');
        names.push_back(s.substr(0, bar)), s = bar == std::string::npos ? std::string() : s.substr(bar + 1);
      }
      if (press_then_ < names.size() && names[press_then_].rfind("DROP ", 0) == 0) {  // a file dropped on the window
        static std::string file;  // the event's until it is read
        file = names[press_then_++].substr(5);
        SDL_Event e{};
        e.type = SDL_EVENT_DROP_FILE, e.drop.data = file.c_str();
        SDL_PushEvent(&e);
      } else if (press_then_ < names.size())
        for (const Button& b : buttons_)
          if (b.enabled && b.log_name() == names[press_then_]) {
            std::printf("mw3: launcher: pressed %s\n", names[press_then_++].c_str());
            activate(b.id);
            break;
          }
    }
    if (const char* late = sdlfe::family::sdl_env("LAUNCHER_NAV_LATE"); late && !games_check_ && !self_check_ && !nav_late_) {  // checks: the steps once the start's checks have answered (a path: and that file is there)
      std::error_code ec;
      std::fflush(stdout);  // the check reads it as it goes
      if (late[0] != '/' || fs::exists(late, ec)) nav_late_ = true, nav_steps();
    }
    if (games_on_ && !install_file_asked_ && sdlfe::family::sdl_env("LAUNCHER_INSTALL_FILE") && screen_ == kMain && !work_)
      install_file_asked_ = true, activate(kInstallFile);  // checks: INSTALL FROM A DOWNLOADED FILE pressed (the picker's MW3_LAUNCHER_PICKER)
    if (quit_after_mw1_ && !asking_ && !ask_pending_ && !work_ && !any_running() && !any_checking()) done_ = true;
    watch_game();
    const Uint64 ta = SDL_GetTicksNS();
    draw();
    const Uint64 tb = SDL_GetTicksNS();
    SDL_RenderPresent(ren_);
    const Uint64 tc = SDL_GetTicksNS();
    if (!frames_) std::printf("mw3: launcher: first frame shown %.0f ms after the start\n", ms(t0, tc));
    if (ask_pending_) {
      std::printf("mw3: launcher: the picker's notice shown\n");
      open_picker();
    }
    mouse_steps();
    vpad_steps();
    pad_tick();
    ++frames_, draw_ms_ += ms(ta, tb), present_ms_ += ms(tb, tc);
    // MW3_LAUNCHER_FRAMES (checks): not while MW3_LAUNCHER_GAME_INSTALL's press waits on the games check or its work runs
    // (2026-11-28: under load a mirror download outlasted 300 frames and the run ended mid-update, nothing installed).
    // MW3_LAUNCHER_FRAMES_HOLD=checks (checks that read a check's answer; mech3-re's launcher reads it alike): also not
    // while the start checks run (the launcher's own, the games') or work they started. Off, a stalled check is quit on.
    const bool pressing = (sdlfe::family::sdl_env("LAUNCHER_GAME_INSTALL") && ((!game_install_pressed_ && games_check_) || work_ || job_)) ||
                          (sdlfe::family::sdl_env("LAUNCHER_UPDATE_ALL") && (work_ || upd_box_ == kRunBox || (!upd_hooked_ && update_count() > 0)));  // UPDATE ALL's run, to its end
    // MW3_LAUNCHER_FRAMES_HOLD=running (checks that read a started game's end, 2026-11-30): also not while a game it
    // started runs; under load one outlived the frames and its end went unlogged. A comma joins the two ("checks,running").
    const char* hold = sdlfe::family::sdl_env("LAUNCHER_FRAMES_HOLD");
    const auto holds = [hold](const char* what) {
      if (!hold) return false;
      const std::string h = std::string(",") + hold + ",";
      return h.find(std::string(",") + what + ",") != std::string::npos;
    };
    const bool holding = (holds("checks") && (self_check_ || games_check_ || work_ || job_)) || (holds("running") && any_running()) ||
                         (holds("background") && (bg_game_ || (bg_stage_ && !bg_stage_->done)));  // BT-136
    if (quit_after_ > 0 && frames_ >= quit_after_ && !any_checking() && !notes_ask_ && !pressing && !holding) done_ = true;
    // No vsync: the rest of a frame at the settings' rate (60 a second), to the nanosecond. With it, never faster than a little over the display:
    // macOS does not hold a present back for a window not on screen (behind a fullscreen game), and at some 950 frames a
    // second its drawables piled up to tens of gigabytes (2026-11-25, docs/launcher.md, Pacing).
    const Uint64 spent = SDL_GetTicksNS() - ta, frame = vsync_ ? display_frame() : static_cast<Uint64>(1e9 / settings::get(settings::kFramesWithoutVsync));
    if (spent < frame) SDL_DelayPrecise(frame - spent);
    // Covered or minimised: a few frames a second, any event at once.
    // A game running and this window not the one in use (2026-11-26: the launcher stays open beside the games): the
    // same, wherever the system does not say a full-screen game covers it.
    if (!o_.hidden && (SDL_GetWindowFlags(win_) & (SDL_WINDOW_OCCLUDED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN) ||
                       (any_running() && !(SDL_GetWindowFlags(win_) & SDL_WINDOW_INPUT_FOCUS))))
      SDL_WaitEventTimeout(nullptr, settings::whole(settings::kHiddenWakeMs));
  }
  SDL_ResetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE);  // the window may go on to the game
  if (const char* path = sdlfe::family::sdl_env("LAUNCHER_FRAME_SHOT")) save_frame(path);  // checks: the last frame, as this renderer draws it
  if (frames_) {
    const double secs = ms(t0, SDL_GetTicksNS()) / 1000.0;
    std::printf("mw3: launcher: %d frames, %.1f a second; the draw %.2f ms, the present %.2f ms a frame (%s)\n", frames_,
                frames_ / std::max(secs, 0.001), draw_ms_ / frames_, present_ms_ / frames_, ren_ ? SDL_GetRendererName(ren_) : "-");
    std::printf("mw3: launcher: paced by %s%s\n", vsync_ ? "vsync" : "a timed sleep to ",
                vsync_ ? "" : (std::to_string(settings::whole(settings::kFramesWithoutVsync)) + " a second").c_str());
  }
  if (work_) work_->cancel = true;
  for (Run& r : runs_) {  // quit while a game runs: it goes on, we stop watching
    if (!r.p) continue;
    if (r.mount) mount_wait(r);  // FIX (A): not from under a game paging from this AppImage
    else SDL_DestroyProcess(r.p), r = Run();
  }
  if (choice_.kind == LauncherChoice::kPlay) {
    own::save_install(o_.write_dir, choice_.install);
    // The window goes on to the game, its renderer freed first (a window
    // drawn by an SDL renderer cannot be the GPU device's too).
    SDL_RemoveEventWatch(&Launcher::exposed, this);
    ui_.detach();
    if (ren_) SDL_DestroyRenderer(ren_), ren_ = nullptr;
    // Its window's events so far are the launcher's: a focus lost to another
    // app would reach the game as a deactivation and leave it waiting.
    SDL_FlushEvents(SDL_EVENT_WINDOW_FIRST, SDL_EVENT_WINDOW_LAST);
    choice_.window = win_;
    win_ = nullptr;
    if (choice_.window) std::printf("mw3: launcher: its window goes on to the game\n");
  }
  return choice_;
}

}  // namespace

// The games catalog (b7): the cached fetched one in use from the start, before any game is looked up; a newer one
// fetched meanwhile, on a thread, for the next start (a check run fetches first, from a stand-in only).
// Why game `key` is on this computer, for the catalog's kept entries: its record in its folder (the one its INSTALL
// picked, else any in the family's folder, else an older launcher's games folder), or a link to a program still there.
static std::string game_here(const std::string& write_dir, const std::string& games_root, bool hidden, const std::string& key) {
  std::error_code ec;
  const std::string place = cfg_path(write_dir, "games_" + key);
  for (const std::string& root : {place, games_root})
    if (!root.empty() && sdlfe::games::copy_of(root, key)) return "installed here";
  if (const std::string family = sdlfe::games::family_folder(hidden); !family.empty())
    for (const auto& e : fs::directory_iterator(family, ec))
      if (e.is_directory(ec) && sdlfe::games::copy_of(e.path().string(), key)) return "installed here";
  const std::string link = cfg_path(write_dir, "link_" + key);
  return !link.empty() && fs::is_regular_file(link, ec) ? "linked here" : "";
}

LauncherChoice run_launcher(const LauncherOptions& given) {
  // The settings file (docs/launcher-config.md): the shipped one (every key at its default), then the player's in the
  // data folder.
  for (const std::string& line : settings::load(assets_dir(), given.write_dir))
    std::printf("mw3: launcher: %s\n", line.c_str());
  sdlfe::games::clear_old_mounts();  // Mac: a disk image an earlier install's detach left (2.0.1)
  LauncherOptions o = given;
  if (!o.window_given) o.win_w = settings::whole(settings::kWindowWidth), o.win_h = settings::whole(settings::kWindowHeight);
  const std::string games_root = sdlfe::games::root(o.hidden);
  const catalog::Here here{o.write_dir, REKIT_LAUNCHER_VERSION, assets_dir(),
                           [w = o.write_dir, games_root, hidden = o.hidden](const std::string& key) { return game_here(w, games_root, hidden, key); }};
  const bool check_run = o.hidden || !o.shot.empty();
  catalog::at_start(here, check_run);
  LauncherChoice c;
  {
    Launcher l(o);  // stop_asking(false); its fetches after it (start_catalog_fetch)
    l.set_catalog(here, check_run);
    c = l.run();
  }  // stop_asking(): a fetch still asking ends at once
  return c;
}

}  // namespace sdlfe
