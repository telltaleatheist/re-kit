// App (app.h): the games here: found, linked, uninstalled; what each program says of itself; a game's page.
#include "app/parts.h"

namespace sdlfe::app {

using sdlfe::games::program_version;

// Ours, games on demand (2026-11-22; docs/launcher.md, Games on demand): a game's program beside this one
// is the package's own and is used as before; else the one the launcher installed in its games folder.

void App::resolve_games() {
  for (int i = 0; i < upgrades::update::game_count() && !o_.write_dir.empty(); ++i)
    read_places(i);
  games_root_ = sdlfe::games::root_moved(sdlfe::games::root(o_.check), (fs::path(o_.write_dir) / sdlfe::family::get().settings_file).string());
  for (int i = 0; i < upgrades::update::game_count(); ++i)
  {
    std::string why;
    const std::string folder = sdlfe::games::family_place(upgrades::update::game_at(i), o_.check, &why);
    games_.set_family(i, folder, why);
  }
  if (!games_[0].family.empty())  // any game's: the first listed
    std::printf(REKIT_LOG "launcher: games: the family folder: %s%s\n", fs::path(games_[0].family).parent_path().string().c_str(),
                games_[0].family_why.empty() ? "" : (" (" + games_[0].family_why + ")").c_str());
  for (const auto& [i, wd] : {std::pair<int, std::string>{kMw3At, o_.write_dir}, {kPmAt, pm_wd()}})  // one a stop left
    if (i < 0 || !locks_->mend(game_key(i)).refused) rekit::finish_install_removals(wd, sdlfe::games::kInstallMark);
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    games_.set_beside(i, i < static_cast<int>(o_.bins.size()) ? o_.bins[static_cast<size_t>(i)] : std::string());
    resolve_game(i, false);
  }
}

// The folders picked for game i and for its original files (mw3.cfg games_<key>=, files_<key>=).
void App::read_places(int i) {
  const std::string key = upgrades::update::game_info(upgrades::update::game_at(i)).key;
  games_.set_place(i, cfg_path(o_.write_dir, "games_" + key));
  games_.set_files_place(i, cfg_path(o_.write_dir, "files_" + key));
  kept_at_[i] = cfg_path(o_.write_dir, "kept_" + key);
}

// What a stop left part way, put right: only with the game's lock, else another launcher is in the middle of it.
void App::mend_game(int i) {
  const upgrades::update::Game g = upgrades::update::game_at(i);
  const core::LockGot alone = locks_->mend(game_key(i));
  if (alone.refused) return void(std::printf(REKIT_LOG "launcher: games: %s: passed over: %s\n", game_key(i).c_str(), jobs_.taken(i, alone).words.c_str()));
  sdlfe::games::mend(new_place(i), g);  // a swap a stop left part way (2026-11-28)
  if (games_root_ != new_place(i)) sdlfe::games::mend(games_root_, g);  // an older launcher's <key> there (BT-174)
}

