// App (app.h): PLAY, what is said before it, and a game's end.
#include "app/parts.h"

namespace sdlfe::app {

// MechWarrior 1 Remake (mw1/src/mw1_main.cpp), this window hidden until it exits. One that serves its setup is given
// the games it needs as the kit has it (--with, b5: its MechWarrior (1989) is its own, kept in its mw1.cfg); an older
// one the three installs as before. Both take this start's choices (its status's play: 1) and --no-launcher.
void App::run_mw1_remake() {
  std::vector<std::string> args = {mw1_exe_};
  if (mw1_served()) {
    for (const std::string& a : with_args(kMw1At)) args.push_back(a);
  } else {
    for (const char* a : {"--install", pm_dir_.c_str(), "--mw3-install", install_.dir.c_str(), "--mw1-game", mw1_game_.c_str()}) args.push_back(a);
  }
  args.push_back("--no-launcher");
  args.insert(args.end(), o_.pm_args.begin(), o_.pm_args.end());
  core::RunAsk ask;
  ask.game = kMw1At, ask.name = "MechWarrior 1", ask.args = std::move(args);
  begin_run(std::move(ask));
}

// An older Remake (no served setup) with no MechWarrior (1989) kept: only the launcher's finder gave it one, and that
// went in b5. Its update is the way on: UPDATE when one is known, else said (CHECK FOR UPDATES finds it).
void App::mw1_too_old() {
  using GC = upgrades::update::GameCheck;
  std::printf(REKIT_LOG "launcher: MechWarrior 1 Remake %s cannot be given its MechWarrior (1989): %s\n",
              mw1_program_.empty() ? "(unknown)" : mw1_program_.c_str(), checks_[kMw1At].kind == GC::kNewer ? "its update offered" : "said");
  if (checks_[kMw1At].kind == GC::kNewer && !work()) return install_game(kMw1At);
  status_ = "This MechWarrior 1 Remake is older than the launcher: update it to set up your MechWarrior (1989).";
  status_good_ = false, refusal_ = "too_old";
  changed();
}

// MechWarrior 3 or Pirate's Moon whose program does not serve its setup ("setup": 1), in the launcher alone (b6):
// the launcher no longer finds or copies its game files itself; its update does. UPDATE when one is known, else said.
void App::older_game(int i, int play) {
  if (i < 0) return changed();
  if (!games_[i].known) return not_answered(i, play);  // its status unknown: not older (mech1-remake-re #2)
  using GC = upgrades::update::GameCheck;
  const std::string name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  std::printf(REKIT_LOG "launcher: %s does not set up its game files here: %s\n", name.c_str(),
              checks_[i].kind == GC::kNewer ? "its update offered" : "said");
  if (checks_[i].kind == GC::kNewer && !work()) return install_game(i);
  status_ = "This " + name + " is older than the launcher: update it to set up its game files.";
  status_good_ = false, screen_ = kMain, refusal_ = "too_old";
  changed();
}

bool App::needs_vulkan(int i) const {
  const std::vector<std::string>& needs = games_[i].status.needs;
  return games_[i].known && std::find(needs.begin(), needs.end(), rekit::kNeedsVulkan) != needs.end();
}

// PLAY on a game on the kit's contract: started plain (its own setup screen opens when its game files are missing),
// this window hidden until it exits, as MechWarrior 1's are; its status read again after.
// One that serves its setup has its game files found on the launcher's own screens first.
void App::run_kit(int i, bool set_up) {
  const std::string bin = game_bin(i), name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  if (bin.empty() || work()) return;
  // Its status unknown (2026-11-28: Revenge started while its status could not be read): asked again, PLAY pressed
  // again once it answers; still unread, its setup is offered (kit_unreadable), never a plain start.
  if (games_.held(i)) return void(play_waits(i, kKitPlay + i));
  if (!set_up && !games_[i].known) return not_answered(i, kKitPlay + i);
  if (!set_up && kit_serves(i) && !kit_set_up(i)) {
    if (!by_name_) return open_kit_files(i, true);
    status_ = state::sentence("needs_files", {{"name", name}}), status_good_ = false, refusal_ = "needs_files";
    return changed();
  }
  if (running(i)) return;
  if (needs_vulkan(i) && (vulkan_ = vulkan_check()) != Vulkan::kOk) return show_vulkan(name);
  core::RunAsk ask;
  ask.game = i, ask.name = name, ask.args = {bin};
  // Its output to a file of ours (2026-11-28; until then it shared our log): its last lines said when it exits.
  ask.output = output_file(i, "-output.log");
  begin_run(std::move(ask));
  changed();
}

// A game started; its status is read again when it exits. The launcher stays open beside it (until 2026-11-26 it hid).
bool App::begin_run(core::RunAsk ask) {
  const int i = ask.game;
  const bool play = ask.kind != core::RunAsk::kConfigure;
  ask.key = upgrades::update::game_info(upgrades::update::game_at(i)).key;
  core::LockGot plays = locks_->play(ask.key);  // no other launcher changes it while it runs
  if (plays.refused) {
    const core::Refused no = jobs_.taken(i, plays);
    return status_ = no.words, status_good_ = false, refusal_ = no.code, changed(), false;
  }
  if (!runs_.start(std::move(ask))) return refusal_ = "did_not_start", false;
  plays_[i] = std::move(plays.hold);
  if (!play) return true;
  counts_.play(counts_to(), report_game(i));
  save([this, key = game_key(i)] { played_.mark(o_.write_dir, key, upgrades::update::today_date()); });
  return true;
}

core::Programs App::run_programs() {
  core::Programs p;
  p.start = [this](core::RunAsk& ask, std::string* why) -> core::Programs::Program {
    std::vector<const char*> argv;
    for (const std::string& a : ask.args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_IOStream* io = ask.output.empty() ? nullptr : SDL_IOFromFile(ask.output.c_str(), "wb");
    if (!io) ask.output.clear();  // none opened: ours
    if (io) {
      SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
      SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, io);
      SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    }
    if (ask.kind == core::RunAsk::kSignals) {
      // Its own stdio, none of ours: the game writes mw3.log itself, and our
      // log's pipe in its stdout would hold this program's exit until the game's.
      SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
      SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
      SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
      // The game's box after a crash would page from a mount going away: this
      // program's instead (core::Runs), which stays for an AppImage.
      // FIX (bug), 2026-11-28: unset, not "", when it does not watch: the games test the name alone (getenv non-null), and
      // "" reached them as set, so a game run from its own folder crashed with no box from either program.
      if (ask.in_our_mount) SDL_SetEnvironmentVariable(SDL_GetEnvironment(), sdlfe::family::var("LAUNCHER_WATCHES").c_str(), "1", true);
      else SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), sdlfe::family::var("LAUNCHER_WATCHES").c_str());
    }
    SDL_Process* started = nullptr;
    {
      const sdlfe::ChildEnv own(props, ask.args.front(), say_update(ask.game));
      started = sdlfe::create_process(props);
    }
    if (!started) *why = SDL_GetError();
    SDL_DestroyProperties(props);
    if (io) SDL_CloseIO(io);  // the game holds its own copy
    return started ? core::Programs::Program(started, [](void* x) { SDL_DestroyProcess(static_cast<SDL_Process*>(x)); }) : nullptr;
  };
  p.ended = [](const core::Programs::Program& x, int* code) { return SDL_WaitProcess(static_cast<SDL_Process*>(x.get()), false, code); };
  p.wait = [](const core::Programs::Program& x) {
    int code = 0;
    SDL_WaitProcess(static_cast<SDL_Process*>(x.get()), true, &code);
    return code;
  };
  p.let_to_front = [this](const core::Programs::Program& x) { return let_to_front(static_cast<SDL_Process*>(x.get())); };
  p.now_ms = [] { return static_cast<uint64_t>(SDL_GetTicks()); };
  p.slow_ms = [] { return ready_wait_ms(); };
  p.exit_words = sdlfe::exit_words;
  return p;
}

