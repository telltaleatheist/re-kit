// App (app.h): installs and updates, what they need first, UPDATE ALL, the original files that are fetched.
#include "app/parts.h"

namespace sdlfe::app {

using sdlfe::games::program_version;

// The first game here that needs game i (its catalog entry's "needs"); -1: none.
int App::needed_by(int i) const {
  using namespace upgrades::update;
  for (int n = 0; n < game_count(); ++n) {
    const std::vector<std::string>& needs = catalog_game(game_at(n)).needs;
    if (has(n) && std::find(needs.begin(), needs.end(), game_info(game_at(i)).key) != needs.end()) return n;
  }
  return -1;
}

// Each game's repo asked on a thread of its own, all at once, the cards saying "asking" meanwhile; a check run (hidden, or a shot)
// asks only a stand-in (MW3_GAMES_API), never GitHub or git.owenmorgan.com, unless it is a live check (MW3_LIVE_CHECK).
void App::start_games_check() {
  if ((o_.hidden || !o_.shot.empty()) && !sdlfe::family::sdl_env("GAMES_API") && !sdlfe::live_check()) {  // a shot is a check run too
    for (int i = 0; i < upgrades::update::game_count(); ++i) checks_[i].kind = upgrades::update::GameCheck::kFailed, checks_[i].words = "not asked in a check run";
    std::printf(REKIT_LOG "launcher: games: not asked in a check run\n");
    if (sdlfe::family::sdl_env("LAUNCHER_OFFLINE")) checks_.set_offline(true), offline_words(), std::printf(REKIT_LOG "launcher: offline: only the installed games listed\n");  // checks
    return;
  }
  if (!o_.shot.empty()) {  // a shot is drawn once: its answers first
    for (int i = 0; i < upgrades::update::game_count(); ++i)
      if (!games_[i].beside && !removed_away(i)) checks_[i] = sdlfe::games::check(upgrades::update::game_at(i), tag_of(i)), keep_notes(i, checks_[i].notes, checks_[i].from_catalog);
    return;
  }
  std::vector<core::Newest::Ask> asks;
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (!games_[i].beside) asks.push_back({i, tag_of(i), !removed_away(i) && !no_downloads(i), !coming(i)});
  checks_.ask(std::move(asks), [](int i, const std::string& tag) { return sdlfe::games::check(upgrades::update::game_at(i), tag); });
}

// A game's release as a part of the bar: the file for this computer, its size from the releases list.
// Whether UPDATE runs game i's own Setup (BT-223): the linked copy is that Setup's install, in the folder the new
// version goes into, it doesn't say it updates itself, and the release has a Setup.
bool App::by_setup(int i) const {
  if (games_[i].source != kLinked || !setup_copy_[i] || (games_[i].known && games_[i].status.update >= rekit::kServedUpdate)) return false;
  return in_own_place(i) && sdlfe::games::setup_asset(upgrades::update::game_at(i), checks_[i].release);
}

// The linked copy is in the folder a new version would go into.
bool App::in_own_place(int i) const {
  std::error_code ec;
  const std::string at = new_place(i);
  if (games_[i].linked.empty() || at.empty() || !fs::is_directory(at, ec)) return false;
  for (fs::path p = fs::path(games_[i].linked).parent_path(); p.has_relative_path(); p = p.parent_path())
    if (fs::equivalent(p, at, ec)) return true;
  return false;
}

const upgrades::update::Asset* App::update_asset(int i) const {
  const upgrades::update::Game g = upgrades::update::game_at(i);
  return by_setup(i) ? sdlfe::games::setup_asset(g, checks_[i].release) : upgrades::update::game_asset(g, checks_[i].release, upgrades::update::this_platform());
}

job::Part App::game_part(int i, const char* words) const {
  using namespace upgrades::update;
  const Game g = game_at(i);
  const Asset* a = update_asset(i);
  return {std::string("game:") + game_info(g).key, words, a ? static_cast<uint64_t>(a->size) : 0};
}

// Its original files (the catalog's first source: its "size", its "note" or its host) and their setup.
void App::add_original_parts(int i, std::vector<job::Part>* parts) const {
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

void App::start_job(const std::string& name, std::vector<job::Part> parts) {
  std::string said;
  for (const job::Part& p : parts) said += (said.empty() ? "" : ", ") + p.key + (p.bytes ? " " + job::mb(p.bytes) : std::string());
  job_ = std::make_unique<job::Job>(name, std::move(parts)), ++job_count_;
  job_said_.clear(), job_logged_ms_ = 0;
  std::printf(REKIT_LOG "launcher: job: %s: %s (%s in all)\n", name.c_str(), said.c_str(), job::mb(job_->total()).c_str());
}

void App::job_drop(int i, const std::string& why) {
  if (!job_) return;
  const std::string key = upgrades::update::game_info(upgrades::update::game_at(i)).key;
  if (!job_->has("original:" + key)) return;
  job_->drop("original:" + key, why), job_->drop("setup:" + key, why);
  std::printf(REKIT_LOG "launcher: job: original:%s left out: %s (%s in all)\n", key.c_str(), why.c_str(), job::mb(job_->total()).c_str());
}

// The bar brought up to date from the work under way, each frame; logged as its part changes and once a second.
// Whether a CANCEL still stops something of the player's press: not one whose files go in or that goes on by itself, but
// what waits behind the first of those (BT-255).
bool App::can_cancel() const {
  const core::Job* j = work();
  return !j || j->can_stop() || (j->goes_in() && group_.group().any(core::Group::kWaiting));
}

void App::job_tick() {
  if (const bool in = work() && work()->goes_in(); in != goes_in_) goes_in_ = in, changed();
  if (!job_) return;
  const double now = static_cast<double>(SDL_GetTicks()) / 1000.0;
  if (!work()) {
    if (group_.needs_wait() || upd_box_ == kRunBox) return;
    const job::View v = job_->view(now);
    const std::string in = job::mb(job_->got());
    std::printf(REKIT_LOG "launcher: job: ended at %s of %s: %s | %s (%.3f)\n", in.substr(0, in.size() - 3).c_str(), job::mb(job_->total()).c_str(),
                v.line.c_str(), v.part.c_str(), v.fraction);
    job_.reset();
    return;
  }
  const own::Progress p = work()->progress();
  const int phase = work()->phase;
  if (work()->job_key == "launcher" && own_update_.newer()) job_->size("launcher", sdlfe::self_size(own_update_.newer()->release, o_.write_dir));
  if (phase == 1) job_->bytes(work()->job_key, work()->got, now);
  else if (phase == 2) job_->stage(work()->job_key, p.stage, 0, now);
  else if (phase == 3)
    job_->stage(work()->setup_key, p.stage, (p.fraction - sdlfe::games::kOriginalSetupFrom) / (1 - sdlfe::games::kOriginalSetupFrom), now);
  const job::View v = job_->view(now);
  const Uint64 ms = SDL_GetTicks();
  if (v.part != job_said_ || ms >= job_logged_ms_ + settings::get(settings::kProgressLogSeconds) * 1000) {
    std::printf(REKIT_LOG "launcher: job: %s | %s (%.3f)\n", v.line.c_str(), v.part.c_str(), v.fraction);
    job_said_ = v.part, job_logged_ms_ = ms;
  }
  check_cancel_at(phase);
}

void App::take_games_check() {
  const bool was = checks_.offline();
  if (!checks_.take([this](int i) { return tag_of(i); }, [this](int i, const upgrades::update::GameCheck& c) {
        keep_notes(i, c.notes, c.from_catalog);
        std::printf(REKIT_LOG "launcher: games: %s: %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key,
                    no_downloads(i) ? "not asked: its kept entry is not signed" : c.words.c_str());
      }))
    return;
  if (checks_.offline() != was) std::printf(REKIT_LOG "launcher: %s\n", was ? "online again: every game listed" : "offline: only the installed games listed");
  offline_words();
  if (screen_ == kMain) changed();
  recheck_done();
  check_game_install();
}

std::vector<int> App::game_updates() const {
  std::vector<int> out;
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (!games_[i].beside && games_[i].source != kNoCopy && checks_[i].kind == upgrades::update::GameCheck::kNewer) out.push_back(i);
  return out;
}

void App::recheck() {
  if (rechecking_ || work()) return;
  rechecking_ = true;
  start_catalog_fetch("CHECK FOR UPDATES");  // the list too, fresh (the owner, 2026-11-27)
  status_ = "Checking for updates...", status_good_ = true;
  if (!checks_.asking()) start_games_check();  // the start's own still out: its answer is this one's
  if (!own_update_.checking()) start_self_check();
  changed();
  recheck_done();
}

void App::recheck_done() {
  if (!rechecking_ || checks_.asking() || own_update_.checking()) return;
  rechecking_ = false;
  std::string games, unasked;
  for (int i : game_updates())
    games += (games.empty() ? "" : ", ") + std::string(upgrades::update::game_info(upgrades::update::game_at(i)).name) + " " +
             upgrades::update::game_version(checks_[i].release.tag);
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (!games_[i].beside && games_[i].source != kNoCopy && checks_[i].kind == upgrades::update::GameCheck::kFailed)
      unasked += (unasked.empty() ? "" : ", ") + std::string(upgrades::update::game_info(upgrades::update::game_at(i)).name);
  if (own_update_.failed()) unasked = unasked.empty() ? "the launcher" : "the launcher, " + unasked;
  if (own_update_.newer()) games += (games.empty() ? "the " + sdlfe::family::get().launcher + " " : ", the " + sdlfe::family::get().launcher + " ") + upgrades::update::plain_version(own_update_.newer()->release.tag);
  if (!games.empty()) status_ = "Ready to update: " + games + ".", status_good_ = true;
  else if (unasked.empty()) status_ = "Everything is up to date.", status_good_ = true;
  else status_ = "Couldn't check " + unasked + ". Check your connection and try again.", status_good_ = false;
  if (!own_update_.too_old().empty()) status_ += " " + own_update_.too_old();
  offline_words();  // offline with nothing installed: that, not "up to date"
  std::printf(REKIT_LOG "launcher: updates: %s\n", status_.c_str());
  if (screen_ != kMain || work() || upd_box_ != kNoBox) return;
  changed();  // the button: UPDATE ALL (N) or CHECK FOR UPDATES; nothing opens by itself
  if (std::exchange(upd_open_after_check_, false) && update_count() > 0) open_update_box();  // a shot's (updatebox)
}

int App::update_count() const { return static_cast<int>(game_updates().size()) + (own_update_.newer() ? 1 : 0); }

// UPDATE ALL (N) pressed: the box asks which. Each game with an update, ticked unless it is running; the launcher last.
void App::open_update_box() {
  using namespace upgrades::update;
  upd_rows_.clear();
  for (int i : game_updates()) {
    UpdateRow r;
    r.game = i, r.name = game_info(game_at(i)).name, r.from = game_version(tag_of(i)), r.to = game_version(checks_[i].release.tag);
    r.running = running(i), r.alone = by_setup(i) && setup_copy_[i].all_users, r.ticked = r.can_tick();
    upd_rows_.push_back(r);
  }
  if (own_update_.newer()) {
    UpdateRow r;
    r.name = sdlfe::family::get().launcher, r.from = sdlfe::own_version(), r.to = plain_version(own_update_.newer()->release.tag);
    r.from = r.from.substr(0, r.from.find('-'));  // a development build's "2.3.3-1-g2b9e90c53": its X.Y.Z
    upd_rows_.push_back(r);
  }
  if (upd_rows_.empty()) return recheck();
  upd_box_ = kAskBox, upd_launcher_go_ = false, group_.clear();
  for (const UpdateRow& r : upd_rows_)
    std::printf(REKIT_LOG "launcher: update all: %s %s%s\n", r.name.c_str(), r.to.c_str(), r.running ? " (running: can't be ticked)" : r.alone ? " (its Setup for all users asks for permission: can't be ticked)" : "");
  changed();
}

// The box's UPDATE ALL: the ticked ones on one bar, one after another (group_events).
void App::update_all_go() {
  if (upd_box_ != kAskBox || work()) return;
  std::vector<job::Part> parts;
  std::vector<int> games;
  for (const UpdateRow& r : upd_rows_) {
    if (!r.ticked || !r.can_tick()) continue;
    games.push_back(r.game);
    if (r.game >= 0) {
      parts.push_back(game_part(r.game, upgrades::update::game_info(upgrades::update::game_at(r.game)).name));
    } else if (own_update_.newer()) {
      parts.push_back({"launcher", "the launcher", sdlfe::self_size(own_update_.newer()->release, o_.write_dir)});
    }
  }
  if (parts.empty()) return;
  upd_box_ = kRunBox;
  if (parts.size() > 1 || parts[0].key != "launcher") start_job("Updates", std::move(parts));  // the launcher alone: its own (own_events)
  group_.begin(core::Group::kEach, games);
}

// What the press's group asks of the launcher. A row at work runs as its game's own UPDATE would (counted the same); one
// coming in the background already is waited for (BT-136).
core::GroupRun::On App::group_events() {
  using namespace upgrades::update;
  core::GroupRun::On on;
  on.leave = [this](int i) -> std::string {
    if (upd_box_ != kRunBox) return "";  // a DOWNLOAD's needs: each says itself why it can't be installed
    if (const core::LockGot alone = locks_->mend(game_key(i)); alone.refused) return alone.shared ? "it's running" : "another launcher is at it";
    return running(i) ? "it's running" : checks_[i].kind != GameCheck::kNewer ? "it's up to date already" : "";  // started or updated meanwhile
  };
  on.coming = [this](int i) {
    const core::Job* j = jobs_.updating(i);
    if (!j && answers_soon(i)) return core::GroupRun::kNow;  // its turn once it has answered
    return !j ? core::GroupRun::kNo : j->held ? core::GroupRun::kHeld : core::GroupRun::kNow;
  };
  on.is_in = [this](int i) {
    return std::any_of(upd_rows_.begin(), upd_rows_.end(), [&](const UpdateRow& r) { return r.game == i && r.to == game_version(tag_of(i)); });
  };
  on.start = [this](int i) {
    if (i != core::Group::kLauncher) install_game_now(i);
    else own_update_.install();
    if (work() && upd_box_ == kRunBox) changed();
    return work() != nullptr;
  };
  on.said = [this](const Item& i) {
    if (upd_box_ == kRunBox) update_row_said(i);
  };
  on.over = [this] {
    if (upd_box_ != kRunBox) return;
    upd_box_ = kEndBox;
    std::string said;
    for (const UpdateRow& r : upd_rows_) said += (said.empty() ? "" : "; ") + r.name + " " + r.to + ": " + update_words(r);
    std::printf(REKIT_LOG "launcher: update all: ended: %s\n", said.c_str());
    changed();
  };
  return on;
}

// UPDATE ALL's row at work, waited for or over: logged, and its part of the bar gone when it won't be filled.
void App::update_row_said(const Item& i) {
  using G = core::Group;
  const auto r = std::find_if(upd_rows_.begin(), upd_rows_.end(), [&](const UpdateRow& u) { return u.game == i.game; });
  if (r == upd_rows_.end()) return;
  const bool going = i.state == G::kWorking, waits = going && group_.background();
  std::printf(REKIT_LOG "launcher: update all: %s %s: %s\n", r->name.c_str(), r->to.c_str(), waits ? "updating in the background: waited for" : going ? "at work" : update_words(*r).c_str());
  if (waits) return changed();
  const std::string key = i.game < 0 ? std::string("launcher") : std::string("game:") + upgrades::update::game_info(upgrades::update::game_at(i.game)).key;
  if (going || !job_ || !job_->has(key)) return;
  if (i.state == G::kDone) job_->done(key);  // the background's update of it: no job of ours filled it
  else job_->drop(key, i.state == G::kCanceled ? "canceled" : i.words);
}

const core::Group::Item* App::row_item(const UpdateRow& r) const {
  for (const Item& i : group_.group().items())
    if (i.game == r.game) return &i;
  return nullptr;
}

// A row's words at its right end: what it waits for, its progress, how it ended.
std::string App::update_words(const UpdateRow& r) const {
  using G = core::Group;
  const Item* i = row_item(r);
  if (!i && upd_box_ == kAskBox) return r.running ? "running: close it to update" : r.alone ? "for all users: use its UPDATE" : r.game < 0 ? "last: it restarts" : "";
  if (!i) return r.running ? "skipped: it's running" : r.alone ? "for all users: use its UPDATE" : "left for now";
  switch (i->state) {
    case G::kWaiting: return upd_box_ == kEndBox ? "not yet: it restarts" : "waiting";
    case G::kWorking: {
      if (group_.background()) return "updating in the background";
      if (!work()) return "starting";
      const int phase = work()->phase;
      if (phase == 1) {  // the bytes in, of the release's file
        const upgrades::update::Asset* a = r.game < 0 ? nullptr : update_asset(r.game);
        const uint64_t size = r.game >= 0 ? (a ? a->size : 0) : own_update_.newer() ? sdlfe::self_size(own_update_.newer()->release, o_.write_dir) : 0;
        return size ? "downloading " + std::to_string(std::min<uint64_t>(99, work()->got * 100 / size)) + "%" : std::string("downloading");
      }
      if (r.game >= 0 && work()->by_itself && by_setup(r.game)) return "its own Setup updates it";
      return phase == 0 ? "starting" : phase == 3 ? "setting up" : "checking and installing";
    }
    case G::kDone: return "done";
    case G::kSkipped: return "skipped: " + i->words;
    case G::kCanceled: return "skipped: canceled";
    case G::kFailed: return "failed: " + i->words;
  }
  return "";
}

const char* App::update_kind(const UpdateRow& r) const {
  using G = core::Group;
  const Item* i = row_item(r);
  switch (i ? i->state : G::kSkipped) {
    case G::kDone: return "good";
    case G::kFailed: return "bad";
    case G::kWorking: return "going";
    case G::kWaiting: return "dim";
    default: return "gray";
  }
}

std::string App::game_words(int i) const {
  using C = upgrades::update::GameCheck;
  const C& c = checks_[i];
  if (coming(i)) return "Coming soon";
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
void App::install_game(int i) {
  using namespace upgrades::update;
  if (i < 0 || i >= upgrades::update::game_count() || work() || checks_[i].kind != GameCheck::kNewer) return;
  if (game_bin(i).empty() && ask_needs(i)) return;  // the games it needs first, asked (2.0.1)
  if (game_bin(i).empty()) return ask_place(i);     // a first install: where, asked (an UPDATE goes where it is)
  install_game_now(i);
}

// A DOWNLOAD whose game needs games not installed (2.0.1, "we're getting a lot of remake downloads"): the catalog's
// needs, each one the launcher can install (a release for this computer), asked once with how much may come, for
// players on metered connections. "Up to": a need's original files are counted unless its game files are known, and
// a copy its setup finds (a disc, an install) skips their download. The game's place is not asked: each goes into its
// usual folder. MW3_LAUNCHER_NEEDS_GO (checks): INSTALL ALL pressed.
std::vector<job::Part> App::needs_parts(const core::Needs& needs) const {
  using namespace upgrades::update;
  std::vector<job::Part> parts;
  for (int n : needs.missing) {
    parts.push_back(game_part(n, catalog_game(game_at(n)).name.c_str()));
    if (need_where(n).empty()) add_original_parts(n, &parts);
  }
  const int i = needs.game;
  if (needs.play) return parts;  // a card's GET <GAME>: its own game is there (its files come after, auto_original)
  parts.push_back(game_part(i, catalog_game(game_at(i)).name.c_str()));
  if (!games_[i].has_own) add_original_parts(i, &parts);
  return parts;
}

// 2026-11-28 (before, a need not installable at that moment was left out unsaid): a need whose check is still
// asking is waited for ("Checking Pirate's Moon...", asked again once it answers, the run loop), and one that cannot
// be installed now is named in the question with its reason, never left out unsaid.
bool App::ask_needs(int i, bool play) {
  using namespace upgrades::update;
  using GC = GameCheck;
  const CatalogGame& e = catalog_game(game_at(i));
  std::vector<core::Need> lacking;
  for (const std::string& key : e.needs) {
    Game g;
    if (!game_of_key(key, &g)) continue;
    const int n = static_cast<int>(g);
    if (n == i || games_[n].beside || !game_bin(n).empty()) continue;  // there already
    core::Need need{n, catalog_game(g).name, checks_[n].kind == GC::kAsking ? core::Need::kAsking : checks_[n].kind == GC::kNewer ? core::Need::kReady : core::Need::kCannot, ""};
    if (need.state == core::Need::kCannot) {  // offline, none for this computer: said in the question
      std::string w = checks_[n].kind == GC::kFailed && !coming(n) ? std::string("check the internet connection") : game_words(n);
      w = w.substr(0, w.find('\n'));
      if (!w.empty() && w.back() == ':') w.pop_back();
      if (!w.empty()) w[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(w[0])));
      std::printf(REKIT_LOG "launcher: needs: %s needs %s, which cannot be installed from here now (%s)\n", e.key.c_str(), key.c_str(), w.c_str());
      need.why = w;
    }
    lacking.push_back(std::move(need));
  }
  core::Needs needs = core::needs_of(i, e.name, play, lacking);
  if (!needs.waits.empty()) {
    needs_wait_ = i, needs_wait_play_ = play;
    status_ = "Checking " + needs.waits + "...", status_good_ = true;
    std::printf(REKIT_LOG "launcher: needs: %s waits for %s's check\n", e.key.c_str(), needs.waits.c_str());
    changed();
    return true;
  }
  needs_wait_ = -1;
  if (needs.none()) return false;
  uint64_t bytes = 0;  // up to this much downloaded: the packages, and original files not found yet
  for (const job::Part& p : needs_parts(needs)) bytes += p.bytes;
  needs.words = core::needs_words(needs, job::mb(bytes));
  std::printf(REKIT_LOG "launcher: needs: %s\n", needs.words.c_str());
  ask(std::move(needs)), status_.clear();
  changed();
  check_needs();
  return true;
}

// INSTALL ALL: the needs, then the game, each through install_game_now as its own DOWNLOAD (its package, then its
// original files when its setup finds none: get_original), one job for the bar. A failure or CANCEL stops the queue
// there; what is installed stays. A card's GET <GAME> (Needs::play): the needs alone, its own files after them
// (auto_original). Only needs that cannot come now (INSTALL ANYWAY): the game alone.
bool App::needs_asking(int i) {
  using namespace upgrades::update;
  for (const std::string& key : catalog_game(game_at(i)).needs) {
    Game g;
    if (!game_of_key(key, &g)) continue;
    const int n = static_cast<int>(g);
    if (n != i && !games_[n].beside && game_bin(n).empty() && checks_[n].kind == GameCheck::kAsking) return true;
  }
  return false;
}

void App::needs_go() {
  if (!asked<core::Needs>() || work()) return;
  const core::Needs needs = std::get<core::Needs>(std::exchange(asked_, {}));
  if (needs.missing.empty()) {
    screen_ = kMain;
    if (needs.play) return changed();
    return ask_place(needs.game);  // INSTALL ANYWAY: a first install on its own, its place asked as without needs
  }
  start_job(needs.name, needs_parts(needs));
  std::vector<int> games = needs.missing;
  if (!needs.play) games.push_back(needs.game);
  group_.begin(core::Group::kNeeded, games);
}

// A card's first INSTALL (2026-11-22): where the game goes, the folder shown with CHANGE FOLDER; its pilots,
// saves and settings stay in the user folder.
void App::ask_place(int i) {
  ask_where(core::Where::kGame, i, games_[i].place);
  check_place();
}

void App::ask_where(core::Where::What what, int i, const std::string& folder, const core::FilePicked& file) {
  ask(where_for(what, i, folder, file)), status_.clear();
  changed();
}

void App::fetch_files(int i) {
  original_state_changed(i), original_auto_ = true, original_no_.reset();
  if (get_original(i)) {
    if (by_name_ && screen_ == kConfirm) asked_ = {}, screen_ = kMain, changed();  // asked where: answered
    return;
  }
  original_auto_ = false, refusal_ = original_no_ ? original_no_->code : catalog_.start_waits() ? "busy" : "failed";
  if (original_no_) status_ = original_no_->words, status_good_ = false;
  if (screen_ == kConfirm) asked_ = {}, screen_ = kGamePage;  // asked where, and nothing to fetch after all: its page says why
  changed();
}

core::Where App::where_for(core::Where::What what, int i, const std::string& folder, const core::FilePicked& file) const {
  const upgrades::update::CatalogGame& e = upgrades::update::catalog_game(upgrades::update::game_at(i));
  core::Where w;
  w.what = what, w.game = i, w.folder = folder, w.picked = file;
  w.name = what != core::Where::kFiles ? e.name : e.files_title.empty() ? e.title : e.files_title;
  w.version = upgrades::update::game_version(checks_[i].release.tag), w.file = fs::u8path(file.path).filename().string();
  w.usual = games_[i].family, w.usual_why = games_[i].family_why, w.saves = sdlfe::family::get().saves_words;
  return w;
}

void App::install_game_now(int i, const std::optional<core::Where>& placed) {
  if (i < 0 || i >= upgrades::update::game_count() || work()) return;
  if (!began(installs_.install(i, placed))) return;
  screen_ = upd_box_ == kRunBox ? kMain : kWorking, changed();  // UPDATE ALL's: its box shows it
}

void App::install_file_go(core::FilePicked file, std::optional<core::Where> placed) {
  if (work() || file.path.empty()) return;
  if (file.game >= 0 && !placed) {  // BT-117: the page's LOCATE: its folder asked first
    ask_where(core::Where::kFromFile, file.game, games_[file.game].place, file);
    check_file_place();
    return;
  }
  asked_ = {};
  std::vector<std::string> folders;  // each game's L: the file says which game
  for (int i = 0; i < upgrades::update::game_count(); ++i) folders.push_back(games_[i].family);
  if (!began(installs_.install_file(file, placed, games_root_, std::move(folders)))) return;
  screen_ = kWorking, changed();
}

// A game as it is now, for core::Installs; -1: any, only its words.
core::About App::about(int i) {
  core::About a;
  a.stuck = work_stuck(i), a.saves = sdlfe::family::get().saves_words, a.games_root = games_root_;
  if (i < 0) return a;
  a.id = upgrades::update::game_at(i), a.key = upgrades::update::game_info(a.id).key, a.name = upgrades::update::game_info(a.id).name;
  a.root = game_root(i), a.place = new_place(i), a.in_place = in_own_place(i);
  if (by_setup(i)) a.setup = setup_copy_[i];
  a.newer = checks_[i].kind == upgrades::update::GameCheck::kNewer, a.release = checks_[i].release;
  a.args = status_args(i), a.repoint = repoint(i);
  return a;
}

// What core::Installs tells and asks the rest of the launcher.
core::InstallEvents App::install_events() {
  using upgrades::update::game_at;
  using upgrades::update::game_info;
  core::InstallEvents on;
  on.about = [this](int i) { return about(i); };
  on.running = [this](int i) { return running(i) ? std::optional<std::string>(runs_.name(i)) : std::nullopt; };
  on.comes_by_itself = [this](int i) { return jobs_.updating(i) != nullptr; };  // BT-136
  on.answer_needed = [this](int i) { ask_now(i); };
  on.files_will_change = [this](int i) -> std::function<bool(const own::ProgressFn&)> {
    const auto search = finder_.ends_first(i);
    const auto bg = jobs_.take(i);  // BT-174
    if (!bg) return search;
    auto_tried_[bg->game] = false;
    std::printf(REKIT_LOG "launcher: games: %s: its background update stopped\n", game_info(game_at(bg->game)).key);
    return [bg, search](const own::ProgressFn& f) { return bg->end_first(f) && (!search || search(f)); };
  };
  on.work_begins = [this](int i, bool update) {
    if (update && whats_new_.seen(o_.write_dir, game_key(i)).empty()) mark_seen(i);  // WHAT'S NEW lands after it
    if (job_ && job_->has(std::string("game:") + game_info(game_at(i)).key)) return;  // UPDATE ALL's
    std::vector<job::Part> parts{game_part(i, update ? "the update" : "the game")};  // its own press: the game, then its original files
    if (!update && !games_[i].has_own) add_original_parts(i, &parts);
    start_job(game_info(game_at(i)).name, std::move(parts));
  };
  on.keep = [this](const std::string& key, const std::string& value) { keep(key, value); };
  on.keep_entry = [this](const std::string& key) { save([dir = o_.write_dir, key = std::string(key)] { catalog::keep(dir, key); }); };
  on.look_again = [this](int i) { resolve_game(i, true); };
  on.install_ended = [this](const own::Result& r) { status_ = r.summary, status_good_ = r.ok || r.cancelled, status_code_ = {r.summary, r.code}, screen_ = kMain; };
  on.list_may_be_newer = [this] { start_catalog_fetch("an install or update"); };  // put in use once the work is done (catalog_waits_for)
  on.counted = [this](const core::Count& c) { counts_.update(counts_to(), c); };
  on.game_is_in = [this](const sdlfe::games::Done& d, const std::optional<core::Where>& placed, bool from_file, bool closing) { game_installed(d, placed, from_file, closing); };
  on.new_game_goes_on = [this](int i) { return get_original(i); };
  on.goes_on = [this](const own::Result& r) { changed(), group_.ended(r.ok, r.cancelled, r.summary, r.code); };
  on.file_checked = [this](const core::FilePicked& file, const sdlfe::games::FileCheck& check) { file_checked(file, check); };
  on.game_files_gone = [this](int i) {  // no longer named as the ones in use
    if (i == kMw3At) keep("install", "");
    if (i == kPmAt) keep("pm_install", ""), keep("install", "", pm_wd());
  };
  on.uninstall_ended = [this](int i, const own::Result& r) {  // the game's page again: what PLAY starts now (a linked copy, or nothing)
    if (r.ok) set_kept(i, "");
    status_ = r.summary, status_good_ = r.ok, page_confirm_ = false, screen_ = kGamePage;
    changed();
  };
  on.ended_by_itself = [this](int i, bool ok, const std::string& from, const std::string& version, const own::Result& r) {
    auto_failed_[i] = ok ? NotIn{} : NotIn{version, r.summary, r.code};
    if (!ok) return changed();
    came_in_.add(o_.write_dir, game_key(i), from, version);
    save([this] { came_in_.write(o_.write_dir); });
    if (by_name_) return changed();  // a page says it itself
    if (status_.empty() || status_good_) status_ = std::string(game_info(game_at(i)).name) + " is updated to " + version + ".", status_good_ = true;
    if (screen_ == kMain) changed();
  };
  return on;
}

// An older copy's move into L done or not (finish_move): said in the log; its game files moved, the game's install=
// (and the launcher's pm_install=) follow them.
void App::finish_move(int i, const sdlfe::games::Moved& m) {
  if (m.words.empty()) return;
  std::printf(REKIT_LOG "launcher: games: %s: %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, m.words.c_str());
}

// The older copy at `older` moved into L now, on this thread (a stop left it half done): never under an ask of its program.
void App::move_older(int i, const std::string& to, const std::string& older) {
  const bool ended = games_.hold(i).wait(kAskEndMs);
  games_.release(i);
  if (ended) finish_move(i, sdlfe::games::finish_move(to, upgrades::update::game_at(i), older, repoint(i)));
  else std::printf(REKIT_LOG "launcher: games: %s: not moved: %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, work_stuck(i).c_str());
}

std::string App::work_stuck(int i) const {
  return "Nothing was changed: " + (i >= 0 ? asked_name(i) : std::string("a game")) +
         " is still answering the launcher and could not be stopped. Try again later, or restart the computer.";
}

// The game's install= (MechWarrior 3's and Pirate's Moon's mw3.cfg, the launcher's pm_install=) following its game
// files carried into L, before the older copy goes.
sdlfe::games::Repoint App::repoint(int i) {
  std::vector<std::string> cfgs = {(fs::path(o_.write_dir) / sdlfe::family::get().settings_file).string()};
  if (i == kPmAt && !pm_wd().empty()) cfgs.push_back((fs::path(pm_wd()) / "mw3.cfg").string());
  return [cfgs, locks = locks_](const std::string& from, const std::string& to) {
    locks->save([=] {
      for (const std::string& c : cfgs) rekit::data_folder::retarget_config(c, {{from, to}});
    });
  };
}

// An installed game in use at once: its program, version and card.
void App::game_installed(const sdlfe::games::Done& d, const std::optional<core::Where>& placed, bool from_file, bool closing) {
  using namespace upgrades::update;
  const int i = static_cast<int>(d.game);
  original_state_changed(i);
  const std::string key = std::string("games_") + game_info(d.game).key;
  if (placed && placed->game == i) {  // a card's INSTALL (or LOCATE's file): its folder kept
    games_.set_place(i, placed->folder), keep(key, placed->folder);
  } else if (from_file && !games_[i].place.empty()) {  // INSTALL FROM A DOWNLOADED FILE: into the games folder, now the one in use
    games_.set_place(i, ""), keep(key, "");
  }
  GameCheck& c = checks_[i];
  std::string newest = tag_of(i), prog;  // the newest version known: the one that goes, what held it, what is out
  if (const std::string until = core::kept_until(kept_at_[i], newest); !until.empty()) newest = until;
  if ((c.kind == GameCheck::kNewer || c.kind == GameCheck::kUpToDate) && (newest.empty() || compare_game(c.release.tag, newest) > 0)) newest = c.release.tag;
  upgrades::update::InstalledGame record;
  const bool here = sdlfe::games::installed(game_root(i), d.game, &record, &prog);
  games_.set_installed(i, record, here ? prog : std::string());
  set_kept(i, from_file && games_[i].has_own ? core::kept_version(games_[i].own.tag, newest) : std::string());
  if (games_[i].has_own) save([dir = o_.write_dir, key = std::string(game_info(d.game).key)] { catalog::keep(dir, key); });  // its entry kept should a catalog drop it
  if (!d.moved.words.empty()) finish_move(i, d.moved);
  if (games_[i].has_own && sdlfe::games::copy_dir(game_root(i), d.game) == game_root(i)) {  // in its folder L (2026-11-28)
    sdlfe::games::record_family_root(game_root(i), o_.check);
  }
  if (closing) return;
  if (games_[i].beside) {
    status_ += " This package's own copy beside the launcher is still the one PLAY starts.";
  } else if (games_[i].has_own) {
    if (i == kMw3At) mw3_program_ = program_version(prog);
    if (i == kPmAt) pm_program_ = program_version(prog);
    if (i == kMw1At) find_mw1(), mw1_program_ = program_version(mw1_exe_);
    kit_ask(i, kFindCopy);
  }
  if ((c.kind == GameCheck::kNewer || c.kind == GameCheck::kUpToDate) && games_[i].has_own)  // an older one from a file: its UPDATE is back
    c.kind = compare_game(c.release.tag, games_[i].own.tag) > 0 ? GameCheck::kNewer : GameCheck::kUpToDate;
  if (const std::string kept = kept_line(i); !kept.empty() && auto_games() && !games_[i].beside && !by_setup(i)) status_ += " " + kept;
  std::printf(REKIT_LOG "launcher: games: %s now %s at %s\n", game_info(d.game).key, games_[i].own.tag.c_str(), prog.c_str());
}

// A game just installed whose catalog entry lists its original files (2026-11-26, docs/launcher.md, Games on demand)
// and whose status says it lacks them: they are fetched and handed to its own setup at once (the DOWNLOAD press is the
// player's say; no question), its progress and CANCEL on the work screen; or on its card when auto_original found
// them missing (2.3.0: an UPDATE, a linked copy, a game set up outside the launcher). False: nothing to do, or it cannot be
// (said in the log), and the launcher goes on as before.
bool App::get_original(int i) {
  using namespace upgrades::update;
  if (i < 0 || i >= game_count() || game_bin(i).empty()) return false;
  const CatalogGame& e = catalog_game(game_at(i));
  if (e.original.empty() && e.compact.empty()) return false;
  if (catalog_.start_waits()) {  // a cached catalog may still list sources the live one no longer does
    std::printf(REKIT_LOG "launcher: original: %s: not fetched yet: the start's catalog fetch has not finished\n", e.key.c_str());
    return false;
  }
  rekit::Status s;
  std::string why;
  if (by_name_ && !original_auto_ && !original_asked_ && !games_[i].fresh) {  // no page stands still while its program is asked: this goes on with the answer
    if (!games_.asking(i)) kit_ask(i);
    then_[i] = [this, i] {
      original_asked_ = true;
      const bool goes = get_original(i);
      original_asked_ = false;
      if (!goes) changed(), group_.ended(true, false, "");
    };
    return true;
  }
  if (games_.asking(i)) ask_now(i);  // just installed: the ask under way is the one it needs
  const bool just = games_[i].fresh || original_asked_;
  if ((original_auto_ || just) && games_[i].known) {
    s = games_[i].status;  // just read (auto_original): nothing asked on this thread, the window never waits
  } else if (just ? (why = games_[i].why, true) : !sdlfe::games::kit_status(game_bin(i), &s, status_args(i), 10, &why)) {
    std::printf(REKIT_LOG "launcher: original: %s: not fetched: its status did not answer (%s)\n", e.key.c_str(), why.c_str());
    return job_drop(i, e.name + " did not say whether it has its game files: GAME FILES on its page finds them"), false;
  }
  games_.set_status(i, s);  // kept: a game installed this run has its card follow it (GET GAME FILES)
  if (s.state != rekit::Status::kMissing) {  // ready, or some there (incomplete): its own GAME FILES, never replaced unasked
    std::printf(REKIT_LOG "launcher: original: %s: not fetched: it has its game files\n", e.key.c_str());
    return job_drop(i, e.name + " has its game files already: nothing more to download"), false;
  }
  if (s.setup < rekit::kServedSetup) {
    std::printf(REKIT_LOG "launcher: original: %s: not fetched: its setup is not one the launcher drives\n", e.key.c_str());
    return job_drop(i, e.name + " sets its game files up itself: GAME FILES on its page"), false;
  }
  const std::vector<CatalogGame::Original> sources = original_sources(e, s.version);
  if (sources.empty()) {
    std::printf(REKIT_LOG "launcher: original: %s: not fetched: its compact copies need a newer game than %s\n", e.key.c_str(), s.version.c_str());
    return job_drop(i, e.name + " needs updating before its game files can be downloaded"), false;
  }
  std::vector<core::LockHold> held;
  if (const auto no = jobs_.claim(i, core::Locks::kSetUp, &held)) {
    std::printf(REKIT_LOG "launcher: original: %s: not fetched: %s\n", e.key.c_str(), no->words.c_str());
    original_no_ = no;
    if (!original_auto_) refusal_ = no->code, status_ = no->words, status_good_ = false;
    return job_drop(i, "another launcher is at " + e.name), false;
  }
  std::printf(REKIT_LOG "launcher: original: %s: getting its original game files (%d sources: %d original, %d compact)%s\n", e.key.c_str(),
              static_cast<int>(sources.size()), static_cast<int>(e.original.size()), static_cast<int>(sources.size() - e.original.size()),
              original_auto_ ? ", on its card" : "");
  original_tried_[i] = true, original_failed_[i].clear();
  if (!job_ || !job_->has("original:" + e.key)) {  // not part of a DOWNLOAD's job: a bar of its own
    std::vector<job::Part> parts;
    add_original_parts(i, &parts);
    start_job(e.name, std::move(parts));
  }
  core::Job& job = jobs_.begin(core::Job::kOriginal, i);
  job.locks = std::move(held);
  auto done = std::make_shared<sdlfe::games::Done>();
  done->game = game_at(i);
  job.changed = [i](const own::Result& r) { return r.ok ? i : -1; };
  job.end = [this, i, done](const core::Job::Ended& e) { got_original(e, i, *done); };
  const std::string bin = game_bin(i), folder = games_[i].files_place.empty() ? games_[i].place : games_[i].files_place;  // BT-117: as asked
  const std::vector<std::string> more = status_args(i);
  job.job_key = "original:" + e.key, job.setup_key = "setup:" + e.key;
  core::Job* w = &job;
  const int search = settings::whole(settings::kSearchSeconds);  // the player's own copy looked for first, as FIND does
  const bool shared = s.setup >= sdlfe::games::kServedShared;  // only a game that says it answers --shared is asked it
  if (!shared) std::printf(REKIT_LOG "launcher: original: %s: --shared not asked: its setup (%d) does not serve it\n", e.key.c_str(), s.setup);
  sdlfe::games::expect_claim(folder);
  job.start("GETTING THE ORIGINAL GAME FILES", [done, bin, sources, more, folder, w, search, shared](const own::ProgressFn& f) {
    const upgrades::update::Game g = done->game;
    const sdlfe::games::Meter m = meter(w);
    *done = sdlfe::games::get_original(bin, sources, more, folder, [&](double x, const std::string& words) { return f(own::Progress{words, x, ""}); }, &m,
                                       search, shared);
    done->game = g;
    done->ok ? sdlfe::games::keep_claim(folder) : sdlfe::games::undo_claim(folder);
    own::Result res;
    res.ok = done->ok, res.cancelled = done->cancelled, res.summary = done->words, res.code = done->code;
    return res;
  });
  if (!original_auto_) screen_ = kWorking;
  changed();
  return true;
}

// The game the files screen is for: a kit game's, else MechWarrior 3's or Pirate's Moon's (-1: none).
int App::setup_game() const {
  if (screen_ != kSetupScreen) return -1;
  return kit_files() >= 0 ? kit_files() : from_files_ ? own_files_game() : -1;
}

// What stops a card's PLAY (2026-11-28, 2.3.0; docs/launcher.md, A blocked card): the games it needs (the catalog's
// order) not installed (GET <GAME>) or with no game files (SET UP <GAME>), then its own game files missing where the
// catalog lists a source or their download failed (GET GAME FILES). The first names the button; the tip lists all.
App::Blocked App::blocked(int i) {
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
    if (game_bin(n).empty() && !games_[n].beside) {
      missing.push_back(name);
      if (!b.id) b.id = kFixGet + n, b.label = "GET " + label;
    } else if (need_where(n).empty()) {
      missing.push_back(name + "'s game files");
      if (!b.id) b.id = kFixSetUp + n, b.label = "SET UP " + label;
    }
  }
  if (games_[i].known && games_[i].status.state == rekit::Status::kMissing && (can_fetch_original(i) || !original_failed_[i].empty())) {
    missing.push_back(i == kMw1At ? std::string("MechWarrior (1989)'s game files") : "its game files");
    if (!b.id) b.id = kFixFiles + i, b.label = "GET GAME FILES";
  }
  for (size_t k = 0; k < missing.size(); ++k) b.tip += (k ? ", " : "Missing: ") + missing[k];
  b.missing = std::move(missing);
  return b;
}

bool App::can_fetch_original(int i) const {
  using namespace upgrades::update;
  if (i < 0 || i >= game_count() || !games_[i].known) return false;
  const CatalogGame& e = catalog_game(game_at(i));
  return (!e.original.empty() || !e.compact.empty()) && games_[i].status.setup >= rekit::kServedSetup &&
         !original_sources(e, games_[i].status.version).empty();
}

void App::original_state_changed(int i) {
  if (i < 0) return;
  original_tried_[i] = false, original_failed_[i].clear();
}

// Run from the run loop when nothing else is going on: the first installed game whose status says its original files
// are missing and whose catalog lists a source gets them, on its card. A check run (hidden, a shot) only with
// MW3_LAUNCHER_AUTO_ORIGINAL=1 (checks) or a live check, so no other check fetches anything it did not ask for.
bool App::auto_original() {
  if (catalog_.start_waits()) return false;
  if (work() || wait_.on() || screen_ != kMain || picking() || wanted_ || box_open() || group_.needs_wait()) return false;
  if (o_.check && !sdlfe::family::sdl_env("LAUNCHER_AUTO_ORIGINAL") && !live_check()) return false;
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (original_tried_[i] || game_bin(i).empty() || running(i) || games_.asking(i) || !games_[i].known) continue;
    if (games_[i].status.state != rekit::Status::kMissing || !can_fetch_original(i)) continue;
    original_auto_ = true;
    std::printf(REKIT_LOG "launcher: original: %s: its game files are missing: fetched without a press\n",
                upgrades::update::game_info(upgrades::update::game_at(i)).key);
    if (get_original(i)) return true;
    original_auto_ = false, original_tried_[i] = true;
  }
  return false;
}

// Its original files in: in use as a PICK A FILE's would be. Not: the game installed as before, GAME FILES for them.
void App::got_original(const core::Job::Ended& e, int i, const sdlfe::games::Done& d) {
  using namespace upgrades::update;
  const own::Result& r = e.r;
  const std::string name = game_info(game_at(i)).name, key = game_info(game_at(i)).key;
  const std::string where = d.where;
  if (e.closing) {
    save_files_from(key, d.from, where);
    if (!where.empty() && i == kMw3At) save([dir = o_.write_dir, at = where] { own::save_install(dir, at); });
    if (!where.empty() && i == kPmAt) keep("pm_install", where);
    return;
  }
  screen_ = kMain;
  original_auto_ = false, original_panel_ = -1;
  if (!r.ok) {
    // Kept until the player acts or the next start (the card's GET GAME FILES opens its files screen with RETRY).
    std::string said = r.summary;  // plain words (get_original's failure_words, the kit's own); the details logged
    while (!said.empty() && (said.back() == '.' || said.back() == ' ')) said.pop_back();
    original_failed_[i] = r.cancelled ? "Getting the game files was canceled" : said;
    std::printf(REKIT_LOG "launcher: original: %s: not set up: %s\n", key.c_str(), r.summary.c_str());
    if (!said.empty()) said[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(said[0])));
    status_ = name + " is installed. " +
              (r.cancelled ? std::string("Getting its original game files was canceled") : "Its original game files could not be fetched: " + said) +
              ". GET GAME FILES on its card tries again, or finds your own copy.";
    status_good_ = r.cancelled, status_code_ = {status_, r.code};
    std::printf(REKIT_LOG "launcher: %s\n", status_.c_str());
  } else {
    std::printf(REKIT_LOG "launcher: original: %s: set up at %s\n", key.c_str(), where.c_str());
    save_files_from(key, d.from, where);
    status_ = r.summary.empty() ? name + "'s original game files are in." : r.summary, status_good_ = true;
    if (i == kMw3At && !where.empty()) {
      own::save_install(o_.write_dir, where), o_.cfg_install = where;
      find_install();
      if (install_.ok) return use_install(install_.dir, install_.version, status_), group_.ended(true, false, "");  // a DOWNLOAD's needs go on
    } else if (i == kPmAt && !where.empty()) {
      return use_pm(where, status_), group_.ended(true, false, "");
    }
  }
  changed();
  group_.ended(true, r.cancelled, "");  // the game itself is in; a CANCEL stops a DOWNLOAD's needs here (2.0.1)
}

// The line on a card fetching its game files: the step (its game's search names its own) and how far.
std::string App::original_line() {
  const own::Progress pr = work() ? work()->progress() : own::Progress();
  std::string w = pr.stage.empty() ? std::string("Getting its game files") : pr.stage;
  if (pr.fraction > 0) w += " \xc2\xb7 " + std::to_string(static_cast<int>(pr.fraction * 100 + 0.5)) + "%";
  return w;
}

// Matches: installed; no SHA256SUMS: asked; does not match: refused.
void App::file_checked(const core::FilePicked& file, const sdlfe::games::FileCheck& check) {
  using FC = sdlfe::games::FileCheck;
  if (check.kind == FC::kMatches) return install_file_go(file);
  if (check.kind == FC::kMismatch) {
    status_ = check.words, status_good_ = false, screen_ = kMain, refusal_ = "damaged";
    changed();
    return;
  }
  ask(core::UncheckedFile{check.words, file}), status_.clear();
  changed();
  check_install_anyway();
}

}  // namespace sdlfe::app