// Which copy of game i PLAY starts, decided again (at the start, and after a link, an unlink or an uninstall:
// `refresh` then reads its version, files and status again, and its card's DOWNLOAD/UPDATE answer).
void App::resolve_game(int i, bool refresh) {
  const upgrades::update::Game g = upgrades::update::game_at(i);
  if (refresh) original_state_changed(i);  // installed, updated, linked: its original files looked at again (auto_original)
  std::string prog;
  if (!refresh) mend_game(i);
  upgrades::update::InstalledGame record;
  const bool has_own = sdlfe::games::installed(game_root(i), g, &record, &prog);
  // A move into L a stop left half done (2026-11-28): the copy in L, an older launcher's copy still beside it.
  if (const std::string at = has_own ? sdlfe::games::copy_dir(game_root(i), g) : std::string(); !at.empty() && at == new_place(i)) {
    const std::string in_l = (fs::path(at) / upgrades::update::game_info(g).key).string();
    const std::string older = sdlfe::games::installed(in_l, g, nullptr, nullptr) ? in_l
                              : games_[i].place.empty() && sdlfe::games::copy_dir(games_root_, g) != games_root_ ? sdlfe::games::copy_dir(games_root_, g)
                                                                                                       : std::string();
    // Asked for by name, at the next start: this waits for the game's status on this thread, and a page would stand still.
    if (!older.empty() && !(refresh && by_name_))
      if (const core::LockGot alone = locks_->mend(game_key(i)); !alone.refused) move_older(i, at, older);
  }
  core::FoundCopy link;
  if (!games_[i].beside) link = find_link(i);
  games_.set_copies(i, record, has_own ? prog : std::string(), link.program, link.version);
  setup_copy_[i] = games_[i].source == kLinked ? sdlfe::games::setup_copy(g, games_[i].linked, !o_.check || sdlfe::games::setup_stand_ins()) : sdlfe::games::SetupCopy();
  std::printf(REKIT_LOG "launcher: games: %s: %s\n", upgrades::update::game_info(g).key,
              games_[i].source == kBeside    ? "beside this program"
              : games_[i].source == kOwnCopy ? ("installed " + games_[i].own.tag + " (" + games_[i].own.from + ") at " + prog).c_str()
              : games_[i].source == kLinked  ? ("linked " + games_[i].linked_tag + " at " + games_[i].linked).c_str()
                                       : "not installed");
  if (setup_copy_[i])
    std::printf(REKIT_LOG "launcher: games: %s: its own Setup's install, for %s\n", upgrades::update::game_info(g).key, setup_copy_[i].all_users ? "all users" : "this user");
  if (refresh && i == kMw3At) mw3_program_ = program_tag(i);
  if (refresh && i == kPmAt) pm_program_ = program_tag(i);
  if (refresh && i == kMw1At) find_mw1(), mw1_program_ = mw1_remake_ ? program_tag(i) : std::string();
  kit_ask(i, refresh ? kFindCopy : kNoMore);
  if (!refresh) return;
  checks_.installed(i, tag_of(i));
}

// Game i's program records itself here (mw3 and mw3pm since 1.3.5; MechWarrior 1 Remake since its 1.1.0, in
// BattleTech/MechWarrior 1 Remake beside MechWarrior 3's, and MechWarrior 1 Rebuild since its 1.0.0, in its own there,
// as Revenge Rebuild; read by path: the launcher never makes or moves them).
std::string App::record_folder(int i) {
  const bool check = o_.check;  // reads only folders it was given, never this computer's own
  if (i == kMw3At) return o_.write_dir;
  if (i == kPmAt) return check && !sdlfe::family::sdl_env("PM_WRITE_DIR") && !sdlfe::family::sdl_env("USUAL_FOLDER") ? std::string() : pm_wd();
  if (check && !sdlfe::family::sdl_env("USUAL_FOLDER")) return {};
  const std::string mw3 = own::usual_folder();  // every other game's: beside it, by its folder name (BT-176)
  if (mw3.empty()) return {};
  const std::string all = fs::path(mw3).parent_path().string();
  const upgrades::update::Game g = upgrades::update::game_at(i);
  const std::vector<std::string> kept = sdlfe::games::folders_with(all, sdlfe::games::kProgramRecord, g);
  return kept.empty() ? (fs::path(all) / sdlfe::games::game_folder_name(g)).string() : kept.front();
}

// A copy installed without the launcher (2026-11-24, docs/launcher.md, Copies installed without the launcher): the
// one linked before, while it is still there and still this game's; else the newest found (its record, its Setup,
// Applications), linked from now on, unless it is the one the player unlinked. A check run looks only at the record
// in its own folder, never this computer's Applications or registry.
core::FoundCopy App::find_link(int i) {
  const upgrades::update::Game g = upgrades::update::game_at(i);
  const std::string key = upgrades::update::game_info(g).key;
  const std::string prog = cfg_path(o_.write_dir, "link_" + key);
  const std::string skip = cfg_path(o_.write_dir, "unlinked_" + key);
  core::FoundCopy kept;
  if (!prog.empty()) {
    if (const std::string v = sdlfe::games::identify(prog, g, kit_game(i) || is_appimage(prog)); !v.empty()) kept = {prog, v};
    else std::printf(REKIT_LOG "launcher: games: %s: the linked %s is gone or not this game's now\n", key.c_str(), prog.c_str());
  }
  const std::vector<sdlfe::games::Found> all = sdlfe::games::found_elsewhere(g, record_folder(i), !o_.check);
  std::vector<core::FoundCopy> found;
  for (const sdlfe::games::Found& f : all) found.push_back({f.program, f.version});
  const core::FoundCopy use = core::choose_link(kept, found, skip);
  if (use.program == kept.program) return use;
  keep("link_" + key, use.program);
  if (!kept.program.empty()) {
    std::printf(REKIT_LOG "launcher: games: %s: found %s (%s), newer than the linked %s (%s): linked\n", key.c_str(), use.program.c_str(),
                use.version.c_str(), prog.c_str(), kept.version.c_str());
    return use;
  }
  save([dir = o_.write_dir, key = std::string(key)] { catalog::keep(dir, key); });
  const auto how = std::find_if(all.begin(), all.end(), [&](const sdlfe::games::Found& f) { return f.program == use.program; });
  std::printf(REKIT_LOG "launcher: games: %s: found %s (%s), linked\n", key.c_str(), use.program.c_str(), how->how.c_str());
  return use;
}

