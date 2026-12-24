#include "frontend/sdl/system_pickers.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/family_games.h"
#include "frontend/sdl/vulkan_check.h"
#include "frontend/sdl/launcher.h"
#include "frontend/sdl/launcher_ui.h"
#include "app/parts.h"
#include "core/played.h"
#include "core/questions.h"
#include "core/runs.h"
#include "frontend/sdl/launcher_state.h"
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

#include "core/counts.h"
#include "core/controllers.h"
#include "core/data_move.h"
#include "core/finder.h"
#include "core/games.h"
#include "core/group.h"
#include "core/installs.h"
#include "core/jobs.h"
#include "core/newest.h"
#include "core/notes.h"
#include "core/own_update.h"
#include "frontend/sdl/launcher_own.h"
#include "rekit/name_kept.h"
#include "rekit/portable.h"
#include "frontend/sdl/sdl_update.h"
#include "frontend/sdl/sdl_quit.h"
#include "frontend/sdl/sdl_catalog.h"
#include "frontend/sdl/launcher_job.h"
#include "frontend/sdl/file_work.h"
#include "frontend/sdl/game_setup.h"
#include "frontend/sdl/sdl_games.h"
#include "rekit/sdl/controls_input.h"
#include "upgrades/update/games.h"
#include "upgrades/update/whats_new.h"

namespace sdlfe {

namespace {
using namespace app;
// A game's series line (BT-110): the catalog's "series", else its section (a catalog before revision 20).
std::string caps(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

// 16:9 (2026-11-08): a shot's size, and the layout's units (launcher_ui.h).
constexpr int W = 854, H = 480;
// A screen's game under BATTLETECH, by upgrades::update::Game: its catalog entry's heading (games.json).
const char* header_name(int game) { return upgrades::update::catalog_game(upgrades::update::game_at(game)).heading.c_str(); }
// A panel's words' width (assets/launcher/ui/launcher.rcss, .panel .about), its lines chosen by it.
constexpr int kRowWidth = 640 - 2 - 28 - 2 * 112;  // a game page's row: its words beside two buttons
constexpr int kAboutWidth = 752 - 2 - 12 - 76 - 16 - 16 - 224 - 14;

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

// Each question's choices (core/questions.h) as this launcher's screens draw them: the press, where the document has it,
// and its kind. One not listed is a plain way back.
struct ChoiceButton {
  const char *question, *choice;
  int id;
  const char *group, *kind;
};
constexpr ChoiceButton kChoices[] = {
    {"use_files", "other", kPickOther, "found", ""},      {"use_files", "yes", kGo, "go", "amber"},
    {"move_data", "yes", kMoveGo, "go", ""},              {"remove_old_data", "yes", kRemoveOld, "go", ""},
    {"remove_old_data", "no", kKeepOld, "go", ""},        {"unchecked_file", "yes", kInstallFileGo, "go", ""},
    {"where", "yes", kPlaceGo, "go", "amber"},            {"no_music", "yes", kPlayNoMusic, "plates", "amber"},
    {"no_music", "file", kPickOther, "pick", ""},         {"no_music", "folder", kPickFolder, "pick", ""},
    {"no_music", "no", kBack, "foot", ""},                {"needs", "yes", kNeedsGo, "go", "amber"},
    {"graphics", "yes", kVulkanAgain, "go", ""},          {"before_play", "add", kAddDisc, "disc", ""},
    {"before_play", "yes", kNotesOk, "foot", ""},         {"uninstall", "yes", kUninstallGo, "plates", ""},
    {"uninstall", "all", kUninstallAll, "plates", ""},    {"uninstall", "no", kBack, "foot", ""},
    {"quit", "no", kQuitStay, "quit", "amber"},           {"quit", "yes", kQuitStop, "quit", "flat"},
};
const ChoiceButton& choice_button(const std::string& question, const std::string& choice) {
  static constexpr ChoiceButton kOther{"", "", kBack, "go", ""};
  for (const ChoiceButton& c : kChoices)
    if (question == c.question && choice == c.choice) return c;
  return kOther;
}
// The confirm screen's form for a question (launcher.rcss).
const char* ask_look(const std::string& question) {
  return question == "use_files" ? "found" : question == "where" ? "place" : question == "needs" ? "ask titled" : question == "no_music" ? "nomusic"
         : question == "graphics" || question == "unchecked_file" ? "ask long" : "ask";
}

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

class Launcher : public App {
 public:
  explicit Launcher(const LauncherOptions& o) : App(o) {}
  ~Launcher() override {
    stop();
    SDL_RemoveEventWatch(&Launcher::exposed, this);
    ui_.detach();
    if (ren_) SDL_DestroyRenderer(ren_);
    if (win_) SDL_DestroyWindow(win_);
  }
  LauncherChoice run();

 private:
  // What App asks of the screens (app/app.h).
  void changed() override { layout(); }
  void activate(int id) override;
  void open_game_page(int i) override;
  void come_back() override { restore_window(); }
  void quit_opens() override { quit_from_ = focus_ >= 0 && focus_ < static_cast<int>(buttons_.size()) ? buttons_[focus_].id : -1; }
  void quit_asked() override;
  void folder_changed() override { focus_ = -1; }  // INSTALL picked next, not CHANGE FOLDER again
  void pick_file(int what, Picks kind) override;
  void pick_folder(int what) override { ask_folder(what); }
  bool picking() const override { return asking_ || ask_pending_; }
  std::string fitted(const std::string& s, int size, int width) const override { return text_.fit(s, size, width); }
  std::vector<std::string> wrapped(const std::string& s) const override { return text_.wrap(s, 13, kUpdateWidth); }
  bool let_to_front(SDL_Process* game) override { return allow_foreground(game); }
  void crash_box(const std::string& title, const std::string& words) override { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), words.c_str(), nullptr); }
  Window window() const override {
    const SDL_WindowFlags f = win_ ? SDL_GetWindowFlags(win_) : 0;
    return {(f & SDL_WINDOW_INPUT_FOCUS) != 0, (f & SDL_WINDOW_FULLSCREEN) != 0, (f & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED)) != 0};
  }
  std::string pad_back_words() const override { return rekit::sdl::pad_back_words(); }
  void controls_opened(const rekit::Toml& settings) override;
  void controls_starts(int device) override;
  core::ControllersEvents::Learnt controls_learn(size_t n, const std::string& mapping) override;
  void controls_asks() override { sync_ui(); }
  void controls_ended(int device) override { ctl_layout(kCtlSetUp + device); }

  // The mouse is followed as the list scrolls under it (after a wheel or a drag, until the next screen).
  bool follow_ = false, ui_stale_ = true;
  Uint64 display_frame() const;
  void layout();
  UiModel model();
  void draw();
  void sync_ui();
  void save_state();
  void save_frame(const std::string& path);
  static bool SDLCALL exposed(void* user, SDL_Event* e) {
    auto* l = static_cast<Launcher*>(user);
    if (e->type == SDL_EVENT_QUIT && system_quits()) l->system_quits_ = true;  // only known as it is sent
    if (e->type == SDL_EVENT_WINDOW_EXPOSED && e->window.data1 == 1 && l->ren_ && l->win_ && SDL_GetWindowID(l->win_) == e->window.windowID)
      l->draw(), SDL_RenderPresent(l->ren_);
    return true;
  }
  static constexpr int kNotesTop = 162;  // BEFORE YOU PLAY's first note
  struct NotesLayout {
    int size = 14, gap = 14;        // the notes' font and the space after each
    int width = 470;                // their lines' width
    int status_y = 296;             // the status line's first row
    int add_y = -1, ok_y = 384;     // ADD FROM MY DISC (-1: not there) and OK
    bool fits = true;               // above the frame's bottom at this size
  };
  NotesLayout notes_layout();
  void ask_file(int what, const SDL_DialogFileFilter* filters, int n);
  void ask_folder(int what);
  void open_picker();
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
  void work_keys(const SDL_Event& e);
  void open_pad(SDL_JoystickID id);

