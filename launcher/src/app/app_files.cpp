// App (app.h): the player's own copy found and put in use, the disc, the movies, the data folder.
#include "app/parts.h"

namespace sdlfe::app {

std::string App::files_out() {
  if (kit_files() >= 0 && finder_.folder().empty()) return finder_.offered() ? finder_.offered()->into : "";
  return (fs::path(finder_.folder().empty() ? files_wd() : finder_.folder()) / "install").make_preferred().string();
}

// "Use these game files?": what was found, and where it goes (its own line, CHANGE FOLDER beside INSTALL).
void App::ask_use_files(const std::string& path, const std::string& words) {
  core::UseFiles f;
  f.name = fs::path(path).filename().string();
  if (f.name.empty()) f.name = path;  // a drive's top ("D:\\")
  f.more = kOtherFiles, f.words = words;
  std::printf(REKIT_LOG "launcher: found plate: %s (%s)\n", f.name.c_str(), words.c_str());
  files_into_changed(&f);
  asked_ = std::move(f);
  check_files_to();
  screen_ = kConfirm;
}

void App::files_into_changed(core::UseFiles* f) {
  f->into = files_out();
  std::printf(REKIT_LOG "launcher: game files into %s\n", f->into.c_str());
}

// These screens have no picture of a game being asked for its words: waited for.
void App::open_kit_files(int i, bool play, bool wait) {
  if (const auto no = finder_.open(i, play)) return told(no);
  if (wait) finder_.wait();
}

core::SetupWork App::setup_work() {
  core::SetupWork w;
  w.setup = [](const std::string& bin, const std::vector<std::string>& args, int seconds, const std::function<bool(const rekit::SetupMessage&)>& progress,
               rekit::SetupMessage* out, const std::function<void(const rekit::SetupMessage&)>& each, int stop_seconds) {
    return sdlfe::games::kit_setup(bin, args, seconds, progress, out, each, stop_seconds);
  };
  w.claim = sdlfe::games::claim_game_folder, w.expect = sdlfe::games::expect_claim;
  w.keep = sdlfe::games::keep_claim, w.undo = sdlfe::games::undo_claim;
  return w;
}

rekit::SetupMessage App::find_words(int i) const {
  if (!own_path(i)) return finder_.words();
  rekit::SetupMessage m;
  m.find_words = i == kPmAt ? kFindWordsPm : kFindWords, m.find_sub = kFindSub, m.pick_words = "a disc image, a download, or Mech3.exe";
  return m;
}

core::FinderGame App::finder_game(int i) {
  core::FinderGame g;
  g.id = upgrades::update::game_at(i);
  const auto& info = upgrades::update::game_info(g.id);
  g.key = info.key, g.name = info.name, g.bin = game_bin(i), g.place = games_[i].place;
  g.title = i == kPmAt ? "Pirate's Moon" : info.name;
  for (char& ch : g.title) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  g.describe_seconds = settings::whole(settings::kDescribeSeconds), g.search_seconds = settings::whole(settings::kSearchSeconds);
  if (!own_path(i)) return g;
  g.older = true, g.args = status_args(i), g.words = find_words(i);
  g.serves = status_for(i), g.extras = serves_extras(i);
  g.asked_again = i == kMw3At;
  if (i == kPmAt ? pm_lacks_music_ : lacks_music_) g.lacks.push_back("music");
  if (i == kPmAt && pm_lacks_sounds_) g.lacks.push_back("full-quality sounds");
  if (i == kMw3At && lacks_movies_) g.lacks.push_back("movies");
  return g;
}

// What core::Finder tells and asks these screens.
core::FinderEvents App::finder_events() {
  core::FinderEvents on;
  on.about = [this](int i) { return finder_game(i); };
  on.here = [this](int i) { return known_copy(i); };
  on.make_room = [this] { return jobs_.drop(), true; };  // what a card fetches by itself gives way
  on.opened = [this](int i, bool) {
    files_pm_ = from_files_ = false, status_.clear();
    check_go_ahead(false);
    std::printf(REKIT_LOG "launcher: games: %s: its game files, on the launcher's screens\n", upgrades::update::game_info(upgrades::update::game_at(i)).key);
    screen_ = kSetupScreen, changed();
  };
  on.not_opened = [this](int, const core::Refused& no) {
    status_ = no.words, status_good_ = false, refusal_ = no.code;
    std::printf(REKIT_LOG "launcher: %s\n", status_.c_str());
    screen_ = kMain, changed();
  };
  on.work_begins = [this] { screen_ = kWorking, changed(); };
  on.listed = [this](int) {
    status_.clear();
    screen_ = kCopies, changed();
  };
  on.nothing_found = [this](int i) {  // the one picker (an installed copy by any of its files)
    status_ = !own_path(i) ? "Not found on this computer. Pick it: " + finder_.words().pick_words + "."
                           : std::string(i == kPmAt ? "Pirate's Moon was not" : "Not") +
                                 " found on this computer or in a disc drive. Pick it: a disc image, a download, or Mech3.exe.";
    status_good_ = true;
    screen_ = kSetupScreen, changed();
    if (!by_name_) pick_file(kPoint, Picks::kGameFiles);  // a page has its own button for it
  };
  on.refused = [this](int, const core::Refused& no) {
    status_ = no.words, status_good_ = no.good;
    screen_ = kSetupScreen, changed();
  };
  on.offered = [this](int i, const std::string& path, const std::string& words) {
    ask_use_files(path, words);
    if (own_path(i) && check_pick_other()) return;
    if (check_go()) return;
    changed();
  };
  on.in_place = [this](int i, const rekit::SetupMessage& m, const std::string& words, bool play) {
    if (!own_path(i)) return kit_ready(i, play, words);  // the game's own copy, set up already
    const std::string v = games_[i].status.data.empty() ? "unknown" : games_[i].status.data;  // this folder's own copy: in use as it is
    if (i == kPmAt) return use_pm(m.where, own::found_words("", m.where, true));
    use_install(m.where, v, own::found_words(v, m.where, false));
  };
  on.installed = [this](int i, const core::Job::Ended& e, bool play) {
    if (own_path(i)) return served_installed(e, i == kPmAt);
    if (e.closing) return;
    std::string said = e.r.summary;
    for (const std::string& w : e.r.warnings) said += " " + w;
    if (e.r.ok) return kit_ready(i, play && e.r.warnings.empty(), said);  // what the setup left out is read before PLAY is pressed again
    status_ = said, status_good_ = e.r.cancelled;
    screen_ = kSetupScreen, changed();
  };
  on.added = [this](int i, const core::Job::Ended& e, const std::vector<std::string>& lacked) {
    disc_added(e, i == kPmAt, std::find(lacked.begin(), lacked.end(), "music") != lacked.end());
  };
  return on;
}

// Its game files are in: its status read again, then, from PLAY, the game.
void App::kit_ready(int i, bool play, const std::string& summary) {
  status_ = summary, status_good_ = true;
  if (!play && back_to_files_page()) return;
  screen_ = kMain, changed();
  if (play && games_[i].status.state == rekit::Status::kReady) {  // once through its setup: never asked twice
    if (i == kMw1At) return mw1_needs().empty() ? run_mw1_remake() : void();
    run_kit(i, true);
  }
}

// What the install lacks (the movies left on the CD, the music), taken from
// The disc, a disc image or the disc's folder (setup::add_from_disc).
void App::add_disc(const std::string& source) {
  if (screen_ != kConfirm) disc_back_ = screen_;  // PICK A FILE on the no-music dialog: where the first pick came from
  finder_.set_game(own_files_game());
  told(finder_.add(source));
}

// Pirate's Moon's usual settings folder, as mw3pm finds it: BattleTech/Pirate's Moon, a player's earlier
// MicroProse/Pirate's Moon moved across once (usual_folder; MW3_USUAL_FOLDER's sibling in checks).
std::string App::pm_usual() const {
  if (kPmAt < 0) return {};
  if (sdlfe::family::env("USUAL_FOLDER")) {
    const std::string mw3 = own::usual_folder();
    return mw3.empty() ? std::string() : (fs::path(mw3).parent_path() / "Pirate's Moon").string();
  }
  static const std::string pm = own::usual_folder("Pirate's Moon");  // moved at most once a run
  return pm;
}

// Its folder in use: MW3_PM_WRITE_DIR (checks), else the usual one or where
// its pointer leads (rekit/data_folder.h), as mw3pm resolves it.
std::string App::pm_wd() {
  if (o_.pm_write_dir.empty() && !pm_usual().empty())  // a portable one follows no pointer (rekit/portable.h)
    o_.pm_write_dir = rekit::portable().on ? pm_usual() : rekit::data_folder::resolve(pm_usual(), own::data_game()).dir;
  return o_.pm_write_dir;
}

// What Pirate's Moon lacks that its disc has: the music, a soundsH.zbd with
// sounds in it (setup::check_install's note).
void App::pm_refresh() {
  pm_lacks_music_ = pm_lacks_sounds_ = false;
  if (pm_dir_.empty()) return;
  if (!status_for(kPmAt, pm_dir_)) return pm_refresh_older();
  const rekit::Status& s = games_[kPmAt].status;  // b2: what it lacks in its --copies words
  pm_lacks_music_ = std::find(s.lacks.begin(), s.lacks.end(), "music") != s.lacks.end();
  pm_lacks_sounds_ = std::find(s.lacks.begin(), s.lacks.end(), "full-quality sounds") != s.lacks.end();
  pm_data_ = s.data.empty() ? "unknown" : s.data;
  if (!s.lacks.empty()) std::printf(REKIT_LOG "launcher: games: pm: lacks %s\n", own_join(s.lacks).c_str());
}

void App::pm_refresh_older() { pm_data_.clear(); }  // b6: an older program, not checked here

std::string App::pm_in_use() const {
  std::string s = "Using Pirate's Moon at " + pm_dir_;
  if (pm_lacks_music_ && pm_lacks_sounds_) s += ". No music, low-quality sounds.";
  else if (pm_lacks_music_) s += ". No music.";
  else if (pm_lacks_sounds_) s += ". Low-quality sounds.";
  return s;
}

// The launcher's own earlier `install`, used no more: the game's files in it go, the player's to "kept files" beside it
// (BT-193). One with no list of its files stays.
void App::clear_old_files(const std::string& own, const char* what) {
  int kept = 0;
  std::string why;
  if (rekit::remove_install(own, sdlfe::games::kInstallMark, &kept, &why))
    std::printf(REKIT_LOG "launcher: the earlier %s in %s is no longer used: removed (%d files that are not the game's kept)\n", what, own.c_str(), kept);
  else
    std::printf(REKIT_LOG "launcher: the earlier %s in %s is no longer used, and stays: %s\n", what, own.c_str(), why.c_str());
}

// A Pirate's Moon found or installed in GAME FILES: saved as pm_install=,
// the launcher's own earlier copy (<its settings>/install) removed once no
// longer pointed at, then back to the games (or, from its click, started).
void App::use_pm(const std::string& dir, const std::string& summary) {
  const std::string before = pm_dir_;
  pm_dir_ = dir, o_.cfg_pm_install = dir, pm_found_.clear();
  keep("pm_install", dir);
  status_ = summary, status_good_ = true;
  const fs::path own = fs::path(pm_wd()) / "install";
  std::error_code ec;
  if (!pm_wd().empty() && !before.empty() && fs::equivalent(before, own, ec) && !fs::equivalent(dir, own, ec) &&
      fs::exists(own / sdlfe::games::kInstallMark, ec)) {
    clear_old_files(own.string(), "Pirate's Moon copy");
  }
  pm_refresh();
  // W13: back to the games after an install (or GAME FILES), Pirate's Moon started by its own click.
  if (back_to_files_page()) return;
  from_files_ = false;
  screen_ = kMain, changed();
  check_play(kPm);
}

std::optional<std::string> App::files_in_use(int i) const {
  if (i == kPmAt) return pm_dir_.empty() ? std::nullopt : std::optional(pm_in_use());
  if (i == kMw3At) return install_.ok ? std::optional(in_use()) : std::nullopt;
  if (!kit_set_up(i)) return {};
  const rekit::Status& said = games_[i].status;
  return "In use: " + (said.data.empty() ? std::string() : said.data + ", ") + said.where;
}

// GAME FILES' line: the install in use and what it lacks.
std::string App::in_use() const {
  std::string s = "Using MechWarrior 3 " + install_.version + " at " + install_.dir;
  if (lacks_movies_ && lacks_music_) s += ". No movies or music.";
  else if (lacks_movies_) s += ". No movies.";
  else if (lacks_music_) s += ". No music.";
  return s;
}

// mw3import on the worker, the bar following its "progress" lines; CANCEL
// stops it (the movies done stay; the rest wait for the next start).
// b4: its status's pending "movies" (setup: 1), unless this launcher was told not to (--no-import, MW3_NO_IMPORT);
// b6: an older program converts its movies at its own start.
bool App::movies_pending() {
  if (!status_for(kMw3At, install_.dir)) return false;
  if (o_.no_import || sdlfe::family::sdl_env("NO_IMPORT")) return false;
  const std::vector<std::string>& p = games_[kMw3At].status.pending;
  return std::find(p.begin(), p.end(), "movies") != p.end();
}

void App::convert_movies(std::function<void()> then) {
  if (status_for(kMw3At, install_.dir) && serves_extras(kMw3At))  // b4
    return told(finder_.convert(kMw3At, [this, then](const core::Job::Ended& e) {  // on where it was going
      if (e.closing || !then) return;
      if (e.alone) return screen_ = kMain, changed();
      then();
    }));
  if (then) then();  // b6: nothing here converts an older program's movies
}

bool App::data_elsewhere() {
  std::error_code ec;
  const std::string usual = files_usual(), wd = files_wd();
  return !usual.empty() && !fs::equivalent(wd, usual, ec) && wd != usual;
}

// The player's folder to `to` (docs/program.md, The data folder): asked first,
// with the sizes; a move that cannot be done is said and nothing starts.
void App::ask_move(const std::string& to) {
  core::MoveData q;
  if (const auto no = data_move_.look(own_files_game(), to, &q)) {
    status_ = no->words, status_good_ = false, refusal_ = no->code;
    screen_ = kDataScreen, changed();
    return;
  }
  ask(std::move(q)), changed();
}

core::DataMoveEvents App::data_events() {
  core::DataMoveEvents on;
  on.about = [this](int i) {
    const bool pm = i == kPmAt;
    return core::DataFolder{pm ? pm_wd() : o_.write_dir, pm ? pm_usual() : own::usual_folder(), asked_name(i), running(i), work_stuck(i)};
  };
  on.files_will_change = [this](int i) {
    if (fetch_ && i != kPmAt) fetch_->stop();  // it writes in the folder that is copied next
    return finder_.ends_first(i);
  };
  on.work_begins = [this] { screen_ = kWorking, changed(); };
  on.not_moved = [this](int i, const own::Result& r) {
    if (fetch_ && i != kPmAt && !done_) fetch_->go_on();
    status_ = r.summary, status_good_ = r.cancelled;
    screen_ = kDataScreen, changed();
  };
  on.moved = [this](const core::DataMoved& m, bool closing) { moved(m, closing); };
  on.removed = [this](const own::Result& r) {
    status_ = r.summary, status_good_ = r.ok;
    from_files_ = false, screen_ = kMain, changed();
  };
  return on;
}

// The move done: this run goes on with the new folder (its own log stays in
// the old one until the next start), and the old copy is the player's to remove.
void App::moved(const core::DataMoved& m, bool closing) {
  using rekit::data_folder::moved_path;
  const std::string &from = m.from, &to = m.to;
  if (m.game == kPmAt) {  // Pirate's Moon's: its install inside it follows; mw3pm finds the folder by its pointer
    const std::string dir = moved_path(pm_dir_, from, to);
    if (dir != pm_dir_) pm_dir_ = o_.cfg_pm_install = dir, keep("pm_install", dir);
    if (closing) return;
    o_.pm_write_dir = to;
    kit_ask(kPmAt, kReadNotes);
    ask(core::RemoveOldData{m.words, from}), changed();
    check_move_old();
    return;
  }
  if (closing) return;  // its mw3.cfg follows by itself (data_folder.h)
  if (install_.ok) install_.dir = moved_path(install_.dir, from, to);
  o_.cfg_install = moved_path(o_.cfg_install, from, to);
  mw1_game_ = moved_path(mw1_game_, from, to);
  o_.write_dir = to;
  locks_->open(to);
  if (pages_) pages_->move_to(catalog::pages_dir(to));
  if (fetch_ && !done_) fetch_->go_on();
  bool named = false;
  for (size_t i = 0; i + 1 < o_.game_args.size(); ++i)
    if (o_.game_args[i] == "--write-dir") o_.game_args[i + 1] = to, named = true;
  if (!named) o_.game_args.push_back("--write-dir"), o_.game_args.push_back(to);
  kit_ask(kMw3At, kReadNotes);
  ask(core::RemoveOldData{m.words, from}), changed();
  check_move_old();
}

// A found install used: saved to mw3.cfg, then back to the games (W13
// 2026-11-12, replacing 2026-11-02's straight on into the game); when it lacks
// the movies or the music, or its data is odd, the notes first, their OK back.
void App::use_install(const std::string& dir, const std::string& version, const std::string& summary) {
  const std::string before = install_.ok ? install_.dir : std::string();
  install_ = {true, dir, version, summary};
  save([dir = o_.write_dir, at = dir] { own::save_install(dir, at); });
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
  if (group_.needs_wait()) {  // a DOWNLOAD's needs still to go (2.0.1): its notes wait for PLAY (mw3_ready, unseen)
    screen_ = kMain, changed();
    return;
  }
  if (from_files_) {  // GAME FILES: back to the games (BT-112: or the page that asked), the new files in use
    if (back_to_files_page()) return;
    from_files_ = false;
    screen_ = kMain, changed();
    return;
  }
  // W13 (2026-11-12): an install ends on the games, not in the game, so Pirate's Moon can be added
  // before playing either; the notes first when there are any, their OK back to the games.
  if (!notes_.empty()) {
    play_after_notes_ = false, status_.clear();
    mw3_notes_seen();
    screen_ = kNotes, changed();
    check_notes_ok();
  } else {
    screen_ = kMain, changed();
  }
  check_play(kMw3);
}

// What the player pointed at, looked into on the worker (an archive's look
// can take seconds: the MW3 disc's installer header is 209 MB into its image).
void App::look_at(const std::string& path) {
  if (own_files_game() < 0) return changed();
  finder_.set_game(own_files_game());
  told(finder_.pick(path));
}

// The automatic search: an installed copy (mw3.cfg's, the installer's
// places), else a disc in a drive (looked into as if picked).
void App::search() {
  if (kit_files() < 0) finder_.set_game(own_files_game());
  told(finder_.search());
  if (!by_name_) finder_.wait();
}

core::Here App::known_copy(int i) {
  if (i == kPmAt) {  // Pirate's Moon's: found again where it is, as at the start
    const std::string had = pm_dir_;
    pm_dir_.clear(), o_.cfg_pm_install = had;
    if (!by_name_) ask_now(kPmAt);  // else asked before this (Actions::files_search)
    find_pm();
    if (pm_dir_.empty() && !pm_found_.empty()) return {core::Here::kLook, pm_found_};  // offered, to copy in or pass over
    if (!pm_dir_.empty() && !from_files_) return use_pm(pm_dir_, "Found Pirate's Moon at " + pm_dir_ + "."), core::Here{core::Here::kDone, ""};
  } else {
    if (!by_name_) ask_now(kMw3At);
    find_install();
    if (install_.ok && install_.elsewhere) return {core::Here::kLook, install_.dir};  // offered, to copy in or pass over
    if (install_.ok && !from_files_)  // SETUP's own copy (or mw3.cfg's): in use as before
      return use_install(install_.dir, install_.version, install_.summary), core::Here{core::Here::kDone, ""};
  }
  // GAME FILES, the player choosing again: the copy in use is no answer; every copy on this computer, what each lacks
  // (2026-11-24). Else the game's own search: its copy is the status's, so what it finds is a disc.
  const std::string in_use = i == kPmAt ? pm_dir_ : install_.ok ? install_.dir : "";
  if (from_files_ && !in_use.empty()) return {core::Here::kList, ""};
  return {};
}

// ADD FROM MY DISC done: back to the notes, saying what was added.
void App::disc_added(const core::Job::Ended& e, bool pm, bool music) {
  const own::Result& r = e.r;
  if (e.closing) return;
  status_ = r.summary, status_good_ = r.ok || r.cancelled;
  notes_refresh();
  if (pm) {
    pm_refresh();
    if (disc_back_ == kNotes) notes_ = pm_notes();
  }
  Screen back = disc_back_ == kSetupScreen ? kSetupScreen : kNotes;
  // No count of what came (b3): the status says whether the music is still wanting.
  if (music && !r.cancelled && (pm ? pm_lacks_music_ : lacks_music_)) {  // no error: the game plays without it (2026-11-24)
    asked_ = core::NoMusic{status_};
    std::printf(REKIT_LOG "launcher: no music added: %s\n", status_.c_str());
    status_.clear(), back = kConfirm;
  }
  if (r.ok && !pm && movies_pending()) {  // the movies just added, converted at once; Pirate's Moon has none
    const std::string said = status_;
    convert_movies([this, back, said] { status_ = said, screen_ = back, changed(); });  // the dialog (kConfirm) after
    return;
  }
  screen_ = back, changed();
  if (back == kConfirm) check_dialog_keys();
}

// The player's own copy copied in: in use.
void App::served_installed(const core::Job::Ended& e, bool pm) {
  const own::Result& r = e.r;
  if (e.closing) {
    if (r.install_dir.empty()) return;
    if (pm) return keep("pm_install", r.install_dir);
    return save([dir = o_.write_dir, at = r.install_dir] { own::save_install(dir, at); });
  }
  status_ = r.summary, status_good_ = r.ok;
  if (pm) {  // Pirate's Moon's own folder, never MW3's install=
    if (r.ok) return use_pm(r.install_dir, status_);
    screen_ = kSetupScreen, changed();
    return;
  }
  if (r.ok && !r.install_dir.empty())  // the new copy first in the search below, not the start's mw3.cfg
    own::save_install(o_.write_dir, r.install_dir), o_.cfg_install = r.install_dir;
  find_install();
  if (r.ok && install_.ok) return use_install(install_.dir, install_.version, status_);
  screen_ = install_.ok && r.ok ? kMain : kSetupScreen;
  changed();
}

}  // namespace sdlfe::app