// A game removed outside the launcher (2026-11-28: Add/Remove, its folder deleted) while the launcher was open: its
// program gone, the game is looked for again at PLAY and at its page, so neither offers a copy no longer there.
bool App::gone(int i) {
  if (i < 0 || i >= upgrades::update::game_count() || games_[i].beside || games_[i].source == kNoCopy || running(i)) return false;
  const std::string bin = game_bin(i);
  std::error_code ec;
  if (bin.empty() || fs::exists(bin, ec)) return false;
  const upgrades::update::GameInfo& g = upgrades::update::game_info(upgrades::update::game_at(i));
  std::printf(REKIT_LOG "launcher: games: %s: %s is gone (removed outside the launcher): looked for again\n", g.key, bin.c_str());
  resolve_game(i, true);
  status_ = games_[i].source == kNoCopy ? std::string(g.name) + " was removed outside the launcher: it is not installed now."
                                  : std::string(g.name) + "'s copy at " + bin + " is gone: the other copy here is used now.";
  status_good_ = false, refusal_ = "not_installed";
  return true;
}

// A game's page, from its panel's gear (2026-11-24, docs/launcher.md, A game's page).
void App::open_game_page(int i) {
  if (by_name_) return page_game_ = i, page_confirm_ = false, files_page_ = -1, screen_ = kMain, changed();
  page_game_ = i, page_confirm_ = false, files_page_ = -1, status_.clear(), screen_ = kGamePage;
  gone(i);  // removed outside the launcher since it last looked: the page shows what is here now
  // WHAT'S NEW once after an update (2.2.0): the version the page last knew installed against the one now.
  const std::string key = game_key(i), now = tag_of(i), was = whats_new_.seen(o_.write_dir, key);
  page_notes_ = upgrades::update::land_on_whats_new(was, now);
  if (page_notes_) std::printf(REKIT_LOG "launcher: page %s: WHAT'S NEW, updated from %s to %s\n", key.c_str(), was.c_str(), now.c_str());
  mark_seen(i);
  start_notes_ask(i);
  changed();
}