core::RunEvents App::run_events() {
  core::RunEvents on;
  on.said = [this](const std::string& words, bool good) { status_ = words, status_good_ = good; };
  on.changed = [this] { changed(); };
  on.crashed = [this](const core::RunAsk& a, int code, bool leaving) {
    const std::string log = "\n\nThe log is " + (a.log.empty() ? a.output : a.log) + "\nPlease include it if you report this.";
    const std::string signal = " crashed (signal " + std::to_string(-code) + ")", text = a.name + (leaving ? signal : " crashed") + "." + log;
    // The box only for a player, never a hidden run's (pointer_hands_off.h). Said in the log always once we wait to end.
    const bool box = !o_.hidden && !platform::pointer_hands_off();
    if (leaving) std::printf("%s: %s\n", sdlfe::family::get().program.c_str(), text.c_str());
    else if (box) std::printf(REKIT_LOG "launcher: %s%s\n", a.name.c_str(), signal.c_str());
    if (box) crash_box(a.name, text);
  };
  on.ended = [this](const core::RunEnd& e) { game_ended(e); };
  return on;
}

// A kit game's PLAY whose status could not be read again either: its own setup on the launcher's screens (its files
// found or picked, then played), or why on the status line when it describes none; never started as if ready.
void App::kit_unreadable(int i) {
  const std::string name = asked_name(i), why = games_[i].why;
  std::printf(REKIT_LOG "launcher: games: %s: its status could not be read again (%s): its setup offered, not started\n",
              upgrades::update::game_info(upgrades::update::game_at(i)).key, why.c_str());
  if (!by_name_) open_kit_files(i, true);
  if (screen_ == kSetupScreen) return;
  refusal_ = "no_answer";
  status_ = name + " was not started: its status could not be read (see " + sdlfe::family::get().program + ".log).", status_good_ = false;
  changed();
}