  SDL_Window* win_ = nullptr;
  SDL_Renderer* ren_ = nullptr;
  LauncherUi ui_;
  Text text_{&ui_, false};
  Text body_{&ui_, true};  // the panels' small lines (font_body.ttf)
  std::vector<Button> buttons_;
  int hot_ = -1, focus_ = -1;
  std::array<int, 8> laid_{};  // what the last layout showed (layout): the same again keeps the focus
  int press_ = -1;             // the button (its id) under the mouse as it went down
  int frames_ = 0;                    // frames shown, and their draw and present times (the log)
  bool vsync_ = false;
  double draw_ms_ = 0, present_ms_ = 0;
  static constexpr int kUpdateWidth = 500;
  int upd_focus_ = -1;           // the button focused after the next layout (a row just ticked)
  bool settings_open_ = false;   // the top bar's gear's panel (BT-152, Owen's layout B): the launcher's switches
  int settings_focus_ = -1;      // the button focused after the next layout (a row just flipped, the gear once shut)
  bool in_sight() const override;
  std::vector<UiPanel> rows_;    // the page's rows
  std::vector<UiLine> page_notes_lines(int i);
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
  // A page's GAME FILES (BT-112): one row per set of game files it needs, its own and each of its needs'; `need_missing`
  // a needed game's files not there (its DOWNLOAD waits for them).
  std::vector<UiPanel> file_rows(int i, bool* need_missing, int* first_missing);
  std::vector<UiPanel> files_;  // the page's
  int page_first_missing_ = 0;  // its first missing row's button (the banner's SET UP focuses it)
  // CONTROLLERS (BT-164, rekit/controls.h, docs/controls.md): a kit game's controller setup on the launcher's screens,
  // its recipe asked of the game (--controls), saved in the game's own file as the in-game page saves it.
  struct CtlPad {
    SDL_JoystickID id = 0;
    SDL_Gamepad* gp = nullptr;   // a pad SDL knows
    SDL_Joystick* js = nullptr;  // one it doesn't: the generic pass first
  };
  std::vector<CtlPad> ctl_pads_;  // each of controllers_.controllers(), as SDL has it
  rekit::sdl::InputReader ctl_rd_;
  void ctl_find_pads();
  void ctl_layout(int id);
  bool ctl_event(const SDL_Event& e);
  void restore_window();
  std::vector<UiPanel> panels_;     // the main screen's (layout)
  int sel_panel_ = -1;
  std::vector<std::pair<std::string, std::string>> cover_names_;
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

  // What only the checks do: buttons, keys, a mouse and a pad pressed for them, each asked for by a variable of the
  // family's or a --launcher- option (launcher_checks.inl). A player's start does none of it.
  void check_start();
  void check_presses() override;
  bool check_frames_over();
  void nav_steps(const char* steps);
  void mouse_steps();
  void vpad_steps();
  void update_hooks();
  void check_game_install() override;
  void check_cancel_at(int phase) override;
  void check_needs() override;
  void check_install_to();
  void check_place() override;
  void check_file_place() override;
  void check_files_place() override;
  void check_files_to() override;
  void check_go_ahead(bool notes_too = true) override;
  bool check_go() override;
  bool check_pick_other() override;
  void check_notes_ok() override;
  void check_play(int id) override;
  void check_move_old() override;
  void check_install_anyway() override;
  void check_dialog_keys() override;
  bool check_picker();
  void check_shot(const char* variable);
  int quit_after_ = sdlfe::family::sdl_env("LAUNCHER_FRAMES") ? std::atoi(sdlfe::family::sdl_env("LAUNCHER_FRAMES")) : 0;
  bool auto_go_ = false;    // MW3_LAUNCHER_PICK: its look's INSTALL pressed too
  bool auto_ok_ = false;    // and the notes' OK after it
  bool auto_play_ = false;  // and then the game's button on the games screen (W13: an install no longer starts it)
  bool pick_other_ = sdlfe::family::sdl_env("LAUNCHER_PICK_OTHER") != nullptr;  // the first find's plate clicked (other files)
  bool quit_after_mw1_ = false;        // --launcher-mw1: ended once its pick, copy and game are done
  bool game_install_pressed_ = false;  // MW3_LAUNCHER_GAME_INSTALL's press made: once, not again at a later games check
  bool job_cancel_pressed_ = false;    // MW3_LAUNCHER_CANCEL_AT's
  bool install_file_asked_ = false;    // MW3_LAUNCHER_INSTALL_FILE's
  bool upd_hooked_ = false;            // MW3_LAUNCHER_UPDATE_ALL's or _GO's
  bool nav_late_ = false;              // MW3_LAUNCHER_NAV_LATE's steps made
  bool press_done_ = false;            // MW3_LAUNCHER_PRESS's press made
  size_t press_then_ = 0;              // MW3_LAUNCHER_PRESS_THEN's names pressed so far
  SDL_JoystickID vpad_ = 0, vjoy_ = 0;  // LAUNCHER_VPAD's virtual pad; LAUNCHER_VJOY's joystick, unknown to SDL
  size_t vpad_at_ = 0, vpad_logged_ = 0;
  int vpad_wait_ = 0;
  Uint64 vpad_until_ = 0;
  std::string vpad_held_;
};

#ifndef REKIT_LAUNCHER_VERSION
#define REKIT_LAUNCHER_VERSION ""
#endif

namespace {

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

}  // namespace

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