void App::start_notes_ask(int i) {
  using GC = upgrades::update::GameCheck;
  const GC& c = checks_[i];
  if (!c.from_catalog || c.kind != GC::kNewer || tag_of(i).empty() || notes_asked_[i] || notes_ask_) return;
  notes_asked_[i] = true;
  std::printf(REKIT_LOG "launcher: page %s: the notes since %s asked of its releases lists\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, tag_of(i).c_str());
  if (!o_.shot.empty()) {  // a shot is drawn once: its answer first
    const std::vector<upgrades::update::Notes> n = sdlfe::games::ask_notes(upgrades::update::game_at(i));
    keep_notes(i, n, true);
    std::printf(REKIT_LOG "launcher: page %s: %zu releases' notes\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, n.size());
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

void App::take_notes_ask() {
  if (!notes_ask_ || !notes_ask_->done) return;
  notes_ask_->th.join();
  const int i = notes_ask_->game;
  keep_notes(i, notes_ask_->notes, true);  // what the lists gave, over the cache (a list may be short)
  std::printf(REKIT_LOG "launcher: page %s: %zu releases' notes\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, notes_ask_->notes.size());
  notes_ask_.reset();
  if (screen_ == kGamePage && page_game_ == i) changed();
}

// WHAT'S NEW's lines: the installed version's notes, or with an update waiting every version after it up to the
// newest, newest first, each under its version.
std::vector<upgrades::update::Notes> App::notes_shown(int i, std::string* none) const {
  using namespace upgrades::update;
  const GameCheck& c = checks_[i];
  const std::string installed = tag_of(i);
  const std::vector<Notes>& all = whats_new_.of(o_.write_dir, game_key(i));
  const bool known = c.kind == GameCheck::kNewer || c.kind == GameCheck::kUpToDate;
  std::vector<Notes> show = notes_to_show(all, installed, known ? c.release.tag : std::string());
  if (show.empty() && installed.empty() && !all.empty()) show = {all.front()};  // offline: the newest cached
  if (!show.empty()) none->clear();
  else if (!all.empty()) *none = "No notes for version " + game_version(installed) + ".";
  else *none = !known && c.kind != GameCheck::kNoRelease && !no_downloads(i) && !coming(i) ? "Notes need a connection." : "No release notes yet.";
  return show;
}

// A game's GAME FILES (2026-11-24: on its page; before, a button for whichever game was last clicked): the player's own
// copy of the original picked or refreshed. A game whose program does that itself has none here (PLAY asks); none for
// one not installed either: its program sets them up (2026-11-28: CHANGE after an UNINSTALL said "not installed here").
bool App::can_open_files(int i) const {
  if (own_path(i)) return has(i);
  return kit_serves(i);  // MechWarrior 1 Remake's too, once it serves its setup (b5)
}

void App::open_files(int i) {
  if (!can_open_files(i)) return;
  if (own_path(i) && !status_for(i)) return older_game(i);  // b6: an older program's files come with its update
  const int page = screen_ == kGamePage ? page_game_ : -1;  // BT-112: a needed game's row comes back to this page
  if (!own_path(i)) {
    open_kit_files(i, false);
  } else {
    files_pm_ = i == kPmAt;
    if (files_pm_) kit_ask(i, kReadNotes);
    from_files_ = true, status_.clear(), screen_ = kSetupScreen;
  }
  files_page_ = page;
  changed();
}

// One game's files (BT-112, BT-195): linked (downloaded, or the player's copy), else what is missing. `own`: the page's
// game itself, else one it needs.
App::FilesRow App::files_row(int g, bool own) const {
  using namespace upgrades::update;
  const CatalogGame& e = catalog_game(game_at(g));
  const std::string key = game_info(game_at(g)).key;
  const bool installed = !game_bin(g).empty() || (own_path(g) && games_[g].beside);
  const std::string where = g == kMw1At && own ? (mw1_remake_ ? mw1_game_ : std::string()) : need_where(g);
  FilesRow r;
  r.downloads = !e.original.empty() || !e.compact.empty(), r.finds = installed && can_open_files(g), r.opens_page = !own && !installed;
  state::FileSet& f = r.set;
  f.game = key, f.name = e.files_title.empty() ? e.title : e.files_title, f.own = own;
  if (!where.empty()) {
    f.folder = where;
    if (const std::string from = files_from(key, where); !from.empty()) f.from = from;
    f.words = "Linked: " + (f.from ? "downloaded from " + *f.from : where), f.status = f.from ? "downloaded" : "linked";
  } else if (!own && !installed) {
    f.words = "Missing. " + e.name + " isn't installed yet.";
  } else if (r.downloads && !installed) {
    f.words = "Downloaded with the game.", f.status = "with_game";  // a page's own, not there yet
  } else if (r.downloads && !original_failed_[g].empty()) {
    f.words = "Missing. The download failed: locate your own copy.";
  } else if ((installed && kit_game(g) && (!games_[g].known || games_[g].status.setup < rekit::kServedSetup) && !kit_set_up(g)) ||
             (installed && own_path(g) && !status_for(g))) {  // its program has said nothing of its files yet
    f.status = "unknown";
    f.words = games_[g].known ? "Update it to set up its game files" : checking(g) ? "Checking its game files..." : "Its program did not answer: PLAY asks again";
  } else if (r.downloads && can_fetch_original(g)) {
    f.words = "Missing. Not downloaded yet.";
  } else if (r.finds) {
    f.words = "Missing. Locate your own copy.";
  } else if (installed) {
    f.words = "Missing. PLAY finds them.";
  } else {
    f.words = "Missing. Locate your own copy after it installs.";  // the owner's (A): the game first
  }
  r.linked = f.status != "missing" && f.status != "unknown";
  r.can_download = r.downloads && !r.linked && installed && can_fetch_original(g) && original_failed_[g].empty();
  return r;
}

void App::save_files_from(const std::string& key, const std::string& from, const std::string& where) {
  std::error_code ec;
  const fs::path f = fs::path(o_.write_dir) / "files-from" / (key + ".txt");
  if (from.empty() || where.empty()) return void(fs::remove(f, ec));
  fs::create_directories(f.parent_path(), ec);
  std::ofstream(f) << from << '\t' << where << '\n';
}

std::string App::files_from(const std::string& key, const std::string& where) const {
  std::ifstream f(fs::path(o_.write_dir) / "files-from" / (key + ".txt"));
  std::string line;
  if (where.empty() || !std::getline(f, line)) return std::string();
  const size_t tab = line.find('\t');
  return tab != std::string::npos && line.substr(tab + 1) == where ? line.substr(0, tab) : std::string();
}

// A find screen opened from a page's GAME FILES, done: that page again (BT-112), its row filled.
bool App::back_to_files_page() {
  if (files_page_ < 0) return false;
  const std::string said = status_;
  const bool good = status_good_;
  from_files_ = false, open_game_page(files_page_);
  status_ = said, status_good_ = good;
  changed();
  return true;
}

// LINK A COPY's pick: the game's program in it, this game's by its stamp or its --status, linked; whichever of it
// and the launcher's own copy is newer plays.
void App::link_picked(const std::string& path) {
  const int i = page_game_;
  if (i < 0) return changed();
  std::string shown;
  if (const auto no = installs_.locate(i, path, &shown)) {
    if (no->code == "not_this_game" && kit_serves(i) && !game_bin(i).empty()) {  // perhaps the player's own copy of the game (2026-11-24: a .zip of it was picked here)
      open_kit_files(i, false, true);
      if (screen_ == kSetupScreen) told(finder_.pick(path));
      return;
    }
    status_ = no->words, status_good_ = no->good, refusal_ = no->code;
    return changed();
  }
  status_ = games_[i].source == kLinked ? "Linked " + shown + ": PLAY starts it."
                                  : "Linked " + shown + ". The launcher's own copy is newer, so PLAY starts that one.";
  status_good_ = true;
  changed();
}

// UNLINK: the launcher forgets the copy (its folder is never touched) and does not link it again by itself.
void App::unlink_game() {
  if (const auto no = installs_.unlink(page_game_)) {
    refusal_ = no->code;
    if (!no->words.empty()) status_ = no->words, status_good_ = no->good, changed();
    return;
  }
  status_ = "Unlinked. Nothing was deleted.", status_good_ = true;
  changed();
}

// The game files UNINSTALL may take with the program: MechWarrior 3's or Pirate's Moon's, only when the
// copy going is the last one here (the launcher's or a linked one, none unlinked but still there, nothing beside it, no other
// game here that needs it and so plays them too), and
// only a folder our own copying made (its mw3-install.txt) in the places the launcher puts them (the user folder's
// install/, the game's picked folder's). Never a copy of the original the player pointed at.
std::string App::own_files(int i) {
  if (!own_path(i) || games_[i].has_own == !games_[i].linked.empty() || games_[i].beside || needed_by(i) >= 0) return {};
  std::error_code ec;  // one the player unlinked plays them too, while it is there
  const std::string unlinked = cfg_path(o_.write_dir, std::string("unlinked_") + upgrades::update::game_info(upgrades::update::game_at(i)).key);
  if (!unlinked.empty() && fs::exists(unlinked, ec)) return {};
  const std::string dir = i == kMw3At ? (install_.ok ? install_.dir : std::string()) : pm_dir_;
  if (dir.empty() || !fs::is_regular_file(fs::path(dir) / sdlfe::games::kInstallMark, ec)) return {};
  const fs::path at = fs::weakly_canonical(dir, ec);
  for (const std::string& base : {games_[i].place, games_[i].family, i == kMw3At ? o_.write_dir : pm_wd()})  // L's install/ (2026-11-28)
    if (!base.empty() && fs::weakly_canonical(fs::path(base) / "install", ec) == at) return at.string();
  return {};
}

// UNINSTALL: the launcher's copy (only its marked folder), and, when asked and allowed (own_files), its game files.
void App::uninstall_go(bool files) {
  if (page_game_ < 0 || work() || !games_[page_game_].has_own) return;
  if (wanted_ && answers_soon(page_game_)) {  // asked for by name: no page stands still for its program's answer
    page_confirm_ = false, wanted_->asks_first = true;
    then_[page_game_] = [this, i = page_game_, files] {
      if (!wanted_ || !std::exchange(wanted_->asks_first, false)) return;
      page_game_ = i, uninstall_go(files);
    };
    return changed();
  }
  if (!began(installs_.uninstall({page_game_, files ? own_files(page_game_) : std::string()}))) return;
  screen_ = kWorking, changed();
}

void App::read_own_rest() {
  const std::string own = own_files(page_game_);
  own_rest_ = own.empty() ? rekit::InstallFiles() : rekit::install_files(own, sdlfe::games::kInstallMark);
}

core::Uninstall App::uninstall_asked(int width) {
  const int i = page_game_;
  core::Uninstall u;
  u.name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  u.folder = (fs::path(game_root(i)) / upgrades::update::game_info(upgrades::update::game_at(i)).key).string();
  u.files = own_files(i), u.listed = own_rest_.listed, u.files_elsewhere = u.files.empty() && own_path(i);
  if (const int n = needed_by(i); own_path(i) && n >= 0) u.files_of = asked_name(n);
  u.other_copy = games_[i].has_own && !games_[i].linked.empty();
  u.saves = sdlfe::family::get().saves_words, u.kept = kept_words(width);
  return u;
}

core::Question App::question(int i, settings::Id seconds) {
  // MechWarrior 3's, Pirate's Moon's and MechWarrior 1 Remake's programs asked only when they are ours (may_ask). The
  // Remake's is asked with the other two's copies (--with), once they are found (find_mw1).
  return {game_bin(i), status_args(i), status_seconds(seconds), may_ask(i) ? "" : kNotOurs};
}

// Game i's copy or its files changed, or its program is to be asked again: its last answer stays in use until the next
// one, unless it is another copy (nothing known of it).
void App::kit_ask(int i, int after) {
  if (i < 0) return;
  after_[i] |= after;
  games_.changed(i);
  const bool there = !game_bin(i).empty();
  if (!games_[i].known) games_.forget(i, there);
  if (i == kMw1At && !games_[i].known) mw1_follow();
  if (!there && wait_.game() == i) wait_.end(), status_ = asked_name(i) + " is not installed here.", status_good_ = false;
  if (!there) return after_answer(i);
  if (starting_ && i == kMw1At) return games_.forget(i, false);
  games_.ask(i, question(i));
}

// A program file that is ours: our version in it (a file without one, a script or not ours, is never run:
// sdl_program_launcher_shows_each_games_versions), or a linked AppImage whose own --status said it is this game
// (find_link's identify): an AppImage's version is inside its packed files, unreadable from outside (mech1-remake-re
// #2). Kit games are always asked.
bool App::may_ask(int i) {
  const std::string& bin = game_bin(i);
  if (kit_game(i) || !program_version(bin).empty()) return true;
  return is_appimage(bin) && bin == games_[i].linked && !games_[i].linked_tag.empty();
}

// Its program's version: from its file, else what a linked AppImage's status said (unknown "").
std::string App::program_tag(int i) {
  const std::string& bin = game_bin(i);
  if (bin.empty()) return {};
  const std::string v = program_version(bin);
  if (!v.empty() || bin != games_[i].linked || games_[i].linked_tag == "unknown") return v;
  return games_[i].linked_tag;
}

std::string App::asked_name(int i) const {
  return i == kMw1At ? "MechWarrior 1 Remake" : upgrades::update::game_info(upgrades::update::game_at(i)).name;
}

void App::log_status(int i) {
  std::printf(REKIT_LOG "launcher: games: %s: status %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key,
              games_[i].known ? rekit::state_name(games_[i].status.state).c_str() : ("no answer (" + games_[i].why + ")").c_str());
}

// Game i's status unknown and asked for: given longer (status_seconds). False when it has no program to ask.
bool App::ask_later(int i) {
  if (game_bin(i).empty()) return false;
  after_[i] |= kFindCopy | kReadNotes | kThenRemake;
  if (games_.asking(i)) return true;
  games_.forget(i, true);
  if (i == kMw1At) mw1_follow();  // as an unknown Remake's
  const core::Question q = question(i, settings::kStatusSecondsPress);
  std::printf(REKIT_LOG "launcher: games: %s: status asked on its own thread (%d s)\n",
              upgrades::update::game_info(upgrades::update::game_at(i)).key, q.seconds);
  games_.ask(i, q);
  return true;
}

void App::take_answer(int i) {
  if (!games_.take(i)) return;
  if (i == kMw1At) mw1_follow();
  log_status(i);
}

void App::after_answer(int i) {
  const int after = std::exchange(after_[i], kNoMore);
  if (i == kMw3At && after & kFindCopy) find_install();
  if (i == kMw3At && after & kReadNotes) notes_refresh();
  if (i == kPmAt && after & kFindCopy) find_pm();
  if (i == kPmAt && after & (kFindCopy | kReadNotes)) pm_refresh();
  if (after & kThenRemake && games_[i].known && own_path(i) && mw1_remake_) ask_later(kMw1At);  // its --with: this game's copy now
  if (const auto it = then_.find(i); it != then_.end()) {
    const std::function<void()> next = std::move(it->second);
    then_.erase(it);
    next();
  }
}

void App::ask_now(int i) {
  games_.ask(i, question(i));
  games_.wait(i);
  take_answer(i);
  after_answer(i);
}

// Each frame: the answers taken, and what waited for them.
void App::asks_collect(bool lay) {
  if (lay) needs_follow();
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (games_.owed(i) && !games_.held(i)) games_.ask(i, question(i));  // kept back by work that ended without asking it
    if (!games_.answered(i)) continue;
    take_answer(i);
    after_answer(i);
    const core::PlayWait w = wait_;
    if (w.game() == i) wait_.end();
    if (w.game() == i && std::exchange(wait_said_, false) && !games_[i].known) {
      status_ = asked_name(i) + " did not answer the launcher (see " + sdlfe::family::get().program + ".log).", status_good_ = false, refusal_ = "no_answer";
      if (lay) std::printf(REKIT_LOG "launcher: %s\n", status_.c_str());
    } else if (w.game() == i) {
      status_.clear();
    }
    if (!lay) continue;
    const bool here = screen_ == kMain && !work() && !quit_box_ && !box_open() && !picking();
    if (w.game() == i && w.press() && here) {
      const bool own = w.press() == kMw3 || w.press() == kPm;  // these two start without an answer too: their own check says why
      if (!w.may_start(SDL_GetTicks(), in_sight())) {
        std::printf(REKIT_LOG "launcher: %s answered out of sight: not started\n", asked_name(i).c_str());
        status_ = asked_name(i) + " is ready: press PLAY.", status_good_ = true;
      } else if (games_[i].known || (own && status_.empty())) {
        activate(w.press());
      } else if (w.press() == kKitPlay + i) {
        kit_unreadable(i);
      }
    }
    changed();
  }
}

// A needed game's copy found, moved or gone: the games given it (--with) asked again.
void App::needs_follow() {
  std::set<std::string> moved;
  for (int n = 0; n < upgrades::update::game_count(); ++n) {
    const std::string where = need_where(n);
    if (const auto it = need_was_.find(n); it != need_was_.end() && it->second != where) moved.insert(upgrades::update::game_info(upgrades::update::game_at(n)).key);
    need_was_[n] = where;
  }
  if (moved.empty()) return;
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (own_path(i) || game_bin(i).empty()) continue;
    for (const std::string& key : upgrades::update::catalog_game(upgrades::update::game_at(i)).needs)
      if (moved.count(key)) {
        games_.ask(i, question(i));
        break;
      }
  }
}

// Checks and shots: the asks waited for, as the start's are, so their panels are known.
void App::asks_wait() {
  for (int i = 0; i < upgrades::update::game_count(); ++i) games_.wait(i);
  asks_collect(false);
}

// Pressed while its status is unknown: asked again, "Checking ..." meanwhile, pressed again once it answers.
void App::not_answered(int i, int play) {
  if (!ask_later(i)) {
    status_ = asked_name(i) + " is not installed here.", status_good_ = false, refusal_ = "not_installed";
    return changed();
  }
  wait_.begin(i, play, SDL_GetTicks()), wait_said_ = true;
  status_ = "Checking " + asked_name(i) + "...", status_good_ = true;
  std::printf(REKIT_LOG "launcher: %s\n", status_.c_str());
  changed();
}

// PLAY of game i pressed (`id`): true when it waits for what the game says now, or for its update being put in place.
bool App::play_waits(int i, int id) {
  const core::Game& g = games_[i];
  if (!games_.held(i) && (g.fresh || (!g.known && !g.why.empty()))) return false;
  games_.ask(i, question(i));
  wait_.begin(i, id, SDL_GetTicks()), wait_said_ = false;
  screen_ = kMain, status_ = "Checking " + asked_name(i) + "...", status_good_ = true;
  changed();
  return true;
}

// Something else pressed: the PLAY that waits is left.
void App::end_wait(int id) {
  const int i = wait_.game();
  if (!wait_.pressed(id)) return;
  wait_said_ = false, status_.clear();
  std::printf(REKIT_LOG "launcher: %s: its PLAY no longer waits: something else was pressed\n", asked_name(i).c_str());
}

// MechWarrior 3's status for the launcher's own user folder (they share it), Pirate's Moon's for its own (pm_wd);
// a kit game's in its own (nothing passed).
std::vector<std::string> App::status_args(int i) {
  if (i < 0) return {};
  if (!own_path(i)) return with_args(i);
  const std::string wd = i == kMw3At ? o_.write_dir : pm_wd();
  return wd.empty() ? std::vector<std::string>{} : std::vector<std::string>{"--write-dir", wd};
}

// The games game i needs (the catalog's needs), each as --with <its status id>=<its copy in use>, where the launcher
// has one: MechWarrior 3's and Pirate's Moon's copies, a kit game's status where once set up (the kit's Needs).
std::vector<std::string> App::with_args(int i) {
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

std::string App::need_where(int n) const {
  return n == kMw3At ? (install_.ok ? install_.dir : std::string())
         : n == kPmAt ? pm_dir_
         : games_[n].known && kit_set_up(n) ? games_[n].status.where : std::string();
}

// The start's asks, each waited for (the first frame waits as it did for the checks in this program), then logged.
void App::status_collect() {
  starting_ = false;
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (!games_.asking(i)) continue;
    games_.wait(i);
    take_answer(i);
    // MechWarrior 3's or Pirate's Moon's that gave none (a first start's virus scan, a slow disk): asked once more,
    // its panel "checking" meanwhile; the first frame does not wait for it.
    if (own_path(i) && !games_[i].known && games_[i].why != kNotOurs) ask_later(i);
  }
}

bool App::status_for(int i, const std::string& dir) const {
  if (!own_path(i) || !games_[i].known || games_[i].status.setup < rekit::kServedSetup) return false;
  if (dir.empty()) return true;
  std::error_code ec;
  return !games_[i].status.where.empty() && fs::equivalent(games_[i].status.where, dir, ec);
}

// A game whose own search came on its files says ready, with this note (inception-re and mech1-re, word for word): a
// plain start would open its own setup window, so the launcher's screens come first (2026-11-25).
bool App::kit_set_up(int i) const {
  return games_[i].status.state == rekit::Status::kReady && games_[i].status.note != "found by the search, not set up yet";
}

// What UNINSTALL AND REMOVE GAME FILES keeps: the player's own files among the game's, named (BT-193), each name cut to
// `width` (0: whole).
std::string App::kept_words(int width) const {
  const std::vector<std::string>& rest = own_rest_.others;
  if (rest.empty()) return "Your " + sdlfe::family::get().saves_words + ", settings and mods still stay";
  const auto named = [&](size_t n) { return width ? fitted(rest[n], 13, width) : rest[n]; };
  std::string stay = "Not the game's, to \"kept files\": " + named(0);
  if (rest.size() > 1) stay += rest.size() == 2 ? " and " + named(1) : ", " + named(1) + " and " + std::to_string(rest.size() - 2) + " more";
  return stay;
}

}  // namespace sdlfe::app