// MW1: what MechWarrior 1 still needs before it can start, in the player's words ("" when nothing).
// Its needs as the launcher sees them, the copies it passes (--with): never the Remake's own missing, which says only
// what its MechWarrior (1989) lacks (b5).
void App::mw1_others(bool* mw3, bool* pm) const {
  *mw3 = install_.ok && !install_.dir.empty();
  *pm = !pm_dir_.empty();
}

std::string App::mw1_needs() const {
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
void App::start_pm() {
  if (play_waits(kPmAt, kPm)) return;
  own::Result r;
  const std::vector<std::string> notes = pm_notes(&r);
  std::printf(REKIT_LOG "launcher: %s\n", r.summary.c_str());
  for (const std::string& w : notes) std::printf(REKIT_LOG "launcher: note: %s\n", w.c_str());
  if (!r.ok) {
    status_ = r.summary, status_good_ = false;
    screen_ = kMain, changed();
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
bool App::notes_once(const std::vector<std::string>& notes, std::string* crc_kept, const char* key) {
  std::string all;
  for (const std::string& n : notes) all += n + "\n";
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08x", own::crc32(0, reinterpret_cast<const uint8_t*>(all.data()), all.size()));
  if (notes.empty() || *crc_kept == crc) return false;
  *crc_kept = crc;
  keep(key, crc);
  notes_ = notes;
  std::printf(REKIT_LOG "launcher: %s's notes shown\n", pm_after_notes_ ? "Pirate's Moon" : "MechWarrior 3");
  play_after_notes_ = true, status_.clear();
  screen_ = kNotes, changed();
  check_notes_ok();
  return true;
}

// MechWarrior 3 checked before PLAY as Pirate's Moon is (start_pm, setup::start_check): its new notes once on
// BEFORE YOU PLAY, whose OK plays. What stops it starting is left to mw3, which says it in its own box as the
// original does ("Cannot read mech3Msg.dll from the game folder."). False: not started now.
bool App::mw3_ready() {
  if (!install_.ok) return true;  // the find screen's own path
  if (status_for(kMw3At, install_.dir)) {  // b2: its status's start check (notes_once of its notes); what stops it, mw3's
    const rekit::Status& s = games_[kMw3At].status;
    const std::vector<std::string> warnings(s.notes.begin(), s.notes.begin() + s.notes_once);
    std::printf(REKIT_LOG "launcher: %s\n", own::start_found_words(install_.dir, false).c_str());
    for (const std::string& w : warnings) std::printf(REKIT_LOG "launcher: note: %s\n", w.c_str());
    files_pm_ = pm_after_notes_ = false;
    return !notes_once(warnings, &o_.cfg_mw3_notes, "mw3_notes");
  }
  return true;  // b6: an older program checks itself at its start
}

// Pirate's Moon's notes before a start: the check's, and no music as
// MechWarrior 3's (launcher_notes); `check` gets the check.
std::vector<std::string> App::pm_notes(own::Result* check) {
  pm_refresh();
  if (status_for(kPmAt, pm_dir_)) {  // its status's notes (b2), the music's folder fitted as below
    const rekit::Status& s = games_[kPmAt].status;
    own::Result r;
    r.ok = s.state == rekit::Status::kReady, r.install_dir = pm_dir_;
    r.summary = r.ok ? own::found_words("", pm_dir_, true) : s.missing.empty() ? std::string() : s.missing.front();
    const std::string dir = (fs::path(pm_media()) / "music").make_preferred().string();
    std::vector<std::string> out;
    for (std::string n : s.notes) {
      if (const size_t at = n.find(dir); at != std::string::npos) n.replace(at, dir.size(), fitted(dir, 14, 440));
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
// on alone).
void App::start_game(bool pm) {
  std::error_code ec;
  const int gi = pm ? kPmAt : kMw3At;
  if (!has(gi) || running(gi)) return;
  core::RunAsk run;
  run.kind = core::RunAsk::kSignals, run.game = gi;
  run.name = pm ? "Pirate's Moon" : "MechWarrior 3";
  run.ready_file = (fs::temp_directory_path(ec) / ("mw3-ready-" + std::to_string(SDL_GetTicksNS()))).string();
  // PM has its own install, settings and saves: nothing of MW3's goes to it.
  std::vector<std::string> args;
  // b6 (decided 2026-11-26): a game that serves its setup finds the copy its status shows on its own (mw3_status_find),
  // so PLAY passes none; an older program is handed the copy, as before.
  const bool served = status_for(gi);
  if (pm) {
    args = {game_bin(gi)};
    if (!served) args.insert(args.end(), {"--install", pm_dir_});
    args.push_back("--no-launcher");
    // Its own folder as this launcher knows it (MW3_PM_WRITE_DIR, a MY DATA FOLDER move, else the usual one or its
    // pointer's): mw3pm left alone fell back to the usual folder, a named one ignored.
    if (const std::string wd = pm_wd(); !wd.empty()) args.push_back("--write-dir"), args.push_back(wd);
    args.insert(args.end(), o_.pm_args.begin(), o_.pm_args.end());
  } else {
    args = {game_bin(gi)};
    if (!served) args.push_back(install_.dir);
    args.insert(args.end(), o_.game_args.begin(), o_.game_args.end());
  }
  args.push_back("--ready-file"), args.push_back(run.ready_file);
  // W15: the other game's data folder and install, where a mod imported for it is added.
  const std::string other_wd = pm ? o_.write_dir : pm_wd(), other_install = pm ? (install_.ok ? install_.dir : "") : pm_dir_;
  if (!other_wd.empty() && !other_install.empty())
    args.insert(args.end(), {"--other-write-dir", other_wd, "--other-install", other_install});
  if (!pm && !served) save([dir = o_.write_dir, at = install_.dir] { own::save_install(dir, at); });
  run.log = ((fs::path(pm ? pm_wd() : o_.write_dir)) / "mw3.log").string();
  // A game the launcher installed runs from its own folder: nothing to wait for (sdl_games.h).
  run.in_our_mount = sdlfe::games::in_own_mount(args.front());
  run.args = std::move(args);
  begin_run(std::move(run));
  changed();  // its PLAY says RUNNING
}

// A game's end: said on the status line, its PLAY back, an UPDATE pressed meanwhile begun, the window back.
void App::game_ended(const core::RunEnd& e) {
  const int i = e.ask.game;
  const bool kit = e.ask.kind != core::RunAsk::kSignals;
  const std::string name = e.ask.name;
  plays_[i].reset();
  status_ = e.words, status_good_ = e.code == 0 || e.again;
  if (e.again) {
    if (o_.quit_after_game && !runs_.any()) done_ = true;
    return changed();
  }
  come_back();
  const Screen at = screen_;
  const auto rest = [this, i, kit, early = e.at_start, at, line = status_, name, secs = e.seconds] {
    const bool offer = kit ? kit_serves(i) : can_open_files(i) && status_for(i);
    if (early && offer && screen_ == at && (at == kMain || at == kGamePage) && !work() && !wait_.on() && !quit_box_ && !box_open()) {
      std::printf(REKIT_LOG "launcher: %s failed %.1f s after its start: its game files offered\n", name.c_str(), secs);
      if (kit) open_kit_files(i, true);  // its setup's own screen, PLAY again from there (its describe failing: said in the log)
      else open_files(i);
      status_ = line, status_good_ = false;
    }
    if (early) std::printf(REKIT_LOG "launcher: status line: %s\n", line.c_str());
    if (o_.quit_after_game && !runs_.any()) done_ = true;
  };
  if (kit) then_[i] = rest;
  if (kit || games_.asking(i)) kit_ask(i);  // what it did to its files
  if (!kit) rest();
  changed();  // an UPDATE pressed meanwhile: begun by the run loop, once nothing else is being done
}

// The notes for the install now there (launcher_notes): what it lacks.
void App::notes_refresh() {
  notes_.clear();
  lacks_music_ = lacks_movies_ = false;
  if (!install_.ok) return;
  if (!status_for(kMw3At, install_.dir)) return notes_refresh_older();
  // b2: its status's: the start check's notes_once first, then launcher_notes', shown here in the order before (the
  // music's folder shortened to fit), the check's last.
  const rekit::Status& s = games_[kMw3At].status;
  lacks_music_ = std::find(s.lacks.begin(), s.lacks.end(), "music") != s.lacks.end();
  lacks_movies_ = std::find(s.lacks.begin(), s.lacks.end(), "movies") != s.lacks.end();
  if (!s.lacks.empty()) std::printf(REKIT_LOG "launcher: games: mw3: lacks %s\n", own_join(s.lacks).c_str());
  const std::string md = media();
  const std::string dir = (md.empty() ? fs::path("music") : fs::path(md) / "music").make_preferred().string();
  const size_t once = static_cast<size_t>(s.notes_once);
  mw3_check_notes_.assign(s.notes.begin(), s.notes.begin() + static_cast<std::ptrdiff_t>(once));
  for (size_t k = once; k < s.notes.size(); ++k) {
    std::string n = s.notes[k];
    std::printf(REKIT_LOG "launcher: note: %s\n", n.c_str());
    if (const size_t at = n.find(dir); at != std::string::npos) n.replace(at, dir.size(), fitted(dir, 14, 440));
    notes_.push_back(n);
  }
  for (const std::string& n : mw3_check_notes_) std::printf(REKIT_LOG "launcher: note: %s\n", n.c_str()), notes_.push_back(n);
}

void App::notes_refresh_older() { mw3_check_notes_.clear(); }  // b6: an older program has no notes here

// The start check's notes counted as shown (mw3_notes=, as notes_once keeps them): the notes screen has them.
void App::mw3_notes_seen() {
  std::string all;
  for (const std::string& n : mw3_check_notes_) all += n + "\n";
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08x", own::crc32(0, reinterpret_cast<const uint8_t*>(all.data()), all.size()));
  if (mw3_check_notes_.empty() || o_.cfg_mw3_notes == crc) return;
  o_.cfg_mw3_notes = crc;
  keep("mw3_notes", crc);
}

// MechWarrior 3 started as the game's own program, else (no game_bin) the
// window handed on.
void App::play() {
  if (install_.ok && has(kMw3At) && play_waits(kMw3At, kMw3)) return;
  if (!mw3_ready()) return;
  if (vulkan_ != Vulkan::kOk && (vulkan_ = vulkan_check()) != Vulkan::kOk) return show_vulkan(kMw3Name);  // installed meanwhile: on
  // The movies converted here first, with the bar (a first start sat
  // 44 s on "Starting MechWarrior 3..." while mw3 did it); mw3's own import
  // stays the fallback for a start without the launcher.
  if (!converted_ && movies_pending()) {
    converted_ = true;
    convert_movies([this] { play(); });
    return;
  }
  if (has(kMw3At)) {
    screen_ = kMain, changed();
    if (!running(kMw3At)) start_game();
    return;
  }
  choice_ = {LauncherChoice::kPlay, install_.dir};
  done_ = true;
}

}  // namespace sdlfe::app