std::vector<UiLine> Launcher::page_notes_lines(int i) {
  using namespace upgrades::update;
  const std::string installed = tag_of(i);
  std::string none;
  const std::vector<Notes> show = notes_shown(i, &none);
  std::vector<UiLine> out;
  if (const CatalogGame& e = catalog_game(game_at(i)); !e.credit.empty()) {  // its credit first (BT-112), its address shown
    std::string at = e.credit_url;
    if (at.rfind("https://", 0) == 0) at.erase(0, 8);
    out.push_back({e.credit + (at.empty() ? std::string() : " " + at), "credit"}), out.push_back({"", "blank"});
  }
  const size_t head = out.size();
  if (show.empty()) out.push_back({none, "text"});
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

std::vector<UiPanel> Launcher::file_rows(int i, bool* need_missing, int* first_missing) {
  using namespace upgrades::update;
  std::vector<UiPanel> out;
  *need_missing = false, *first_missing = 0;
  auto add_row = [&](int g, bool own) {
    const FilesRow r = files_row(g, own);
    UiPanel p = link_row(r.set.name, r.linked, r.set.words);
    p.buttons = "f" + std::to_string(out.size());
    row_button(&p, "LOCATE", r.opens_page ? kPageOpen + g : kPageFiles + g, r.opens_page || r.finds);
    if (r.downloads) row_button(&p, "DOWNLOAD", kFixFiles + g, r.can_download);
    if (!r.linked && !*first_missing)
      for (const UiLine& b : p.lines)
        if (b.keep && !*first_missing) *first_missing = std::atoi(b.kind.c_str());
    out.push_back(p);
    return r.linked;
  };
  add_row(i, true);
  for (const std::string& key : catalog_game(game_at(i)).needs) {
    Game g;
    if (game_of_key(key, &g) && static_cast<int>(g) != i && !add_row(static_cast<int>(g), false)) *need_missing = true;
  }
  return out;
}

bool Launcher::in_sight() const {
  return o_.hidden || (win_ && !(SDL_GetWindowFlags(win_) & (SDL_WINDOW_OCCLUDED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)));
}

// The launcher to the front once the last game running exits; never over a game still up.
void Launcher::restore_window() {
  if (!win_ || o_.hidden || runs_.any()) return;
  if (SDL_GetWindowFlags(win_) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(win_);  // the player's own minimize
  SDL_RaiseWindow(win_);
}

void Launcher::layout() {
  if (screen_ == kMain || screen_ == kGamePage) finder_.close();
  if (screen_ == kMain) files_page_ = -1;
  else if (upd_box_ != kRunBox) upd_box_ = kNoBox;  // asking or done: another screen closes the box
  if (screen_ != kMain || upd_box_ != kNoBox) settings_open_ = false;  // another screen or UPDATE ALL's box puts it away
  // The same screen drawn again (BT-175: a check that answered, a download done): the button a key or a pad picked stays so.
  const std::array<int, 8> place = {screen_, page_game_, page_confirm_, static_cast<int>(asked_.index()), upd_box_, settings_open_, controllers_.capture() != nullptr, quit_box_};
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
  int first_focus = -1, asked_focus = -1;  // asked: a row just ticked or flipped
  // A question's buttons (kChoices), CHANGE FOLDER before the way on. An amber one is bigger, as a panel's PLAY, and
  // focused from the start.
  auto add_choices = [&](const state::Question& q) {
    for (const state::Question::Choice& c : q.choices) {
      const ChoiceButton& look = choice_button(q.id, c.id);
      if (q.folder && c.id == "yes") add(kInstallTo, "go", "CHANGE FOLDER");
      Button& b = add(look.id, look.group, c.words, c.more);
      if (!*look.kind) continue;
      b.kind = look.kind;
      if (b.kind == "amber") first_focus = static_cast<int>(buttons_.size()) - 1;
    }
  };
  switch (screen_) {
    case kMain: {
      // The cards (2026-11-20, docs/launcher.md, The cards), one a family since 2026-11-22 (the mockups'
      // A): its badge, its name, its games as tabs (MECHWARRIOR 3 | PIRATE'S MOON; ORIGINAL | REMAKE), then the
      // selected game's status and its button along the bottom, PLAY split with its UPDATE when one is ready. The
      // badge follows the tab. Every game's line is logged once whichever tab shows (the checks read them).
      panels_.clear();
      using GC = upgrades::update::GameCheck;
      auto can_update = [&](int i) { return !games_[i].beside && !game_bin(i).empty() && checks_[i].kind == GC::kNewer; };
      struct Panel {  // a game's part of its card
        std::vector<std::string> lines;
        std::vector<size_t> keep;
        int id = 0;
        std::string label = "PLAY", name;
        bool on = true, soon = false;  // soon: not out yet (a card greyed when all its games are)
        int upd = -1;                  // the game whose UPDATE splits the button
        std::string tip;               // a blocked card's list of what is missing (the status line, under the mouse)
      };
      core::PerGame<Panel> pn;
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
        if (checks_[i].kind == GC::kNoRelease || coming(i)) {
          p.lines = {"Coming soon"}, p.label = "COMING SOON", p.on = false, p.soon = true;
        } else {
          p.lines = {"Not installed"};
          const std::string w = game_words(i);  // a line, or two at its '\n'
          const size_t nl = w.find('\n');
          p.lines.push_back(w.substr(0, nl));
          if (nl != std::string::npos) p.lines.push_back(w.substr(nl + 1));
          p.label = "DOWNLOAD", p.on = checks_[i].kind == GC::kNewer && !work();
        }
        p.keep.assign(p.lines.size(), 0);
      };
      // A game on the kit's contract, installed: its own --status in words.
      auto kit = [&](Panel& p, int i, const char* name) {
        const rekit::Status& s = games_[i].status;
        const std::string ver = games_[i].has_own ? upgrades::update::game_version(games_[i].own.tag) : s.version;
        const std::string dot = " \xc2\xb7 ";
        if (!games_[i].known) p.lines = {"Installed" + (ver.empty() ? std::string() : dot + ver), "PLAY sets it up"};
        else if (s.state == rekit::Status::kReady && !kit_set_up(i)) p.lines = {"Game files found, not set up yet", "PLAY sets them up"};
        else if (s.state == rekit::Status::kReady) p.lines = {"Ready" + (ver.empty() ? std::string() : dot + ver), s.where};
        else if (s.state == rekit::Status::kMissing) p.lines = {"Game files not found yet", "PLAY finds them"};
        else p.lines = {"Game files not ready", !s.note.empty() ? s.note : !s.missing.empty() ? "Missing: " + s.missing.front() : "PLAY sets them up"};
        if (games_[i].known && kit_set_up(i) && !s.note.empty()) p.lines.push_back(s.note);
        fix_keep(p);
        update_line(p, i);
        p.id = kKitPlay + i, p.name = name, p.on = !work(), p.upd = i;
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
      if (const int i = kMw3At; i >= 0) {  // MechWarrior 3
        Panel& p = pn[i];
        if (!has(i)) {
          install(p, i, button(i));
        } else {
          if (install_.ok) p.lines = status_lines(ready, install_.dir);
          else p.lines = {"Not found yet:", "PLAY finds your game"};
          fix_keep(p);
          update_line(p, i);
          p.id = kMw3, p.name = button(i), p.upd = i;
          own_files(p, i);
        }
        if (!entries_logged_) std::printf("mw3: launcher: entry MECHWARRIOR 3: %s\n", !has(i) ? "Not installed" : sub.c_str());
      }
      if (const int i = kPmAt; i >= 0) {  // Pirate's Moon: its program beside this one (a package with it) or installed
        Panel& p = pn[i];
        if (!has(i)) {
          install(p, i, button(i));
          if (!entries_logged_) std::printf("mw3: launcher: entry PIRATE'S MOON: Not installed\n");
        } else {
          const std::string pm_ready = "Ready, " + official_words(pm_data_, pm_program_, true) + ": " +
                                       versions_words(pm_data_, pm_program_);
          if (pm_dir_.empty()) p.lines = {"Not found yet:", "PLAY finds your game"};
          else p.lines = status_lines(pm_ready, pm_dir_);
          fix_keep(p);
          if (!entries_logged_)
            std::printf("mw3: launcher: entry PIRATE'S MOON: %s\n",
                        (pm_dir_.empty() ? "Not found yet: click to find your game" : pm_ready + pm_dir_).c_str());
          update_line(p, i);
          p.id = kPm, p.name = button(i), p.upd = i;
          own_files(p, i);
        }
      }
      if (!entries_logged_) std::printf("mw3: launcher: footer %s\n", package_words().c_str());
      entries_logged_ = true;  // once a run: the lines as first shown
      // MechWarrior 1 Remake: it needs MW3 and Pirate's Moon first (2026-11-16), and the 1989 game's folder.
      const std::string needs = mw1_remake_ ? mw1_needs() : std::string();
      if (const int i = kMw1At; i >= 0) {
        Panel& p = pn[i];
        if (!mw1_remake_) {
          install(p, i, button(i));
          if (!p.soon) p.lines.push_back("Needs MW3 and Pirate's Moon to play"), fix_keep(p);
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
          } else if (!games_[i].known) {  // never "update" for a status unknown (mech1-remake-re #2)
            p.lines.push_back(checking(i) ? "Checking the Remake..." : "It did not answer: PLAY asks again");
          } else {
            p.lines.push_back("Update it to find the 1989 game");  // an older Remake: the finder was the launcher's (b5)
          }
          fix_keep(p);
          update_line(p, i);
          p.id = kMw1, p.name = button(i), p.on = !work(), p.upd = i;
          // What stops it is the button (2026-11-28, 2.3.0: a grayed PLAY said nothing): GET <GAME>, SET UP <GAME>,
          // GET GAME FILES; the first missing names it, the tooltip lists them all.
          if (const Blocked b = blocked(i); b.id) p.id = b.id, p.label = b.label, p.tip = b.tip;
        }
      }
      for (int i = 0; i < upgrades::update::game_count(); ++i) {  // the kit's games, a fetched catalog's new ones too
        if (!kit_game(i)) continue;
        const char* name = button(i);
        Panel& p = pn[i];
        if (!game_bin(i).empty()) kit(p, i, name);
        else install(p, i, name);
      }
      if (!mw1_logged_ && !checking(kMw1At)) {  // the lines the round entries had, for the log and the checks (once known)
        if (kMw1At < 0) {
        } else if (!mw1_remake_) {
          std::printf("mw3: launcher: entry MECHWARRIOR 1: Not installed\n");
        } else {
          const std::string line = !needs.empty()          ? "Not ready: " + needs
                                   : mw1_game_.empty() && mw1_served() ? "Not found yet: click to find your MechWarrior (1989)"
                                   : mw1_game_.empty() && !games_[kMw1At].known ? "Did not answer: PLAY asks again"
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
        for (int i = 0; i < upgrades::update::game_count(); ++i)
          if (kit_game(i)) std::printf("mw3: launcher: entry %s: %s\n", button(i), words(i).c_str());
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
      for (const int i : shown_games()) rows.push_back({i, &upgrades::update::catalog_game(upgrades::update::game_at(i))});
      // The covers (2.5.0, BT-102, docs/launcher.md, The covers): every game a cover, the featured one first; the picked
      // game (a cover pressed, else the catalog's featured one, else the first) in the banner above them with its
      // button, its UPDATE and its gear. The other games' buttons wait until they are picked.
      const std::string featured = featured_game();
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
      const std::string featured_tag = featured_new(featured) ? "NEW RELEASE" : "FEATURED";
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
        const bool pulling = original_auto_ && work() && work()->kind == core::Job::kOriginal && work()->game == gi;
        const bool split = !pulling && p.upd >= 0 && can_update(p.upd), run = running(gi);
        // Under the name (BT-110): its description; `lines` only while its game files come (then in their place).
        // Its version, status and where it is are on the game's page.
        panels_.push_back(std::move(c));
        const bool waits = wait_.press() && wait_.game() == gi;  // PLAY pressed, its game asked: pressed again when it answers
        const std::string label = pulling ? "CANCEL" : run ? "RUNNING" : waits ? "CHECKING..." : p.label;
        if (!pulling && !waits)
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
          const bool fix = !run && p.id >= kFixGet && p.id < kFixEnd;
          Button& b = add(p.id, "banner", fix ? std::string("SET UP") : label, "", p.on && !run);
          b.kind = split ? "amber split" : "amber", b.name = p.name, b.tip = p.tip;
        }
        if (split) {
          Button& b = add(kGameUpdate + p.upd, "banner", "UPDATE TO " + upgrades::update::game_version(checks_[p.upd].release.tag), "",
                          !work() && !installs_.waits(p.upd));
          b.kind = "seg", b.name = p.name + " UPDATE";
        }
        // Its gear (2026-11-24): the game's page (where it is, link an install, uninstall), right of the button.
        // Not while its repo is still being asked about a game not here (it may turn out COMING SOON).
        if (!p.soon && (!game_bin(gi).empty() || checks_[gi].kind != GC::kAsking)) {
          Button& b = add(kGear + gi, "banner", "", "", !work());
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
      const UpdatesButton ub = updates_button(rechecking_, update_count(), work() != nullptr || upd_box_ != kNoBox);
      add(kUpdates, "row", ub.label, "", ub.on).kind = ub.kind;  // logged and focused by its label
      add(kQuit, "row", "QUIT").kind = "flat";
      if (upd_box_ != kNoBox) {  // over the games, which wait
        for (Button& b : buttons_) b.enabled = false;
        if (upd_box_ == kAskBox) {  // a row each, ticked or not (a running game's can't be); then UPDATE ALL and CANCEL
          bool any = false;
          for (size_t k = 0; k < upd_rows_.size(); ++k) {
            const UpdateRow& r = upd_rows_[k];
            Button& b = add(kUpdateTick + static_cast<int>(k), "ticks", r.name, r.from.empty() ? r.to : r.from + " \xe2\x86\x92 " + r.to, r.can_tick());
            b.kind = r.ticked ? "tick ticked" : "tick", b.name = (r.ticked ? "[x] " : "[ ] ") + r.name, b.right = update_words(r);
            any = any || (r.ticked && r.can_tick());
          }
          add(kUpdateAll, "box", "UPDATE ALL", "", any).kind = "amber";
          first_focus = any ? static_cast<int>(buttons_.size()) - 1 : -1;
          add(kUpdateCancel, "box", "CANCEL").kind = "flat";
        } else if (upd_box_ == kRunBox) {
          add(kUpdateCancel, "box", "CANCEL").kind = "flat", first_focus = static_cast<int>(buttons_.size()) - 1;
        } else {
          bool waits = false;  // the launcher, after a failure: UPDATE LAUNCHER (it restarts) or CLOSE
          for (const UpdateRow& r : upd_rows_) waits = waits || (r.game < 0 && row_is(r, core::Group::kWaiting));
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
      if (const int g = setup_game(); g >= 0 && games_[g].known && games_[g].status.state == rekit::Status::kMissing && can_fetch_original(g)) {
        const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(g));
        const upgrades::update::CatalogGame::Original& o = e.original.empty() ? e.compact.front() : e.original.front();
        add(kGetOriginal, "find", original_failed_[g].empty() ? "DOWNLOAD THE GAME FILES" : "RETRY THE DOWNLOAD",
            (o.note.empty() ? std::string("The original game files") : o.note) + " \xc2\xb7 " + job::mb(static_cast<uint64_t>(o.size)));
      }
      if (kit_files() >= 0 && kit_set_up(kit_files())) {
        add(kPickFile, "find", "PICK A FILE", finder_.words().find_sub);
        if (finder_.words().folders) add(kPickFolder, "pick", "PICK A FOLDER");
      } else {
        add(kFind, "find", "FIND THE GAME",
            kit_files() >= 0 ? finder_.words().find_sub : kFindSub);
        if (kit_files() < 0 && from_files_ && (files_pm_ || !o_.write_dir_fixed)) {
          add(kPickFile, "pick", "PICK A FILE");
          add(kPickFolder, "pick", "PICK A FOLDER");
          add(kData, "pick", "MY DATA FOLDER");
        } else {
          add(kPickFile, "pick", "PICK A FILE");
          if (kit_files() < 0 || finder_.words().folders) add(kPickFolder, "pick", "PICK A FOLDER");
        }
      }
      if (kit_files() >= 0) {
      } else if (files_pm_ ? !pm_dir_.empty() && (pm_lacks_music_ || pm_lacks_sounds_)
                    : install_.ok && (lacks_music_ || lacks_movies_))  // what the install in use lacks, from the disc
        add(kAddDisc, "disc", "ADD FROM MY DISC", kAddDiscSub);
      add(kBack, "foot", "BACK");
      break;
    }
    case kCopies: {  // GAME FILES' list (2026-11-24): a row a copy, the one in use first, then PICK A FILE and BACK
      const int n = std::min<int>(static_cast<int>(finder_.copies().size()), kCopyRows);
      for (int i = 0; i < n; ++i) {
        const Copy& c = finder_.copies()[i];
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
      removal_[i] = games_[i].linked.empty() ? sdlfe::games::Removal() : sdlfe::games::removal_of(games_[i].linked, upgrades::update::game_at(i));
      rows_.clear(), files_.clear();
      if (page_confirm_) {
        const std::string own = own_files(i);
        own_rest_ = own.empty() ? rekit::InstallFiles() : rekit::install_files(own, sdlfe::games::kInstallMark);
        add_choices(core::question_of(uninstall_asked(100)));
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
      auto button = [&](int id, const char* label, const char* name = "", bool on = true) {  // none under a running game
        Button& b = add(id, ("r" + std::to_string(rows_.size() - 1)).c_str(), label, "", on && !work() && !running(i));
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
        const std::string waiting = update ? " Update " + upgrades::update::game_version(c.release.tag) + " is ready."
                                    : no_downloads(i) ? std::string(". No updates: it is no longer in the games list.") : std::string(", up to date.");
        if (games_[i].source == kBeside) {
          state = sentence(ver(REKIT_LAUNCHER_VERSION) + "part of this package."), at = fs::path(folder_of(game_bin(i))).parent_path().string();
        } else if (games_[i].source == kOwnCopy) {
          const std::string v = ver(games_[i].own.tag);
          state = (v.empty() ? std::string("Installed") : v.substr(0, v.size() - 2)) + (update ? "." + waiting : waiting);
          if (!games_[i].linked.empty()) state += " Another copy is linked too.";
          at = "Linked: " + fs::path(folder_of(game_bin(i))).parent_path().make_preferred().string();
        } else if (games_[i].source == kLinked) {
          const std::string v = ver(games_[i].linked_tag);
          state = (v.empty() ? std::string("Linked") : v.substr(0, v.size() - 2) + ", linked") + "." +
                  (removal_[i].why.empty() ? std::string() : " " + sentence(removal_[i].why) + ".");
          at = "Linked: " + folder_of(games_[i].linked);
        } else {
          state = c.kind == GC::kNewer ? "Not installed. Version " + upgrades::update::game_version(c.release.tag) + " is on GitHub."
                                       : no_downloads(i)        ? std::string("Not installed. It is no longer in the games list.")
                                       : coming(i)              ? std::string("Not installed. Coming soon.")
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
        if (games_[i].source != kBeside) add(kGameLocate, "r0", "LOCATE", "", !work() && !running(i)).kind = "flat", buttons_.back().name = "LOCATE THE REBUILD";
        if (games_[i].source == kOwnCopy) button(kGameUninstall, "UNINSTALL");
        else if (games_[i].source == kLinked) button(kGameUnlink, "UNLINK");
        else if (games_[i].source != kBeside)
          button(kGameInstall + i, "DOWNLOAD", "", c.kind == GC::kNewer && !need_missing), buttons_.back().kind = "amber";  // its needs' files first
      }
      // Its GAME FILES rows' buttons, under it: its own row's LOCATE named GAME FILES, a needed game's "<ITS FILES'
      // NAME> FILES", each DOWNLOAD that name and " DOWNLOAD".
      for (size_t k = 0; k < files_.size(); ++k)
        for (const UiLine& l : files_[k].lines) {
          const std::string name = k ? files_[k].title + " FILES" : std::string("GAME FILES");
          Button& b = add(std::atoi(l.kind.c_str()), files_[k].buttons.c_str(), l.text, "", l.keep && !work() && !running(i));
          b.kind = l.text == "DOWNLOAD" ? "flat want" : "flat", b.name = l.text == "DOWNLOAD" ? name + " DOWNLOAD" : name;
        }
      if (cfg_offered(i)) {  // greyed while the game runs: the game writes its settings when it closes
        Button& b = add(kGameConfigure, "foot", "CONFIGURE", "", !running(i) && !work());
        if (running(i)) b.tip = "Close the game first", std::printf("mw3: launcher: configure: CONFIGURE greyed: the game is running\n");
      }
      if (ctl_offered(i)) add(kGameControls, "foot", "CONTROLLERS");
      add(kBack, "foot", "BACK");
      break;
    }
    case kControls: {  // a device a plate: SET UP <IT>, what it has; none while the game runs (its exit would write
                       // its file over this one)
      if (controllers_.capture()) {
        add(kCtlCancel, "foot", "CANCEL");
        break;
      }
      const bool run = controllers_.game() >= 0 && running(controllers_.game());
      for (size_t d = 0; d <= controllers_.controllers().size() && d < 20; ++d) {
        std::string name = "KEYBOARD", state = controllers_.settings().has_table(rekit::kKeyboardTable) ? "Set up" : "The game's keys";
        if (d > 0) {
          const core::Controller& c = controllers_.controllers()[d - 1];
          name = caps(c.name);
          state = !c.known ? "Not set up: an unknown controller" : controllers_.settings().has_table(std::string(rekit::kDeviceTable) + "." + c.guid)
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
      if (const std::optional<state::Question> q = confirm_question()) add_choices(*q);
      break;
    case kWorking:
      add(kCancel, "foot", "CANCEL");
      break;
    case kNotes: {
      // Placed after the notes' measured height (notes_layout): the status line and the buttons never land on them.
      const NotesLayout n = notes_layout();
      std::printf("mw3: launcher: notes: %zu at size %d and width %d, the status line at y %d, ADD FROM MY DISC at %d, OK at %d, %s\n", notes_.size(), n.size,
                  n.width, n.status_y, n.add_y, n.ok_y, n.fits ? "above the buttons" : "into the buttons");  // for the checks
      add_choices(core::question_of(core::BeforePlay{notes_, n.add_y >= 0 ? kAddDiscSub : ""}));
      break;
    }
  }
  if (quit_box_) {  // over any screen, which waits
    for (Button& b : buttons_) b.enabled = false;
    quit_by_itself_ = goes_on_by_itself(), asked_focus = -1;
    add_choices(core::question_of(core::Quit{quit_words(), quit_by_itself_}));
  } else if (quit_from_ >= 0) {
    for (size_t b = 0; b < buttons_.size() && asked_focus < 0; ++b)
      if (buttons_[b].id == quit_from_ && buttons_[b].enabled) asked_focus = static_cast<int>(b);
    quit_from_ = -1;
  }
  {  // the screen and its plates (the checks follow them)
    static const char* const kNames[] = {"main", "find", "confirm", "work", "notes", "data", "copies", "game", "controls"};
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
      if (screen_ == kGamePage && b.id >= kGameInstall && b.id < kGameInstall + kEach && b.log_name() == "DOWNLOAD") std::printf("mw3: launcher: game files: DOWNLOAD %s\n", b.enabled ? "lit" : "dim");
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

// What the screens show now (assets/launcher/ui/launcher.rml places it).
UiModel Launcher::model() {
  static const char* const kNames[] = {"main", "find", "confirm", "work", "notes", "data", "copies", "game", "controls"};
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
  if (screen_ == kMain && original_auto_ && work() && original_panel_ >= 0 && original_panel_ < static_cast<int>(m.panels.size()) &&
      !m.panels[original_panel_].lines.empty())
    m.panels[original_panel_].lines[0].text = body_.fit(original_line(), 12, kAboutWidth);
  if (screen_ == kMain && original_panel_ >= 0 && original_panel_ == sel_panel_ && original_panel_ < static_cast<int>(m.panels.size()))
    m.banner = m.panels[original_panel_];
  // Every screen is headed BATTLETECH, the game a screen is for named under it (2026-11-24: "launcher yes, game no").
  const int game = header_game();
  m.heading = sdlfe::family::get().title, m.head = screen_ == kMain ? "main" : "launcher";
  if (game >= 0) {
    m.game = header_name(game), m.heading_kind = "with";
    // Its cover in the emblem's place (2.5.0, BT-105); a catalog without covers keeps the emblem.
    const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(game));
    if (!e.cover.empty()) m.badge = e.cover + "?66";
  }
  switch (screen_) {
    case kMain:
      m.package = package_words();  // the package's own version (the games' are on their panels)
      if (settings_open_) m.drop = "settings";
      if (upd_box_ == kAskBox) {
        m.variant = "updates", m.title = "UPDATE ALL?", m.text = "Untick any you want to leave for now.";
        if (std::any_of(upd_rows_.begin(), upd_rows_.end(), [](const UpdateRow& r) { return r.alone; }))  // BT-223
          m.text += " Windows asks before it updates a game installed for all users, so that one waits for its own UPDATE button.";
      } else if (upd_box_ != kNoBox) {  // each at work or done, in columns (2026-11-29: flush left), and the press's one bar
        m.variant = upd_box_ == kRunBox ? "updating" : "updated", m.title = upd_box_ == kRunBox ? "UPDATING" : "UPDATES";
        bool waits = false, failed = false;
        for (const UpdateRow& r : upd_rows_) {
          m.items.push_back({r.name, r.from.empty() ? r.to : r.from + " \xe2\x86\x92 " + r.to, update_words(r), update_kind(r)});
          waits = waits || (r.game < 0 && row_is(r, core::Group::kWaiting)), failed = failed || row_is(r, core::Group::kFailed);
        }
        if (upd_box_ == kEndBox && waits && failed) m.text = "One didn't update, so the launcher waits for you: it restarts.";
        if (job_) m.fraction = static_cast<float>(std::clamp(job_->view(static_cast<double>(SDL_GetTicks()) / 1000.0).fraction, 0.0, 1.0));
      }
      break;
    case kSetupScreen:
      m.words = kit_files() >= 0 ? finder_.words().find_words : std::string(files_pm_ ? kFindWordsPm : kFindWords);
      if (!status_.empty()) break;
      m.status_kind = "use";
      if (kit_files() >= 0) {
        if (kit_set_up(kit_files())) {
          const rekit::Status& said = games_[kit_files()].status;
          const std::string head = "In use: " + (said.data.empty() ? std::string() : said.data + ", "), all = head + said.where;
          m.status = rekit::name_kept(all, text_.fit(all, 13, 480), 480, [&](const std::string& s) { return text_.width(s, 13); }, head.size() + 3);
        }
      } else if (files_pm_ ? !pm_dir_.empty() : install_.ok) {  // GAME FILES: the one in use, and what it lacks
        m.status = text_.fit(files_pm_ ? pm_in_use() : in_use(), 13, 480);
      }
      break;
    case kGamePage: {
      const int i = page_game_;
      if (i < 0) break;
      if (page_confirm_) {
        const core::Uninstall u = uninstall_asked(0);
        m.variant = "ask", m.title = core::question_of(u).title;
        for (const core::PathLine& l : core::lines_of(u))
          m.lines.push_back({l.words + (l.path.empty() ? l.path : text_.fit(l.path, 13, m.lines.empty() || u.listed ? 400 : 200, 3)), m.lines.empty() ? "" : "dim"});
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
    case kConfirm: {
      const std::optional<state::Question> q = confirm_question();
      if (!q) break;
      m.title = q->title, m.variant = ask_look(q->id);
      if (q->id != "where") m.status.clear();
      for (const std::string& l : q->lines) m.words += (m.words.empty() ? "" : q->id == "where" ? " " : "\n\n") + l;
      if (q->folder) m.path = (q->id == "use_files" ? "Into " : "") + text_.fit(*q->folder, 14, 440, 3);  // on a line of its own
      break;
    }
    case kControls: {
      const std::string game = controllers_.game() >= 0 ? upgrades::update::catalog_game(upgrades::update::game_at(controllers_.game())).name : std::string();
      m.title = "CONTROLLERS";
      if (!controllers_.capture()) {
        m.words = "Set up a controller or the keyboard for " + game + ": press each button it asks for. Hold a button to skip one "
                  "that can be skipped. In the game, the controller's hotkey and its top button open the menu; the hotkey and "
                  "Start held a second quit.";
        if (controllers_.controllers().empty()) m.path = "No controller is connected.";
        break;
      }
      const rekit::Capture& c = *controllers_.capture();
      const int dev = controllers_.device();
      const std::string who = dev == 0 ? std::string("THE KEYBOARD") : caps(controllers_.controllers()[static_cast<size_t>(dev - 1)].name);
      m.words = "Setting up " + who + (controllers_.layout() ? ": its layout first, then the game's buttons." : ".");
      if (!c.done()) {
        const rekit::CaptureStep& s = c.steps()[c.at()];
        m.path = (s.stick ? "MOVE THE STICK FOR " : "PRESS ") + s.label;
        m.words += " Step " + std::to_string(c.at() + 1) + " of " + std::to_string(c.steps().size()) + "." +
                   (s.skippable ? dev == 0 ? " Hold any key to skip this one." : " Hold any button to skip this one." : "");
        const double held = c.hold(SDL_GetTicks());
        if (held > 0) m.path += "  " + std::string(static_cast<size_t>(held * 10), '|');
      }
      m.words += " " + ctl_stop_words();
      if (!controllers_.said().empty()) status_ = controllers_.said(), status_good_ = !controllers_.said_bad();
      m.status = status_, m.status_kind = status_good_ ? "good" : "bad";
      break;
    }
    case kDataScreen:
      m.words = "Your settings, pilots, saved games and converted movies are in:";
      m.path = text_.fit(files_wd(), 14, 480);
      break;
    case kWorking: {
      own::Progress p;
      if (work()) {
        p = work()->progress(), m.title = work()->title;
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
    case kSetupScreen:  // the box (3 lines, growing to 6 where no disc button is in the way: make_room, launcher_ui.cpp), the slot under it (2)
      m.words = cut(m.words, 13, 480, m.buttons.count("disc") ? 3 : 6, "find words"), m.status = cut(m.status, 13, 480, 2, "find");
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
    const state::Question q = core::question_of(core::Quit{quit_words(), quit_by_itself_});
    m.quit = q.title, m.quit_text = q.lines.front();
    double at = 0;
    if (work()) at = work()->progress().fraction;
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
  save_state();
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
void Launcher::open_picker() {
  check_shot("LAUNCHER_PICKER_SHOT");
  ask_pending_ = false, ask_at_ = SDL_GetTicksNS();
  std::printf("mw3: launcher: the %s picker asked for\n", ask_is_folder_ ? "folder" : "file");
  if (!check_picker()) {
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
  } else if (action == 3 && wait_.on()) {  // out of the PLAY that waits, not out of the launcher
    end_wait(0), layout();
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
    const auto ab = rekit::sdl::pad_press(e.gbutton.which, b);  // by the letter printed (BT-198)
    back = ab == rekit::sdl::PadPress::kBack || b == SDL_GAMEPAD_BUTTON_BACK, press = ab == rekit::sdl::PadPress::kAccept || b == SDL_GAMEPAD_BUTTON_START;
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

void Launcher::ctl_find_pads() {
  int n = 0;
  SDL_JoystickID* ids = SDL_GetJoysticks(&n);
  std::vector<CtlPad> pads;
  std::vector<core::Controller> named;
  std::string said;
  for (int k = 0; ids && k < n; ++k) {
    if (vpad_ && !SDL_IsJoystickVirtual(ids[k])) continue;  // a check (LAUNCHER_VPAD) sees its own pad only
    CtlPad c;
    c.id = ids[k];
    const char* name = SDL_GetJoystickNameForID(ids[k]);
    if (SDL_IsGamepad(ids[k])) {
      c.gp = SDL_GetGamepadFromID(ids[k]);
      if (!c.gp) c.gp = SDL_OpenGamepad(ids[k]);  // closed with the subsystem
    }
    c.js = c.gp ? SDL_GetGamepadJoystick(c.gp) : SDL_GetJoystickFromID(ids[k]);
    if (!c.js) c.js = SDL_OpenJoystick(ids[k]);
    pads.push_back(c), named.push_back({rekit::sdl::joystick_guid(ids[k]), name && *name ? name : "Controller", c.gp != nullptr});
    said += (said.empty() ? "" : ", ") + named.back().name + (c.gp ? "" : " (unknown)");
  }
  SDL_free(ids);
  ctl_pads_ = std::move(pads), controllers_.set_controllers(std::move(named));
  std::printf("mw3: launcher: controls: controllers: %s\n", said.empty() ? "none" : said.c_str());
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
  const int dev = controllers_.device();
  if (dev < 0) return false;
  const uint64_t now = SDL_GetTicks();
  const auto in = [&](rekit::Input::Device d, const std::string& name, bool down) { controllers_.input({d, name}, down, now); };
  const bool key = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP;
  if (dev == 0) {
    if (key && !(e.type == SDL_EVENT_KEY_DOWN && e.key.repeat)) in(rekit::Input::kKeyboard, SDL_GetKeyName(e.key.key), e.type == SDL_EVENT_KEY_DOWN);
    else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (rekit::sdl::pad_press(e.gbutton.which, e.gbutton.button) == rekit::sdl::PadPress::kBack || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK))
      controllers_.cancel("a controller's B");
    return key || (e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type < SDL_EVENT_FINGER_DOWN);
  }
  if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && !e.key.repeat) return controllers_.cancel("Esc"), true;
  const CtlPad c = ctl_pads_[static_cast<size_t>(dev - 1)];
  ctl_rd_.pad(e, c.id, c.gp, controllers_.layout(), in);
  return key || (e.type >= SDL_EVENT_JOYSTICK_AXIS_MOTION && e.type < SDL_EVENT_FINGER_DOWN);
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

// The least a vsynced frame takes: the display's refresh, a tenth under so that vsync does the pacing; 60 Hz unknown.
Uint64 Launcher::display_frame() const {
  const SDL_DisplayMode* m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win_));
  const float hz = m && m->refresh_rate >= 24.0f ? std::min(m->refresh_rate, 500.0f) : 60.0f;
  return static_cast<Uint64>(0.9e9 / hz);
}

// A button pressed: what only these screens have, else the launcher's own (App::activate).
void Launcher::activate(int id) {
  if (wait_.on() && id == wait_.press()) return;
  end_wait(id);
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
  if (id >= kSettingsRow && id < kSettingsRow + static_cast<int>(settings_list::rows().size()) && settings_open_) {  // a switch (BT-152)
    std::vector<std::string> lines;
    const settings_list::Row r = settings_list::rows()[static_cast<size_t>(id - kSettingsRow)];
    const bool saved = settings_list::flip(static_cast<size_t>(id - kSettingsRow), o_.write_dir, &lines);
    std::printf("mw3: launcher: setting %s: %s%s\n", r.name, settings::on(r.id) ? "on" : "off", saved ? ", saved" : ", not saved");
    for (const std::string& l : lines) std::printf("mw3: launcher: settings: %s\n", l.c_str());
    settings_focus_ = id;
    return layout();
  }
  if (id >= kUpdateTick && id < kUpdateTick + static_cast<int>(upd_rows_.size()) && upd_box_ == kAskBox) {  // a row ticked or not
    UpdateRow& r = upd_rows_[id - kUpdateTick];
    if (!r.can_tick()) return;
    r.ticked = !r.ticked, upd_focus_ = id;
    std::printf("mw3: launcher: update all: %s %s\n", r.name.c_str(), r.ticked ? "ticked" : "unticked");
    return layout();
  }
  if (id == kSettings) {  // the gear (BT-152): its panel dropped down, or put away (a click outside, Escape, B)
    if (upd_box_ != kNoBox) return;
    settings_open_ = !settings_open_;
    std::printf("mw3: launcher: settings %s\n", settings_open_ ? "open" : "closed");
    if (!settings_open_) settings_focus_ = kSettings;
    return layout();
  }
  const bool asks_uninstall = screen_ == kGamePage && id == kGameUninstall;
  App::activate(id);
  if (asks_uninstall)
    for (const Button& b : buttons_)
      if (b.id == kUninstallAll && !own_rest_.others.empty()) std::printf("mw3: launcher: its game files: %s\n", b.sub.c_str());
}

// Keys or a pad (BT-164, lead review): the focus on the page's main button, the rebuild's DOWNLOAD when it is lit,
// else the open tab; so A at once does the obvious thing. The mouse: none, as before.
void Launcher::open_game_page(int i) {
  const bool keys = focus_ >= 0;  // the last input a key or a pad (the mouse clears the focus)
  App::open_game_page(i);
  if (!keys) return;
  for (size_t b = 0; b < buttons_.size(); ++b)
    if (buttons_[b].kind == "flat tab current" && focus_ < 0) focus_ = static_cast<int>(b);
  for (size_t b = 0; b < buttons_.size(); ++b)
    if (buttons_[b].id == kGameInstall + i && buttons_[b].enabled) focus_ = static_cast<int>(b);
  if (focus_ >= 0) std::printf("mw3: launcher: focus %s\n", buttons_[focus_].log_name().c_str());
}

void Launcher::quit_asked() {
  if (o_.hidden || !win_) return;
  if (SDL_GetWindowFlags(win_) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(win_);  // Quit from the Dock or the taskbar: the question seen
  SDL_RaiseWindow(win_);
}

void Launcher::pick_file(int what, Picks kind) {
  switch (kind) {
    case Picks::kAny: return ask_file(what, nullptr, 0);
    case Picks::kGameFiles: return ask_file(what, kGameFiles, kGameFilesCount);
    case Picks::kDownload: return ask_file(what, kPackageFiles, 1);
    case Picks::kDisc: return ask_file(what, kDiscFiles, kDiscFilesCount);
  }
}

void Launcher::controls_opened(const rekit::Toml& settings) {
  rekit::sdl::add_gamepad_mappings(settings, [](const std::string& l) { std::printf("mw3: launcher: %s\n", l.c_str()); });
  ctl_find_pads();
  const bool keys = focus_ >= 0;
  status_.clear(), screen_ = kControls;
  layout();
  for (const char* group : {"plates", "foot"})  // keys or a pad: the first device's SET UP (all greyed: BACK)
    for (size_t b = 0; keys && b < buttons_.size() && focus_ < 0; ++b)
      if (buttons_[b].group == group && buttons_[b].enabled) focus_ = static_cast<int>(b);
}

void Launcher::controls_starts(int device) {
  status_.clear(), pad_dir_ = -1;
  ctl_rd_.reset();
  if (device) ctl_rd_.rest_from(ctl_pads_[static_cast<size_t>(device - 1)].js);
  ctl_layout(kCtlCancel);
}

core::ControllersEvents::Learnt Launcher::controls_learn(size_t n, const std::string& mapping) {
  using E = core::ControllersEvents;
  if (SDL_AddGamepadMapping(mapping.c_str()) < 0) return E::kRefused;
  CtlPad& c = ctl_pads_[n];
  if (SDL_IsGamepad(c.id)) c.gp = SDL_OpenGamepad(c.id), c.js = c.gp ? SDL_GetGamepadJoystick(c.gp) : c.js;
  return c.gp ? E::kKnown : E::kStillUnknown;
}

LauncherChoice Launcher::run() {
  const bool shot = !o_.shot.empty();
  // Where the start's time goes ("pretty slow"), in the log.
  const Uint64 t0 = SDL_GetTicksNS();
  auto ms = [](Uint64 a, Uint64 b) { return static_cast<double>(b - a) / 1e6; };
  begin();
  const std::string dir = assets_dir();
  const Uint64 t_art = SDL_GetTicksNS();
  const std::string font = font_path(dir);
  std::printf("mw3: launcher: font %s\n", font.empty() ? "none found: its text will be blank" : font.c_str());
  const std::string body_font = body_font_path(dir);
  std::printf("mw3: launcher: small lines' font %s\n", body_font.empty() ? "none found" : body_font.c_str());
  if (!ui_.init(dir, font, body_font)) std::fprintf(stderr, "mw3: launcher: its screens cannot be set up (RmlUi)\n");
  ui_.art_from(sdlfe::catalog::cache_dir(o_.write_dir));  // a fetched catalog's badges the package does not carry
  const Uint64 t_font = SDL_GetTicksNS();
  look(shot || o_.play_mw1 || o_.play_pm || o_.play || quit_after_ > 0);  // checks, shots: every status known
  const bool vulkan_said = vulkan_ != Vulkan::kOk;
  std::printf("mw3: launcher: art %.0f ms, font %.0f ms, the statuses and the install search %.0f ms\n", ms(t0, t_art),
              ms(t_art, t_font), ms(t_font, looked_ns_));
  const bool first_start = first_notes();
  if (shot) {
    const std::string shot_game = upgrades::update::game_info(upgrades::update::game_at(0)).name;  // whose the made-up ones are
    if (vulkan_said && (o_.screen.empty() || o_.screen == "main")) show_vulkan(kMw3Name);  // as the start below shows it
    if (o_.screen == "setup" || o_.screen == "pick" || o_.screen == "files") {
      if (kMw3At < 0) open_kit_files(0, false);  // no older path: its first game's find screen
      else screen_ = kSetupScreen, from_files_ = o_.screen == "files";
    }
    if (o_.screen == "pick" && kMw3At >= 0) status_ = "Not found on this computer or in a disc drive. Pick it: a disc image, a download, or Mech3.exe.";
    if (o_.screen == "notes" || o_.screen == "disc") screen_ = kNotes;
    // Pirate's Moon's notes as its start shows them (start_pm), and with ADD FROM MY DISC's answer.
    if (o_.screen == "pmnotes" || o_.screen == "pmdisc") {
      files_pm_ = true;
      notes_ = pm_notes(nullptr);
      for (const std::string& n : notes_) std::printf("mw3: launcher: note: %s\n", n.c_str());
      screen_ = kNotes;
    }
    if (o_.screen == "pmdisc") status_ = "No disc in a drive. Pick its image (.cue .iso), a download (.zip) or any file of the disc.";
    if (o_.screen == "data" && kMw3At >= 0) screen_ = kDataScreen;
    if (o_.screen == "found") {  // a find offered: its plate (click: other files), INSTALL, BACK
      core::UseFiles f{shot_game, kOtherFiles, "An installed copy of " + shot_game + " version 1.2.", ""};
      files_into_changed(&f), ask(std::move(f));
    }
    if (o_.screen == "found") check_files_to();  // CHANGE FOLDER's pick, shown
    if (o_.screen == "place" || o_.screen.rfind("place:", 0) == 0) {  // a card's first INSTALL asking where ("place:<key>":
      int g = 0;                                                         // that game's, BT-117; MW3_LAUNCHER_INSTALL_TO: a pick shown)
      for (int i = 0; i < upgrades::update::game_count(); ++i)
        if (o_.screen.size() > 6 && o_.screen.substr(6) == upgrades::update::game_info(upgrades::update::game_at(i)).key) g = i;
      if (checks_[g].release.tag.empty()) checks_[g].release.tag = upgrades::update::catalog_game(upgrades::update::game_at(g)).tag_prefix + "1.3.1";
      ask(where_for(core::Where::kGame, g, games_[g].place));
      check_install_to();
    }
    if (o_.screen == "nomusic") {
      files_pm_ = true, ask(core::NoMusic{"That disc image has no CD audio tracks, so there is no music in it."});
    }
    if (o_.screen == "settings") settings_open_ = true;  // the top bar's gear's panel (BT-152)
    if (o_.screen == "updatebox") upd_open_after_check_ = true, recheck();  // CHECK FOR UPDATES, then UPDATE ALL (N) pressed (MW3_UPDATE_API)
    if (o_.screen == "disc") status_ = "No disc in a drive. Pick its image (.cue .iso), a download (.zip) or any file of the disc.";
    if (o_.screen.rfind("game:", 0) == 0)  // a game's page (its gear): "game:" and its key
      for (int i = 0; i < upgrades::update::game_count(); ++i)
        if (o_.screen.substr(5) == upgrades::update::game_info(upgrades::update::game_at(i)).key) open_game_page(i);
    if (upgrades::update::Game g; o_.screen == "chifiles" && upgrades::update::game_of_key("chi", &g)) open_kit_files(static_cast<int>(g), false);  // a kit game's find screen (MW3_CHI_BIN)
    if (kMw3At >= 0 && (o_.screen == "copies" || o_.screen == "pmcopies"))  // GAME FILES' list, MW3's or Pirate's Moon's
      files_pm_ = o_.screen == "pmcopies", from_files_ = true, finder_.set_game(own_files_game()), told(finder_.list()), finder_.wait(), screen_ = kCopies;
    for (int i = 0; i < upgrades::update::game_count(); ++i)  // a game's page (its gear): game:<key>, game:<key>:uninstall
      if (const std::string k = std::string("game:") + upgrades::update::game_info(upgrades::update::game_at(i)).key;
          o_.screen == k || o_.screen == k + ":uninstall" || o_.screen == k + ":notes") {
        if (screen_ != kGamePage || page_game_ != i) open_game_page(i);  // once (the loop above opens game:<key>): WHAT'S NEW lands once
        page_confirm_ = o_.screen == k + ":uninstall", page_notes_ = page_notes_ || o_.screen == k + ":notes";
      }
    if (o_.screen == "work") {
      screen_ = kWorking;
      core::Job& job = jobs_.begin(core::Job::kOther);
      job.title = "INSTALLING " + caps(shot_game);
      job.show({"Copying the movies", 0.62, "VIDEO\\C1M3.AVI"});
    }
    if (o_.screen == "needs" && kMw1At >= 0) {  // INSTALL's ask for what a game needs (MechWarrior 1 Remake's: both others)
      core::Needs n;
      n.game = kMw1At, n.name = upgrades::update::catalog_game(upgrades::update::game_at(kMw1At)).name;
      n.words = "MechWarrior 1 Remake needs MechWarrior 3 and Pirate's Moon. Install all three? Up to 1.4 GB.";
      ask(std::move(n));
    }
    // Checks of the messages' room: MW3_LAUNCHER_SHOT_STATUS the screen's message, _WORDS its words (an ask's question)
    if (const char* t = sdlfe::family::sdl_env("LAUNCHER_SHOT_STATUS")) status_ = t, status_good_ = false;
    if (const char* t = sdlfe::family::sdl_env("LAUNCHER_SHOT_WORDS")) (screen_ == kConfirm ? shot_ask_ : shot_words_) = t;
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
    if (screen_ == kSetupScreen)  // checks (BT-237): the words and the status as drawn, the words' box and what is under it
      std::printf("mw3: launcher: find words: %s\nmw3: launcher: find status: %s\n", ui_.text(".find .box").c_str(), ui_.text(".find .slot").c_str());
    if (screen_ == kSetupScreen)
      for (const char* s : {".find .box", ".find .slot", ".find btn"})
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
    jobs_.drop();
    return {};
  }
  // A game without its files opens the find screen only when it is chosen.
  if (install_.ok && !install_.elsewhere && first_start) screen_ = kNotes, mw3_notes_seen();  // a find elsewhere: after its copy
  if (vulkan_said) show_vulkan(kMw3Name);  // ours: before anything else, so PLAY never reaches the game's box
  layout();
  SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
  if (o_.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
  if (o_.hidden) flags |= SDL_WINDOW_HIDDEN;
  win_ = SDL_CreateWindow(sdlfe::family::get().window_title.c_str(), o_.win_w, o_.win_h, flags);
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
  needs_follow();  // as found: only what moves from now on
  check_start();
  while (!done_) {
    answers();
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
      if (runs_.any_starting() && !quit_box_) continue;  // a game is starting: the launcher waits for its first frame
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
      if (screen_ == kControls && (e.type == SDL_EVENT_JOYSTICK_ADDED || e.type == SDL_EVENT_JOYSTICK_REMOVED) && !controllers_.capture()) {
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
          const auto ab = rekit::sdl::pad_press(e.gbutton.which, b);
          if (ab == rekit::sdl::PadPress::kAccept || b == SDL_GAMEPAD_BUTTON_START) a = kPress;
          else if (ab == rekit::sdl::PadPress::kBack || b == SDL_GAMEPAD_BUTTON_BACK) a = kEscape;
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
    step();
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
    if (screen_ == kControls && !quit_box_) controllers_.tick(SDL_GetTicks());
    ++frames_, draw_ms_ += ms(ta, tb), present_ms_ += ms(tb, tc);
    if (check_frames_over()) done_ = true;
    // No vsync: the rest of a frame at the settings' rate (60 a second), to the nanosecond. With it, never faster than a little over the display:
    // macOS does not hold a present back for a window not on screen (behind a fullscreen game), and at some 950 frames a
    // second its drawables piled up to tens of gigabytes (2026-11-25, docs/launcher.md, Pacing).
    const Uint64 spent = SDL_GetTicksNS() - ta, frame = vsync_ ? display_frame() : static_cast<Uint64>(1e9 / settings::get(settings::kFramesWithoutVsync));
    if (spent < frame) SDL_DelayPrecise(frame - spent);
    // Covered or minimised: a few frames a second, any event at once.
    // A game running and this window not the one in use (2026-11-26: the launcher stays open beside the games): the
    // same, wherever the system does not say a full-screen game covers it.
    if (!o_.hidden && (SDL_GetWindowFlags(win_) & (SDL_WINDOW_OCCLUDED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN) ||
                       (runs_.any() && !(SDL_GetWindowFlags(win_) & SDL_WINDOW_INPUT_FOCUS))))
      SDL_WaitEventTimeout(nullptr, settings::whole(settings::kHiddenWakeMs));
  }
  SDL_ResetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE);  // the window may go on to the game
  check_shot("LAUNCHER_FRAME_SHOT");
  if (frames_) {
    const double secs = ms(t0, SDL_GetTicksNS()) / 1000.0;
    std::printf("mw3: launcher: %d frames, %.1f a second; the draw %.2f ms, the present %.2f ms a frame (%s)\n", frames_,
                frames_ / std::max(secs, 0.001), draw_ms_ / frames_, present_ms_ / frames_, ren_ ? SDL_GetRendererName(ren_) : "-");
    std::printf("mw3: launcher: paced by %s%s\n", vsync_ ? "vsync" : "a timed sleep to ",
                vsync_ ? "" : (std::to_string(settings::whole(settings::kFramesWithoutVsync)) + " a second").c_str());
  }
  leave([this] {
    if (win_) SDL_HideWindow(win_);
  });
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

#include "frontend/sdl/launcher_checks.inl"

}  // namespace

// The games catalog (b7): the cached fetched one in use from the start, before any game is looked up; a newer one
// fetched meanwhile, on a thread, for the next start (a check run fetches first, from a stand-in only).
// Why game `key` is on this computer, for the catalog's kept entries: its record in its folder (the one its INSTALL
// picked, else any in the family's folder, else an older launcher's games folder), or a link to a program still there.
static std::string game_here(const std::string& write_dir, const std::string& games_root, bool check, const std::string& key) {
  std::error_code ec;
  const std::string place = cfg_path(write_dir, "games_" + key);
  for (const std::string& root : {place, games_root})
    if (!root.empty() && sdlfe::games::copy_of(root, key)) return "installed here";
  if (const std::string family = sdlfe::games::family_folder(check); !family.empty())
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
  const std::string games_root = sdlfe::games::root(o.check);
  const catalog::Here here{o.write_dir, REKIT_LAUNCHER_VERSION, assets_dir(),
                           [w = o.write_dir, games_root, check = o.check](const std::string& key) { return game_here(w, games_root, check, key); }};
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
