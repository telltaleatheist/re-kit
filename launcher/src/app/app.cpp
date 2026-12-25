// App (app.h): its start, each turn, and its end; the catalog, its own update, the picks, CONTROLLERS and every press.
#include "app/parts.h"

#ifndef REKIT_LAUNCHER_VERSION
#define REKIT_LAUNCHER_VERSION ""
#endif

namespace sdlfe::app {

void App::stop() {
  // The checks' curls stopped before their threads are joined (checks_, own_update_), else a home that hangs held the
  // quit for its timeouts (lead 2026-11-23).
  sdlfe::stop_asking();
  catalog_.stop();  // its curl stopped above: at once
  if (fetch_) fetch_->stop();
  games_.close(1000);  // a status still being asked: its program stopped in moments, never waited for longer than this
  checks_.stop();
  own_update_.stop();
  if (core::Job* j = jobs_.now(core::Job::kOwnDownload)) j->stop();  // a picture never waits for it
}

// Each game's program and its --status first (b2): the asks run beside the fonts and the rest, and are waited for
// where the checks of MechWarrior 3's and Pirate's Moon's files were, so the first frame has every panel's lines.
void App::begin() {
  starting_ = true;
  if (locks_->folder() != o_.write_dir && !locks_->open(o_.write_dir)) {
    status_ = kMovingElsewhere, status_good_ = false, done_ = true;
    return void(std::printf(REKIT_LOG "launcher: %s\n", kMovingElsewhere));
  }
  resolve_games();
}

// Once a second: what another launcher or a command on this data folder did (core/locks.h), and what waited for one.
void App::look_at_others() {
  if (SDL_GetTicks() < others_at_) return;
  others_at_ = SDL_GetTicks() + 1000;
  bool draw = false;
  if (locks_->write_kept()) {
    std::printf(REKIT_LOG "launcher: locks: every game read again, with what was saved\n");
    for (int i = 0; i < upgrades::update::game_count(); ++i) others_did_.insert(i);
    status_ = "Your changes are saved.", status_good_ = true, kept_said_ = false, draw = true;
  } else if (locks_->saves_kept() && !std::exchange(kept_said_, true)) {
    status_ = "Your change is in use, but not saved yet: another launcher is busy with the settings. It is saved as soon as that one lets go.";
    std::printf(REKIT_LOG "launcher: %s\n", status_.c_str());
    status_good_ = false, draw = true;
  }
  for (const std::string& key : locks_->news())
    if (upgrades::update::Game g; upgrades::update::game_of_key(key, &g)) others_did_.insert(static_cast<int>(g));
  for (auto at = others_did_.begin(); at != others_did_.end();) {
    const int i = *at;
    if (const auto by = jobs_.elsewhere(i)) {  // at it now: read once it has ended
      std::printf(REKIT_LOG "launcher: games: %s: %s\n", game_key(i).c_str(), by->words.c_str());
    } else if (jobs_.changing(i) || running(i) || (work() && work()->game == i)) {
      ++at;
      continue;
    } else {
      std::printf(REKIT_LOG "launcher: games: %s: changed by another launcher: read again\n", game_key(i).c_str());
      read_places(i), mend_game(i), resolve_game(i, true);
    }
    draw = true, at = others_did_.erase(at);
  }
  if (draw) changed();
}

void App::save(std::function<void()> write) { locks_->save(std::move(write)); }

void App::keep(const std::string& key, const std::string& value, const std::string& in) {
  save([dir = in.empty() ? o_.write_dir : in, key, value] { own::save_config_value(dir, key, value); });
}

void App::mark_seen(int i) {
  save([this, key = game_key(i), tag = tag_of(i)] { whats_new_.mark_seen(o_.write_dir, key, tag); });
}

// In use at once, saved or not.
bool App::save_setting(settings::Id id, double value, std::vector<std::string>* lines) {
  const auto saved = std::make_shared<bool>(false);
  const auto said = std::make_shared<std::vector<std::string>>();
  if (locks_->save([=, dir = o_.write_dir] { *saved = settings::save(id, value, dir, said.get()); })) {
    *lines = *said;
  } else {
    std::vector<std::string> none;
    settings::save(id, value, "", &none);
    lines->push_back("another launcher has the settings: saved once it lets go"), *saved = true;
  }
  const bool ok = *saved;
  if (fetch_) fetch_->by_itself(settings::on(settings::kAutoUpdateLauncher));
  return ok;
}

void App::look(bool wait_for_all) {
  // Ours: MechWarrior 3 draws with Vulkan on Linux, this window does not; said here, before PLAY. A kit game that needs
  // it is asked about at its own PLAY (needs_vulkan).
  if (kMw3At >= 0) vulkan_ = vulkan_check();
  status_collect();
  find_install();
  looked_ns_ = SDL_GetTicksNS();
  find_pm();
  pm_refresh();
  find_mw1();
  if (mw1_remake_) ask_later(kMw1At);  // after the two it needs: asked with their copies (b5); the first frame does not wait for it
  if (wait_for_all) asks_wait();  // checks, shots: known
  // Each game's program's own version, read from its file (the package's
  // programs come from different tags: mw3 and this one from main's, mw3pm
  // from pm's).
  mw3_program_ = has(kMw3At) ? program_tag(kMw3At) : std::string();
  if (has(kPmAt)) pm_program_ = program_tag(kPmAt);
  if (mw1_remake_) mw1_program_ = program_tag(kMw1At);  // MechWarrior 1 Remake's, from a mw1-vX.Y.Z tag on mw1
  if (kMw3At >= 0) std::printf(REKIT_LOG "launcher: programs: MechWarrior 3 %s", mw3_program_.empty() ? "unknown" : mw3_program_.c_str());
  if (has(kPmAt)) std::printf(", Pirate's Moon %s", pm_program_.empty() ? "unknown" : pm_program_.c_str());
  if (mw1_remake_) std::printf(", MechWarrior 1 %s", mw1_program_.empty() ? "unknown" : mw1_program_.c_str());
  if (kMw3At >= 0) std::printf("\n");
  start_games_check();
  start_self_check();  // the launcher's own update, quietly (2026-11-23)
  list_pages(upgrades::update::active_catalog().launcher_pages);
  {  // the launcher's own update, counted here (the new one) once: the old one's note taken, whatever comes of it (2.1.0)
    core::Count c{"self", "launcher", "", "", "github"};
    bool github = false;
    const bool noted = sdlfe::take_update_note(o_.write_dir, &c.from, &c.to, &github);
    if (noted) {
      c.src = github ? "github" : "mirror";
      if (c.to == sdlfe::own_version()) counts_.own(c);
      else std::printf(REKIT_LOG "launcher: counts: an update note to %s, but this is %s: not sent\n", c.to.c_str(), sdlfe::own_version().c_str());
    }
    // Its own install, or an update put in place by hand (docs/launcher.md, Counts), from its version record.
    std::string last;
    switch (sdlfe::launcher_start(o_.write_dir, o_.launcher_seen, noted, sdlfe::own_version(), &last)) {
      case sdlfe::LauncherStart::kInstall: counts_.own({"install", "launcher", "", sdlfe::own_version(), "none"}); break;
      case sdlfe::LauncherStart::kHand: counts_.own({"update", "launcher", last, sdlfe::own_version(), "none", "hand"}); break;
      case sdlfe::LauncherStart::kNone: break;
    }
  }
  {  // the catalog: a player's start fetches on a thread, the list on screen meanwhile (a check run fetched first, but
     // MW3_CATALOG_START=late leaves it to this, as a player's start)
    const char* start = sdlfe::family::sdl_env("CATALOG_START");
    if ((!check_run_ && settings::on(settings::kCatalogAtStart)) || (start && std::strcmp(start, "late") == 0)) {
      start_catalog_fetch("the start");
      catalog_.begun_at_start();
    }
    else catalog_.next_at(SDL_GetTicks() + catalog_every_ms());
  }
  counts_start(!catalog_.asking());  // the catalog in use names its addresses now, or no fetch will come
}

// The first start's notes (no install= in mw3.cfg yet: PLAY saves one), on their own screen before the main one;
// logged on every start.
bool App::first_notes() {
  notes_refresh();
  return o_.cfg_install.empty() && !notes_.empty();
}

void App::answers() {
  games_.frame();
  asks_collect();
  settle();
}

void App::step() {
  if (!done_) finder_.frame(), controllers_.frame();
  if (!done_) jobs_.finish();  // closing: jobs_.close
  take_games_check();
  take_self_check();
  if (!done_) jobs_.finish(core::Job::kBackground), jobs_.finish(core::Job::kOwnDownload);
  group_.look();
  if (quit_box_ && !quit_loses_work()) close_quit_box("the work ended: the launcher stays open");
  if (quit_box_ && quit_by_itself_ != goes_on_by_itself()) {  // handed over (or UPDATE ALL's next) under the question
    std::printf(REKIT_LOG "launcher: quit: now: %s\n", quit_words().c_str());
    changed();
  }
  look_at_others();
  see_updates();
  auto_update_games();
  take_notes_ask();
  take_catalog();
  take_pages();
  job_tick();
  for (int i = 0; i < upgrades::update::game_count() && !work(); ++i) {  // an UPDATE that waited for its game's end
    if (answers_soon(i)) continue;
    switch (installs_.turn(i)) {
      case core::Installs::kNow: install_game(i); break;
      case core::Installs::kDropped: changed(); break;
      case core::Installs::kNotYet: break;
    }
  }
  if (needs_wait_ >= 0 && !work() && screen_ == kMain && !needs_asking(needs_wait_)) {  // a DOWNLOAD that waited for a need's check
    const int g = needs_wait_;
    needs_wait_ = -1;
    if (needs_wait_play_) ask_needs(g, true);
    else install_game(g);
  }
  auto_original();
  check_presses();
  settle();
  runs_.look();
  settle();
}

int App::idle_ms() const {
  constexpr int kSoon = 50, kLater = 1000;
  using J = core::Job;
  bool soon = done_ || jobs_.now() || jobs_.now(J::kBackground) || jobs_.now(J::kOwnDownload) || runs_.any() || checks_.asking() || rechecking_ ||
              own_update_.checking() || catalog_.asking() || (fetch_ && fetch_->asking()) || finder_.asking() || finder_.searching() || controllers_.asking() || screen_ == kControls ||
              notes_ask_ || !then_.empty() || (wanted_ && !still_open()) || picking() || needs_wait_ >= 0;
  for (int i = 0; i < upgrades::update::game_count() && !soon; ++i) soon = checking(i) || installs_.waits(i);
  const Uint64 now = SDL_GetTicks();
  return soon ? kSoon : others_at_ <= now ? 1 : std::min(kLater, static_cast<int>(others_at_ - now));
}

void App::leave(const std::function<void()>& waiting) {
  finder_.leave(), controllers_.leave(), jobs_.leave();
  settle();
  runs_.leave(waiting);  // quit while a game runs: it goes on, we stop watching, but not from under one in this AppImage
}

// MechWarrior 3's copy from its status (b2): the one it reports ready, offered (not taken) when its note says its
// search found it; the summary as check_install's.
void App::find_install() {
  if (kMw3At < 0) return;
  if (!status_for(kMw3At)) return find_install_older();
  install_ = {};
  const rekit::Status& s = games_[kMw3At].status;
  if (s.state != rekit::Status::kReady || s.where.empty()) {
    std::printf(REKIT_LOG "launcher: no MechWarrior 3 install found\n");
    return;
  }
  const std::string v = s.data.empty() ? "unknown" : s.data;
  install_ = {true, s.where, v, own::found_words(v, s.where, false), s.note == "found by the search, not set up yet"};
  if (install_.elsewhere) std::printf(REKIT_LOG "launcher: the game files at %s: offered to copy them in\n", s.where.c_str());
  std::printf(REKIT_LOG "launcher: %s\n", install_.summary.c_str());
}

// The older programs' path (b2, docs/launcher-split.md): mw3 without "setup": 1, or the game's own find screen.
// b6, the launcher alone: an older MechWarrior 3 (no "setup": 1) is not checked here. Its own status's copy when it
// says one is ready, else mw3.cfg's install=; its panel offers its UPDATE (older_game).
void App::find_install_older() {
  install_ = {};
  std::error_code ec;
  const rekit::Status& s = games_[kMw3At].status;
  std::string dir = games_[kMw3At].known && s.state == rekit::Status::kReady ? s.where : std::string();
  if (dir.empty() && !o_.cfg_install.empty() && fs::is_directory(o_.cfg_install, ec)) dir = o_.cfg_install;
  if (dir.empty()) {
    std::printf(REKIT_LOG "launcher: no MechWarrior 3 install found\n");
    return;
  }
  install_ = {true, dir, s.data, own::found_words(s.data, dir, false), false};
  std::printf(REKIT_LOG "launcher: MechWarrior 3 at %s (an older program: not checked)\n", dir.c_str());
}

// The launcher's own update asked at the start (2026-11-23), quietly: a thread, the main screen never waiting
// on it, nothing said on screen unless it is newer. A check run (hidden, or a shot) asks only a stand-in
// (MW3_UPDATE_API), never GitHub or git.owenmorgan.com, unless it is a live check (MW3_LIVE_CHECK); a shot with one
// asks first, so it is drawn.
void App::start_self_check() {
  if ((o_.hidden || !o_.shot.empty()) && !sdlfe::family::sdl_env("UPDATE_API") && !sdlfe::live_check()) {
    std::printf(REKIT_LOG "launcher: update check at the start: not asked in a check run\n");
    return;
  }
  if (!o_.shot.empty()) {
    own_update_.check_now(rechecking_);
    if (!rechecking_ && status_.empty()) status_ = own_update_.too_old(), status_good_ = true;
    return;
  }
  own_update_.check();
}

void App::take_self_check() {
  if (!own_update_.look(rechecking_)) return;
  if (!rechecking_ && status_.empty()) status_ = own_update_.too_old(), status_good_ = true;  // CHECK FOR UPDATES': in recheck_done
  if (screen_ == kMain) changed();
  recheck_done();
}

core::OwnUpdateWork App::own_work() {
  using W = core::OwnUpdateWork;
  W w;
  w.check = [] { return check_for_updates(REKIT_LAUNCHER_VERSION); };
  w.stage = [](const std::string& dir, const W::Release& r, const std::function<bool()>& go_on, std::string* words) { return sdlfe::stage_update(dir, r, go_on, words); };
  w.download = [](const std::string& data, const W::Release& r, const std::function<bool(double, uint64_t, bool)>& progress) {
    std::error_code ec;
    const std::string dir = (fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "update")).string();  // ours alone, never a settings folder
    const Downloaded d = download_update(r, dir, progress, data);
    return W::Got{d.ok, d.cancelled, d.github, d.path, d.words};
  };
  w.forget = [](const std::string& dir) { forget_download(dir); };
  w.install = [](const std::string& dir, const std::string& path) {
    const Installed in = install_update(path, true, dir);
    return W::In{in.ok, in.words, in.restart};
  };
  w.folder = [this] { return o_.write_dir; };
  w.too_old = [this](const W::Verdict& v, bool asked) { return sdlfe::too_old_said(o_.write_dir, v, asked); };
  w.taken_back = [](const W::Release& r) { return sdlfe::next_withdrawn(r); };
  w.cannot = [] { return sdlfe::mac_forbids(); };
  w.note = [this](const W::Release& r, bool github) {
    sdlfe::write_update_note(o_.write_dir, sdlfe::own_version(), upgrades::update::plain_version(r.tag), github);
  };
  w.start = [](const std::string& program) { return start_detached(program); };
  return w;
}

core::OwnUpdateEvents App::own_events() {
  core::OwnUpdateEvents on;
  on.may_stage = [this] {
    if (o_.write_dir.empty()) return false;
    if (!settings::on(settings::kAutoUpdateLauncher)) return std::printf(REKIT_LOG "launcher: update: not staged (update_launcher_automatically is off)\n"), false;
    return (!o_.hidden && o_.shot.empty()) || sdlfe::family::sdl_env("UPDATE_STAGE");  // checks: MW3_UPDATE_STAGE
  };
  on.staged = [this](bool ok, const std::string& words) {
    const std::string to = upgrades::update::plain_version(own_update_.newer() ? own_update_.newer()->release.tag : std::string());
    if (ok) {
      own_failed_ = {}, came_in_.add(o_.write_dir, "", own_version(), to);
      save([this] { came_in_.write(o_.write_dir); });
    } else {
      std::string why = words.rfind("not staged: ", 0) == 0 ? words.substr(12) : words;
      if (!why.empty()) why[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(why[0])));
      if (!why.empty() && why.back() != '.') why += '.';
      own_failed_ = {to, why};
    }
    changed();
  };
  on.begins = [this](const upgrades::update::Release& r) {
    log_update_notes(*own_update_.newer());
    if (job_ && job_->has("launcher")) return;
    start_job("The " + sdlfe::family::get().launcher, {{"launcher", "the launcher's update", sdlfe::self_size(r, o_.write_dir)}});
  };
  on.work_begins = [this] { screen_ = upd_box_ == kRunBox ? kMain : kWorking, changed(); };  // UPDATE ALL's: its box shows it
  on.ended = [this](const own::Result& r) {
    status_ = r.summary, status_good_ = r.ok || r.cancelled;
    if (upd_box_ == kRunBox) group_.ended(r.ok, r.cancelled, r.summary);  // UPDATE ALL's last: its row
    else screen_ = kMain, changed();
  };
  on.may_restart = [] { return !sdlfe::family::sdl_env("UPDATE_NO_RESTART"); };  // checks keep this launcher
  on.leave = [this](bool started) {
    if (started) done_ = true;
    else status_ = "Installed. Start the " + sdlfe::family::get().launcher + " again.";
  };
  return on;
}

// A catalog fetch on its thread (one at a time): at the start (a player's; the list on screen meanwhile), on CHECK
// FOR UPDATES, after an install or update, and every few hours. What it caches is put in use by take_catalog.
void App::start_catalog_fetch(const char* why) {
  bool allow_file = false;
  if (catalog_.asking() || here_.write_dir.empty() || !catalog::may_fetch(check_run_, &allow_file)) return;
  catalog_.next_at(SDL_GetTicks() + catalog_every_ms());
  std::printf(REKIT_LOG "launcher: catalog: fetched again (%s)\n", why);
  catalog_.begin([check_run = check_run_, h = here_, allow_file] {
    if (const char* d = check_run ? sdlfe::family::sdl_env("CATALOG_FETCH_DELAY_MS") : nullptr) SDL_Delay(static_cast<Uint32>(std::atoi(d)));  // checks: a slow fetch
    return catalog::fetch(h, allow_file);
  });
}

// What a newer catalog waits for before it is put in use: nothing installing, updating or setting up, the start's
// and CHECK FOR UPDATES' asks answered, the list on screen. Null: now.
const char* App::catalog_waits_for() const {
  if (work() || group_.needs_wait() || upd_box_ == kRunBox) return "an install, an update or a setup is running";
  if (checks_.asking()) return "the games' releases are being asked";
  if (screen_ != kMain) return "another screen is open";
  return nullptr;
}

void App::take_catalog() {
  catalog_.collect();
  if (catalog_.due(SDL_GetTicks())) start_catalog_fetch("every few hours");
  if (!catalog_.asking() && !catalog_.pending()) counts_start(true);  // the fetched catalog nothing newer: the one in use
  if (!catalog_.pending()) return;
  if (const char* w = catalog_waits_for()) {
    if (catalog_.waits(w)) std::printf(REKIT_LOG "launcher: catalog: a newer one waits: %s\n", w);
    return;
  }
  catalog_.used();
  const int before = upgrades::update::game_count();
  const bool applied = catalog::apply_newer(here_);
  counts_start(true);
  if (!applied) return;
  if (pages_) pages_->keys(upgrades::update::signing_keys());
  list_pages(upgrades::update::active_catalog().launcher_pages);
  if (own_update_.taken_back()) {  // BT-206: no longer offered; asked again
    if (upd_box_ == kAskBox) upd_box_ = kNoBox, upd_rows_.clear();
    if (!own_update_.checking()) start_self_check();
  }
  for (int i = before; i < upgrades::update::game_count(); ++i) {  // the new games looked up as at the start
    if (!o_.write_dir.empty()) read_places(i);
    games_.set_beside(i, i < static_cast<int>(o_.bins.size()) ? o_.bins[static_cast<size_t>(i)] : std::string());
    resolve_game(i, false);
  }
  start_games_check();  // every game's releases again (the new ones', and the homes may have changed)
  changed();
}

void App::use_pages(PagesFrom from) {
  const std::string dir = catalog::pages_dir(o_.write_dir), name = sdlfe::family::get().pages;
  const bool own_only = o_.own_pages || dir.empty() || name.empty();
  pages_ = std::make_unique<rekit::pages::Keeper>(rekit::pages::Keeper::Setup{dir, name, own_version(), from.interface_no, from.own, std::move(from.keys), own_only});
  if (o_.own_pages) std::printf(REKIT_LOG "launcher: pages: those it came with, for this start (--own-pages)\n");
  if (!own_only && ((!o_.hidden && o_.shot.empty()) || sdlfe::family::sdl_env("PAGES_FETCH")))  // checks: MW3_PAGES_FETCH
    fetch_ = std::make_unique<rekit::pages::Fetch>(pages_.get(), settings::on(settings::kAutoUpdateLauncher), std::move(from.get));
}

void App::pages_up(size_t n) {
  pages_->up(n);
  std::printf(REKIT_LOG "launcher: %s\n", pages_said().c_str());
  changed();
}

void App::pages_passed(size_t n, const std::string& code, const std::string& words) {
  pages_->passed(n, code, words);
  std::printf(REKIT_LOG "launcher: its pages %zu didn't come up, the next are tried (%s: %s)\n", n + 1, code.c_str(), words.c_str());
  changed();
}

void App::list_pages(std::vector<rekit::LauncherPages> entries) {
  if (fetch_) fetch_->list(std::move(entries));
}

bool App::ask_pages() {
  if (!fetch_ || !fetch_->ask()) return false;
  status_.clear(), state_said_.clear();  // the same answer as last time is said again
  return pages_asked_ = true, changed(), true;
}

void App::take_pages() {
  if (!fetch_ || done_) return;
  auto ended = fetch_->tick(SDL_GetTicks());
  if (!ended && pages_asked_ && !fetch_->asking()) ended.emplace();  // stopped: the data folder moves, or they were taken back
  if (!ended) return;
  for (const std::string& l : ended->lines) std::printf(REKIT_LOG "launcher: %s\n", l.c_str());
  if (std::exchange(pages_asked_, false)) {
    status_ = ended->came ? "The launcher's new screens are here. You see them the next time it starts." : "The launcher's new screens couldn't be downloaded. Try again later.";
    status_good_ = ended->came;
  }
  changed();
}

// Where a count or a report goes now (core/counts.h).
core::CountsTo App::counts_to() const {
  const upgrades::update::Catalog& c = upgrades::update::active_catalog();
  const auto env = [](const char* name) { const char* v = sdlfe::family::sdl_env(name); return std::string(v ? v : ""); };
  return {settings::on(settings::kSendUpdateCounts), c.counts, c.report, env("COUNTS_TO"), env("REPORT_TO"), check_run_, o_.write_dir};
}

// A game as the report names it: its version is its tag without the catalog's prefix ("pm-v1.4.0" is 1.4.0).
report::Game App::report_game(int i) const {
  const std::string tag = tag_of(i);
  const std::string& pre = upgrades::update::catalog_game(upgrades::update::game_at(i)).tag_prefix;
  return {upgrades::update::game_info(upgrades::update::game_at(i)).key,
          !pre.empty() && tag.rfind(pre, 0) == 0 ? tag.substr(pre.size()) : upgrades::update::plain_version(tag)};
}

void App::counts_start(bool final) {
  if (!counts_.start_waits()) return;
  std::vector<report::Game> games;
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (!tag_of(i).empty()) games.push_back(report_game(i));
  counts_.start(counts_to(), games, final);
}

// Offline with nothing installed: the one thing the player can do, said (2026-11-27). Back online, it goes.
void App::offline_words() {
  static const char* const kOffline =
      "Can't connect to the internet, and no game is installed yet.\n\nCheck your connection or firewall, then press CHECK FOR UPDATES to try again.";
  bool installed = false;
  for (int i = 0; i < upgrades::update::game_count(); ++i) installed = installed || !game_bin(i).empty();
  const std::string was = empty_words_;
  empty_words_ = checks_.offline() && !installed ? kOffline : "";
  if (empty_words_ != was && !empty_words_.empty()) std::printf(REKIT_LOG "launcher: %s\n", kOffline);
  if (checks_.offline() && !installed && status_.rfind("Couldn't check", 0) == 0) status_.clear();  // said once, in the middle
  static const char* const kLine = "Can't connect to the internet. Check your connection or firewall, then press CHECK FOR UPDATES to try again.";
  if (!empty_words_.empty() && !shown_games().empty()) status_ = kLine, status_good_ = false;  // the list has a coming game: no middle
  else if (status_ == kLine) status_.clear();
}

std::optional<state::Question> App::confirm_question() const {
  if (screen_ != kConfirm) return {};
  const auto* w = std::get_if<core::Where>(&asked_);  // its version and usual folder as they are now
  std::optional<state::Question> q = core::question_of(w ? core::Open(where_for(w->what, w->game, w->folder, w->picked)) : asked_);
  if (q && !w && !shot_ask_.empty()) q->lines = {shot_ask_};
  return q;
}

// BACK, or Escape, on the confirm screen: nothing is done, and the screen the question came from.
void App::ask_back() {
  if (asked<core::RemoveOldData>()) return activate(kKeepOld);
  const core::Open was = std::exchange(asked_, {});
  const auto* w = std::get_if<core::Where>(&was);
  if (std::holds_alternative<core::UncheckedFile>(was)) status_.clear();
  if (w && w->what != core::Where::kGame && page_game_ >= 0) return open_game_page(page_game_);  // its page asked
  screen_ = std::holds_alternative<core::MoveData>(was)  ? kDataScreen
            : std::holds_alternative<core::NoMusic>(was) ? (disc_back_ == kSetupScreen ? kSetupScreen : kNotes)
            : std::holds_alternative<core::UseFiles>(was) ? kSetupScreen
                                                          : kMain;
  changed();
}

// BT-136 (docs/launcher.md, Updates on their own): each installed game of the launcher's own with a newer release,
// one at a time, in the background; a copy elsewhere (an older launcher's, to be moved) keeps its UPDATE button.
void App::auto_update_games() {
  using namespace upgrades::update;
  jobs_.give([this](int i) { return running(i); }, [this](int i) { return wait_.game() == i || finder_.at_work(i) || controllers_.at_work(i); });
  if (jobs_.now(core::Job::kBackground) || SDL_GetTicks() < auto_at_) return;
  if (!auto_games() || work()) return;
  for (int i = 0; i < game_count(); ++i) {
    if (auto_tried_[i]) continue;
    if (const auto by_hand = needs_player(i)) {
      if (by_hand->code == std::string("kept_version")) {  // not for good: a version after it may be found while this is open
        if (std::exchange(held_logged_[i], true)) continue;
      } else {
        auto_tried_[i] = true;
      }
      std::printf(REKIT_LOG "launcher: games: %s: not updated in the background: %s\n", game_info(game_at(i)).key, by_hand->log.c_str());
      continue;
    }
    if (checks_[i].kind != GameCheck::kNewer || games_[i].source != kOwnCopy || !games_[i].has_own || checking(i)) continue;
    const Game g = game_at(i);
    auto_tried_[i] = true;
    const core::Started s = installs_.update_by_itself(i);
    if (s.job) return;
    if (s.refused && s.refused->code == "busy_elsewhere") {  // its turn again later
      std::printf(REKIT_LOG "launcher: games: %s: not updated in the background yet: %s\n", game_info(g).key, s.refused->words.c_str());
      return auto_tried_[i] = false, void(auto_at_ = SDL_GetTicks() + 30000);
    }
  }
}

bool App::auto_games() const {
  if (!settings::on(settings::kAutoUpdateGames) || o_.write_dir.empty()) return false;
  return (!o_.hidden && o_.shot.empty()) || sdlfe::family::sdl_env("GAMES_AUTO_UPDATE");  // checks: MW3_GAMES_AUTO_UPDATE
}

void App::set_kept(int i, const std::string& kept) {
  if (kept_at_[i] == kept) return;
  kept_at_[i] = kept, held_logged_[i] = false, auto_tried_[i] = auto_tried_[i] && kept.empty();
  keep(std::string("kept_") + game_key(i), kept);
}

// The same on its install's line and as its quiet job (docs/plan-launcher-pages.md, Updates by themselves).
std::string App::kept_line(int i) const {
  const std::string until = core::kept_until(kept_at_[i], tag_of(i));
  if (until.empty() || (checks_[i].kind == upgrades::update::GameCheck::kNewer && upgrades::update::compare_game(checks_[i].release.tag, until) > 0)) return {};
  return "It stays at this version until you press UPDATE or a version after " + until + " comes out.";
}

std::optional<App::ByHand> App::needs_player(int i) const {
  if (checks_[i].kind != upgrades::update::GameCheck::kNewer || checking(i)) return {};
  if (by_setup(i)) {
    if (setup_copy_[i].all_users)
      return ByHand{"needs_permission", "It is installed for all users, so its update needs your permission.", "its own Setup updates it and asks for Windows' permission, with its UPDATE"};
    return ByHand{"needs_player", "It has a Setup of its own, which has to run to update it.", "its own Setup updates it, with its UPDATE"};
  }
  if (games_[i].source == kLinked) return ByHand{"needs_player", "It is a copy you linked, so nothing is changed in it unless you say so.", "a linked copy, with its UPDATE"};
  if (games_[i].source != kOwnCopy || !games_[i].has_own) return {};
  if (const std::string kept = kept_line(i); !kept.empty()) return ByHand{"kept_version", kept, "the player installed this version (" + upgrades::update::game_version(tag_of(i)) + ") from a file, with its UPDATE"};
  const std::string root = new_place(i);
  if (root.empty() || sdlfe::games::copy_dir(game_root(i), upgrades::update::game_at(i)) != root)  // a move first: its UPDATE does that
    return ByHand{"needs_player", "Its files move into the games folder with this update.", "its copy moves into " + root + " with its UPDATE"};
  return {};
}

std::optional<App::ByHand> App::own_needs_player() const {
  std::string why;
  if (sdlfe::auto_way(&why) != sdlfe::AutoWay::kNoWay) return {};
#if defined(_WIN32)
  if (const char* scope = sdlfe::registered_scope(); scope && std::string(scope) != "/CURRENTUSER")
    return ByHand{"needs_permission", "It is installed for all users, so its update needs your permission.", why};
#endif
  if (!own_update_.cannot().empty()) return ByHand{"needs_player", "macOS doesn't let it be changed. UPDATE says what to do.", why};  // one line; UPDATE has the rest
  return ByHand{"needs_player", "It can't be updated by itself where it is.", why};
}

void App::see_updates() {
  if (!std::exchange(shown_, false)) return;
  bool any = false;
  for (const auto& [key, one] : core::CameIn::All(came_in_.all(o_.write_dir)))
    if (!key.empty() || one.to == own_version()) any = came_in_.see(o_.write_dir, key) || any;
  if (any) save([this] { came_in_.write(o_.write_dir); });
}

bool App::began(const core::Started& s) {
  const std::string words = s.refused ? s.refused->words : s.held;
  if (s.refused) refusal_ = s.refused->code;
  if (wanted_) wanted_->held = !s.held.empty();
  if (!words.empty()) status_ = words, status_good_ = !s.refused || s.refused->good, changed();
  return s.job != 0;
}

// MW1's card (docs/launcher.md, The cards): MechWarrior 1 Remake's `mw1` beside ours. Its MechWarrior (1989) is its
// own setup's (b5: its status's where, the launcher's screens through its served setup); an older Remake's is
// mw3.cfg's mw1_game=, taken as it is (the launcher's own finder went with the raw port, b5). Its status is asked with
// MechWarrior 3's and Pirate's Moon's copies, so it is asked after they are found.
void App::find_mw1() {
  mw1_remake_ = has(kMw1At);
  if (!mw1_remake_) return;
  mw1_exe_ = game_bin(kMw1At);
  std::printf(REKIT_LOG "launcher: MechWarrior 1 at %s\n", mw1_exe_.c_str());
}

void App::mw1_follow() { mw1_game_ = mw1_served() ? (kit_set_up(kMw1At) ? games_[kMw1At].status.where : std::string()) : o_.cfg_mw1_game; }

// Pirate's Moon: its folder as last picked, while it still holds the game;
// else the places it may be installed (sdlfe::install_candidates: its
// registry key, the usual folders, Wine, Proton and Lutris prefixes, the
// Mac's bottles), each read by map_source so an MW3 folder is never taken,
// the one found saved to mw3.cfg as pm_install= (docs/launcher.md).
// Pirate's Moon's copy from its status (b2), as find_pm_older took it: the one ready, offered when its search found it;
// mw3.cfg's pm_install= follows ours. A copy only pm_install= names (mw3pm's own mw3.cfg says nothing of it) is still
// looked at as before.
void App::find_pm() {
  if (!has(kPmAt)) return;
  const rekit::Status& s = games_[kPmAt].status;
  const bool ready = s.state == rekit::Status::kReady && !s.where.empty();
  if (!status_for(kPmAt) || (!ready && !o_.cfg_pm_install.empty())) return find_pm_older();
  pm_found_.clear();
  if (!ready) {
    std::printf(REKIT_LOG "launcher: no Pirate's Moon install found\n");
    return;
  }
  if (s.note == "found by the search, not set up yet") {
    pm_found_ = s.where;
    std::printf(REKIT_LOG "launcher: Pirate's Moon found at %s: offered, not taken\n", s.where.c_str());
    return;
  }
  pm_dir_ = s.where;
  std::error_code ec;
  if (o_.cfg_pm_install.empty() || !fs::equivalent(o_.cfg_pm_install, s.where, ec)) {
    if (!o_.cfg_pm_install.empty())
      std::printf(REKIT_LOG "launcher: Pirate's Moon in our folder %s, not %s: ours in use\n", s.where.c_str(), o_.cfg_pm_install.c_str());
    keep("pm_install", s.where);
  }
  std::printf(REKIT_LOG "launcher: Pirate's Moon at %s: ready\n", pm_dir_.c_str());
}

// b6, the launcher alone: an older Pirate's Moon (no "setup": 1), or a served one that names none while mw3.cfg's
// pm_install= does: its status's copy when ready, else pm_install=, not checked here.
void App::find_pm_older() {
  pm_found_.clear();
  std::error_code ec;
  const rekit::Status& s = games_[kPmAt].status;
  std::string dir = games_[kPmAt].known && s.state == rekit::Status::kReady ? s.where : std::string();
  // Our own copy first (2026-11-24, issue #10's rule): one in Pirate's Moon's own folder over an older pm_install=.
  const std::string ours = (fs::path(pm_wd()) / "install").string();
  if (dir.empty() && !own::any_case(ours, "Mech3.exe").empty()) {
    dir = ours;
    if (!o_.cfg_pm_install.empty() && !fs::equivalent(o_.cfg_pm_install, ours, ec))
      std::printf(REKIT_LOG "launcher: Pirate's Moon in our folder %s, not %s: ours in use\n", ours.c_str(), o_.cfg_pm_install.c_str());
    if (o_.cfg_pm_install.empty() || !fs::equivalent(o_.cfg_pm_install, ours, ec))
      keep("pm_install", ours);
  }
  if (dir.empty() && !o_.cfg_pm_install.empty() && fs::is_directory(o_.cfg_pm_install, ec)) dir = o_.cfg_pm_install;
  if (dir.empty()) {
    std::printf(REKIT_LOG "launcher: no Pirate's Moon install found\n");
    return;
  }
  pm_dir_ = dir;
  std::printf(REKIT_LOG "launcher: Pirate's Moon at %s (not checked here)\n", pm_dir_.c_str());
}

std::string App::output_file(int i, const char* end) const {
  std::error_code ec;
  const fs::path dir = !o_.write_dir.empty() ? fs::path(o_.write_dir) : fs::temp_directory_path(ec);
  return (dir / (std::string(upgrades::update::game_info(upgrades::update::game_at(i)).key) + end)).string();
}

void App::told(const std::optional<core::Refused>& no) {
  if (!no) return;
  refusal_ = no->code;
  if (no->code == "too_old") return older_game(own_files_game());  // b6: only a game that serves its setup
  if (!no->words.empty()) status_ = no->words, status_good_ = no->good, std::printf(REKIT_LOG "launcher: %s\n", status_.c_str());
  changed();
}

// The games the main screen shows, in the catalog's order: a removed one only while it is installed (b7), offline the
// installed ones and those coming, a coming_soon one with panel_before_release false once a release is found or it is
// installed.
std::vector<int> App::shown_games() const {
  std::vector<int> out;
  for (const upgrades::update::CatalogGame& e : upgrades::update::active_catalog().games) {
    upgrades::update::Game g;
    if (!upgrades::update::game_of_key(e.key, &g)) continue;
    const int i = static_cast<int>(g);
    if (coming(i) ? !e.panel_before_release : game_bin(i).empty() && (checks_.offline() || e.state == upgrades::update::CatalogGame::kRemoved)) continue;
    out.push_back(i);
  }
  return out;
}

std::string App::featured_game() const {
  std::vector<std::string> shown;
  for (const int i : shown_games()) shown.push_back(upgrades::update::catalog_game(upgrades::update::game_at(i)).key);
  return upgrades::update::featured_key(upgrades::update::active_catalog().featured, upgrades::update::today_date(), shown);
}

bool App::featured_new(const std::string& key) {  // one with an end date is a new release
  for (const auto& f : upgrades::update::active_catalog().featured)
    if (f.key == key) return !f.until.empty();
  return false;
}

// The game a screen sets up (its place), its full title in
// the header (2026-11-22); -1 the launcher's own (the cards, its update, a download picked before it is read).
int App::header_game() const {
  switch (screen_) {
    case kMain:
    case kGamePage: return page_game_;
    case kControls: return controllers_.game();
    case kConfirm:
      if (asked<core::Graphics>() || asked<core::UncheckedFile>()) return -1;  // a download checked, its game not known yet
      if (const auto* w = asked<core::Where>()) return w->game;
      if (const auto* n = asked<core::Needs>()) return n->game;
      if (asked<core::NoMusic>()) return own_files_game();
      break;
    case kWorking:
      if (!work()) break;
      switch (work()->kind) {
        case core::Job::kUpdateDownload:
        case core::Job::kGameFileCheck: return -1;
        case core::Job::kGameInstall:
        case core::Job::kUninstall: return work()->game;
        default: break;
      }
      break;
    default: break;
  }
  return files_game();
}

// A picked path: what the button that asked does with it.
void App::picked(int what, const std::string& path) {
  if (wanted_) wanted_->picks = false;
  // Before Windows 10 1903 such a name cannot be used (docs/program.md, Names on Windows).
  if (!own::narrow_paths_utf8() && !std::all_of(path.begin(), path.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) {
    status_ = "This version of Windows needs a folder with plain English letters in its name.", status_good_ = false, refusal_ = "bad_input";
    changed();
    return;
  }
  if (what == kGameLink) return link_picked(path);
  if (what == kGameLocate) {  // BT-117: a release's file is installed (into a folder asked for), anything else linked
    if (!release_file(path)) return link_picked(path);
  }
  if (what == kInstallFile || what == kGameLocate) {  // its SHA256SUMS line looked for on the worker (the file may be large)
    if (!began(installs_.check_file({path, "", what == kGameLocate || by_name_ ? page_game_ : -1}))) return;
    screen_ = kWorking, changed();
    return;
  }
  if (what == kInstallTo) {  // CHANGE FOLDER: the game's own folder in it
    auto* where = std::get_if<core::Where>(&asked_);
    const int game = where ? where->game : files_game();
    if (game < 0) return changed();
    const std::string dir = fs::path(sdlfe::games::game_folder_in(path, upgrades::update::game_at(game))).make_preferred().string();
    std::printf(REKIT_LOG "launcher: %s goes into %s\n", upgrades::update::game_info(upgrades::update::game_at(game)).name, dir.c_str());
    if (where) where->folder = dir;
    else if (auto* files = std::get_if<core::UseFiles>(&asked_)) finder_.set_folder(dir), files_into_changed(files);
    status_.clear(), folder_changed();
    return changed();
  }
  if (what == kDataPick)
    return ask_move(rekit::data_folder::destination(path, files_usual(), files_pm_ ? "Pirate's Moon Data" : "MechWarrior 3 Data"));
  if (what == kPoint && kit_files() >= 0) return told(finder_.pick(path));  // the game knows what a pick is
  if (what == kPoint) return look_at(path);  // b6: the game's --look takes any pick, as a kit game's does
  if (what == kAddDisc) return add_disc(path);
  changed();
}

// Every version after this one up to the newest, newest first, in the log as its update begins (2.2.0).
void App::log_update_notes(const upgrades::update::Verdict& v) {
  using namespace upgrades::update;
  std::vector<Notes> show = notes_to_show(v.notes, REKIT_LAUNCHER_VERSION, v.release.tag);
  if (show.empty()) show.push_back({v.release.tag, v.release.notes});
  const auto say = [this](const std::string& line) {
    for (const std::string& w : wrapped(line)) std::printf(REKIT_LOG "launcher: update notes: %s\n", w.c_str());
  };
  for (const Notes& n : show) {
    if (show.size() > 1) say("VERSION " + plain_version(n.tag));
    for (const NoteLine& l : whats_new_lines(n.text)) say(l.text);
  }
}

// Ours (docs/linux.md, Vulkan): the game cannot draw without Vulkan on Linux; this screen says what
// to install. TRY AGAIN checks again (the packages installed meanwhile), BACK to the main screen.
void App::show_vulkan(const std::string& game) {
  const std::string help = vulkan_help(vulkan_, game);
  std::printf(REKIT_LOG "launcher: %s\n", help.c_str());
  ask(core::Graphics{game, help}), changed();
}

// Work a quit stops: what the player pressed for, or a game's original files on its card. A look at a pick changes
// nothing; the old copy's removal ends before we do; the launcher's own update restarts it.
bool App::quit_loses_work() const {
  if (work() && work()->kind == core::Job::kUpdateDownload) return false;
  if (upd_box_ == kRunBox) return true;
  if (!work()) return false;
  switch (work()->kind) {
    case core::Job::kOther:
    case core::Job::kLook:
    case core::Job::kKitLook:
    case core::Job::kRemoveData: return false;
    default: return true;
  }
}

bool App::goes_on_by_itself() const { return work() && work()->by_itself; }

void App::ask_quit(const char* how) {
  if (quit_box_) return void(std::printf(REKIT_LOG "launcher: quit: %s: asked already\n", how));
  if (!quit_loses_work()) return void(done_ = true);
  end_wait(0);
  quit_opens(), quit_box_ = true;
  std::printf(REKIT_LOG "launcher: quit: %s: asked: %s\n", how, quit_words().c_str());
  changed();
  quit_asked();
}

void App::close_quit_box(const char* why) {
  quit_box_ = false;
  std::printf(REKIT_LOG "launcher: quit: %s\n", why);
  changed();
}

// What stops, and what is left then (each work's own cancel).
std::string App::quit_words() {
  const auto name = [](int i) { return i >= 0 ? std::string(upgrades::update::game_info(upgrades::update::game_at(i)).name) : std::string("The game"); };
  if (goes_on_by_itself()) {
    if (work()->kind == core::Job::kUninstall) return name(work()->game) + " is almost uninstalled. You can quit now: the rest finishes by itself.";
    const bool setup = work()->game >= 0 && by_setup(work()->game);
    const bool more = upd_box_ == kRunBox && group_.group().any(core::Group::kWaiting);
    return name(work()->game) + (setup ? "'s own Setup is updating it. " : "'s update is almost done. ") + (more ? "If you quit now, it finishes by itself, and what is not updated yet keeps the version it has." : "You can quit now: it finishes by itself.");
  }
  if (upd_box_ == kRunBox) return "Your updates are still being installed. If you quit now, the one at work stops, and what is not updated yet keeps the version it has.";
  if (!work()) return "";
  switch (work()->kind) {
    case core::Job::kGameInstall:
      return work()->game >= 0 && !game_bin(work()->game).empty()
                 ? name(work()->game) + " is still being updated. If you quit now, the update stops and the version you have stays."
                 : name(work()->game) + " is still being installed. If you quit now, the install stops and is undone.";
    case core::Job::kGameFileCheck: return "The game is still being installed. If you quit now, the install stops and is undone.";
    case core::Job::kOriginal: return name(work()->game) + "'s game files are still coming. If you quit now, that stops, and it starts over the next time.";
    case core::Job::kInstallIt:
    case core::Job::kKitInstall: return "Your game files are still being copied in. If you quit now, the copy stops and is undone.";
    case core::Job::kAddDisc: return "The files from your disc are still being added. If you quit now, that stops.";
    case core::Job::kConvert: return "The movies are still being converted. If you quit now, that stops, and it goes on the next time.";
    case core::Job::kMoveData: return "Your data is still being moved. If you quit now, the move stops and everything stays where it was.";
    case core::Job::kUninstall: return name(work()->game) + " is still being uninstalled. If you quit now, a part of it may stay.";
    default: return "";
  }
}

// --- CONTROLLERS (BT-164). The recipe and the file are the game's (`game --controls`); the capture is the kit's, as
// the in-game page's (rekit/sdl/controls_input.h), so either writes the same file.
bool App::cfg_offered(int i) {
  return i >= 0 && games_[i].known && games_[i].status.configure >= rekit::kServedConfigure && !game_bin(i).empty();
}

// CONFIGURE (BT-133; the kit's rekit/sdl/configure.h): the game's `--setup --configure`, its settings in the kit's own
// window, no play. Tracked as a run of the game, so PLAY and CONFIGURE wait while it is open, its output to a file of
// ours as run_kit's, its status read again when it closes. Not counted as a play.
void App::configure_game(int i) {
  if (!cfg_offered(i) || running(i) || work()) return;
  const std::string bin = game_bin(i), name = upgrades::update::game_info(upgrades::update::game_at(i)).name;
  core::RunAsk ask;
  ask.kind = core::RunAsk::kConfigure, ask.game = i, ask.name = name, ask.args = {bin, "--setup", "--configure"};
  ask.output = output_file(i, "-configure-output.log");
  begin_run(std::move(ask));
  changed();
}

bool App::ctl_offered(int i) {
  return i >= 0 && games_[i].known && games_[i].status.controls >= rekit::kServedControls && !game_bin(i).empty();
}

core::ControllersWork App::controllers_work() {
  core::ControllersWork w;
  w.recipe = [](const std::string& bin, const std::atomic<bool>& stop) {
    core::Recipe r;
    bool late = false;
    if (sdlfe::games::kit_controls(bin, &r.controls, &r.file, 10, &r.why, &stop, &late)) r.how = core::Recipe::kRead;
    else if (late) r.how = core::Recipe::kNoAnswer;
    return r;
  };
  w.read = [](const std::string& path) { return rekit::read_controls_text(path); };
  w.write = [](const std::string& path, const std::string& text) { return rekit::write_controls_text(path, text); };
  return w;
}

core::ControllersEvents App::controllers_events() {
  using E = core::ControllersEvents;
  E on;
  on.about = [this](int i) {
    const auto& g = upgrades::update::game_info(upgrades::update::game_at(i));
    return core::ControllersGame{g.key, g.name, game_bin(i), ctl_offered(i), running(i)};
  };
  on.opened = [this](int i, const rekit::Toml& settings) {
    std::printf(REKIT_LOG "launcher: controls: %s, %zu entries, file %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key, controllers_.entries(), controllers_.file().c_str());
    controls_opened(settings);
  };
  on.not_opened = [this](int, const core::Refused& r) { status_ = r.words, status_good_ = r.good, refusal_ = r.code, changed(); };
  on.starts = [this](int device) { controls_starts(device); };
  on.learn = [this](size_t n, const std::string& mapping) { return controls_learn(n, mapping); };
  on.asks = [this] { controls_asks(); };
  on.ended = [this](int device, E::End how, const std::string& words) {
    if (!words.empty()) status_ = words, status_good_ = how == E::kSaved;
    controls_ended(device);
  };
  return on;
}

void App::open_controls(int i) {
  if (!ctl_offered(i)) return;
  if (const auto no = controllers_.open(i)) return told(no);
  if (!by_name_) controllers_.wait();  // today's screens have no picture of an open question
}

// A file or a folder dropped on the window (2026-11-24): what this screen's picker would have answered.
void App::dropped(const std::string& path) {
  end_wait(0);
  int what = 0;
  if (screen_ == kSetupScreen || screen_ == kCopies || asked<core::UseFiles>()) what = kPoint;
  else if (screen_ == kNotes && disc_adds()) what = kAddDisc;
  else if (asked<core::NoMusic>()) what = kAddDisc;
  else if (screen_ == kGamePage && !page_confirm_)  // LOCATE's, while it is offered: a release's file is installed (BT-176)
    what = work() || running(page_game_) || games_[page_game_].source == kBeside ? kGameLink : kGameLocate;
  std::printf(REKIT_LOG "launcher: dropped: %s%s\n", path.c_str(), what ? "" : " (nothing asked for here)");
  if (what) picked(what, path);
}

void App::activate(int id) {
  if (wait_.on() && id == wait_.press()) return;
  end_wait(id);
  const int count = upgrades::update::game_count();
  if (id >= kPageFiles && id < kPageFiles + count) return open_files(id - kPageFiles);  // BT-112: a GAME FILES row
  if (id >= kPageOpen && id < kPageOpen + count) return open_game_page(id - kPageOpen);
  if (id >= kFixGet && id < kFixGet + count) {  // GET <GAME>: the needs question of the card it blocks
    for (int g = 0; g < count; ++g)
      if (blocked(g).id == id) return void(ask_needs(g, true));
    return install_game(id - kFixGet);
  }
  if (id >= kFixSetUp && id < kFixSetUp + count) return open_files(id - kFixSetUp);
  if (id >= kFixFiles && id < kFixFiles + count) {  // GET GAME FILES: downloaded now on its card; after a failure, its files screen
    const int g = id - kFixFiles;
    if (!original_failed_[g].empty() || !can_fetch_original(g)) return open_files(g);
    if (screen_ != kGamePage) return fetch_files(g);
    ask_where(core::Where::kFiles, g, games_[g].files_place.empty() ? game_root(g) : games_[g].files_place);  // BT-117: a page's DOWNLOAD asks where first (beside the game)
    check_files_place();
    return;
  }
  if (id == kGetOriginal) {  // the files screen's DOWNLOAD THE GAME FILES / RETRY: on the work screen
    const int g = setup_game();
    if (g < 0) return;
    original_state_changed(g), original_auto_ = false, status_.clear();
    if (!get_original(g)) screen_ = kMain, changed();
    return;
  }
  if (id >= kGameInstall && id < kGameInstall + upgrades::update::game_count()) return install_game(id - kGameInstall);
  if (id >= kGameUpdate && id < kGameUpdate + upgrades::update::game_count()) return install_game(id - kGameUpdate);
  if (id >= kKitPlay && id < kKitPlay + upgrades::update::game_count()) {
    files_pm_ = false;
    if (gone(id - kKitPlay)) return changed();
    return run_kit(id - kKitPlay);
  }
  if (id >= kGear && id < kGear + upgrades::update::game_count()) return open_game_page(id - kGear);
  if (id >= kCtlSetUp && id < kCtlCancel) {
    if (screen_ == kControls) controllers_.start(id - kCtlSetUp);  // grayed when it is refused
    return;
  }
  if (screen_ == kGamePage) {  // its page (Escape is BACK; on the confirm, KEEP IT)
    if (id == kBack && page_confirm_) id = kUninstallBack;
    switch (id) {
      case kBack: screen_ = kMain, status_.clear(); return changed();
      case kGameLink: return pick_file(kGameLink, Picks::kAny);
      case kGameLocate: return pick_file(kGameLocate, Picks::kAny);
      case kGameUnlink: return unlink_game();
      case kGameUninstall:
        page_confirm_ = true, status_.clear(), changed();
        return;
      case kInstallFile: break;
      case kUninstallBack: page_confirm_ = false; return changed();
      case kPageTabGame:
      case kPageTabNotes: page_notes_ = id == kPageTabNotes; return changed();
      case kGameControls: return open_controls(page_game_);
      case kGameConfigure: return configure_game(page_game_);
      case kUninstallGo:
      case kUninstallAll: return uninstall_go(id == kUninstallAll);
      default: return;
    }
  }
  if (id >= kCopy && id < kCopy + static_cast<int>(finder_.copies().size()) && id < kCopy + kCopyRows)  // a copy from GAME FILES' list
    return told(finder_.use(static_cast<size_t>(id - kCopy)));  // "Use these game files?", then copied in as any find
  switch (id) {
    case kMw3:
      if (kMw3At < 0) break;
      files_pm_ = false;
      if (gone(kMw3At)) return changed();
      if (!has(kMw3At)) {  // not installed: its card's INSTALL (games on demand)
        status_ = "MechWarrior 3 isn't installed yet: press INSTALL on its card.", status_good_ = false;
        changed();
        break;
      }
      if (install_.ok && install_.elsewhere) {  // copied in first
        check_go_ahead();
        from_files_ = false, status_.clear(), look_at(install_.dir);
      } else if (install_.ok) play();
      else if (!status_for(kMw3At)) older_game(kMw3At, kMw3);  // b6: only its update finds its files
      else from_files_ = false, screen_ = kSetupScreen, status_.clear(), changed();  // its files to find first
      break;
    case kQuit: ask_quit("QUIT"); break;
    case kQuitStay: close_quit_box("kept going"); break;
    case kQuitStop:
      // It ended as this was pressed: never thrown away; the box goes once the game has answered.
      if (work() && work()->done && !jobs_.finish()) return;
      if (!quit_loses_work()) return close_quit_box("the work had ended");
      std::printf(REKIT_LOG "launcher: quit: %s\n", quit_by_itself_ ? "QUIT" : "QUIT AND STOP");
      done_ = true;
      break;
    case kData:
      status_.clear();
      screen_ = kDataScreen, changed();
      break;
    case kDataPick: pick_folder(kDataPick); break;
    case kDataUsual: ask_move(files_usual()); break;
    case kMoveGo:
      if (const auto* m = asked<core::MoveData>()) told(data_move_.move(own_files_game(), std::string(m->to)));
      break;
    case kRemoveOld: told(data_move_.remove_old()); break;
    case kVulkanAgain:
      vulkan_ = vulkan_check();
      std::printf(REKIT_LOG "launcher: Vulkan checked again: %s\n", vulkan_ == Vulkan::kOk ? "found" : "still missing");
      if (const auto* g = asked<core::Graphics>()) {
        const std::string game = g->game;
        if (vulkan_ != Vulkan::kOk) return show_vulkan(game);
        status_ = "Vulkan found: " + game + " can start.", status_good_ = true;
      }
      screen_ = kMain, changed();
      break;
    case kKeepOld:
      status_ = "The old copy stays in " + data_move_.old() + ".", status_good_ = true;
      from_files_ = false, screen_ = kMain, changed();
      break;
    case kUpdates:
      if (work() || upd_box_ != kNoBox) break;
      if (update_count() > 0) open_update_box();  // UPDATE ALL (N)
      else recheck();
      break;
    case kUpdateAll:
      update_all_go();
      break;
    case kUpdateLauncher:  // after a failure, the launcher's update on its own
      if (upd_box_ != kEndBox || work() || !own_update_.newer()) break;
      upd_launcher_go_ = true, upd_box_ = kRunBox;
      if (!job_) start_job("The " + sdlfe::family::get().launcher, {{"launcher", "the launcher's update", sdlfe::self_size(own_update_.newer()->release, o_.write_dir)}});
      group_.launcher_go();
      break;
    case kUpdateCancel:
      if (upd_box_ == kRunBox) {
        if (!group_.cancel() && work()) work()->stop();  // the one at work stops; the rest are canceled as it ends
        break;
      }
      upd_box_ = kNoBox, upd_rows_.clear(), changed();
      break;
    case kUpdateClose: {  // what was updated, on the status line
      std::string done, failed;
      for (const UpdateRow& r : upd_rows_) {
        if (row_is(r, core::Group::kDone)) done += (done.empty() ? "" : ", ") + r.name + " " + r.to;
        if (row_is(r, core::Group::kFailed)) failed += (failed.empty() ? "" : ", ") + r.name;
      }
      status_ = (done.empty() ? std::string() : "Updated: " + done + ".") + (failed.empty() ? "" : (done.empty() ? "" : " ") + std::string("Not updated: ") + failed + ".");
      status_good_ = failed.empty();
      upd_box_ = kNoBox, upd_rows_.clear(), changed();
      break;
    }
    case kPm:
      if (gone(kPmAt)) return changed();
      if (!has(kPmAt)) break;
      if (pm_dir_.empty() && !pm_found_.empty()) {  // the search's find: offered to be copied in
        files_pm_ = true, from_files_ = false, status_.clear();
        check_go_ahead();
        look_at(pm_found_);
      } else if (pm_dir_.empty()) {  // its files to find first, as MechWarrior 3's
        if (!status_for(kPmAt)) {  // b6: only its update finds its files
          older_game(kPmAt, kPm);
          break;
        }
        files_pm_ = true, from_files_ = false, status_.clear();
        screen_ = kSetupScreen, changed();
      } else {
        start_pm();
      }
      break;
    case kMw1:
      if (mw1_remake_ && games_.held(kMw1At)) return void(play_waits(kMw1At, kMw1));
      if (!mw1_remake_) break;  // no remake in this package: its button is greyed
      if (!mw1_needs().empty()) {  // MW1: the other two games first, said (before its own folder too)
        status_ = "MechWarrior 1 " + mw1_needs() + ".", status_good_ = false;
        changed();
      } else if (!games_[kMw1At].known && mw1_game_.empty()) {
        not_answered(kMw1At, kMw1);  // its status unknown: asked again, never "older" (mech1-remake-re #2)
      } else if (mw1_served() && !kit_set_up(kMw1At)) {
        open_kit_files(kMw1At, true);  // its MechWarrior (1989) through its own setup, on the launcher's screens (b5)
      } else if (!mw1_served() && mw1_game_.empty()) {
        mw1_too_old();
      } else {
        run_mw1_remake();
      }
      break;
    case kInstallFile:  // a game's own download, picked: checked against a SHA256SUMS beside it first
      status_ = "Pick a game's download: a .zip on Windows, a .dmg on the Mac, an .AppImage on Linux.", status_good_ = true;
      pick_file(kInstallFile, Picks::kDownload);
      break;
    case kInstallFileGo:  // ADD ANYWAY: a file nothing could check, the player's choice
      if (const auto* f = asked<core::UncheckedFile>()) install_file_go(f->file);
      break;
    case kCtlCancel: return controllers_.cancel("CANCEL");
    case kBack:
      if (screen_ == kConfirm) return ask_back();
      if (screen_ == kNotes) return activate(kNotesOk);  // Escape on the notes: as OK
      if (screen_ == kDataScreen) screen_ = kSetupScreen, status_.clear(), changed();
      else if (screen_ == kControls) {
        const int g = controllers_.game();
        controllers_.close(), open_game_page(g);
      }
      else if (screen_ == kCopies) screen_ = kSetupScreen, status_.clear(), changed();
      else if (screen_ == kSetupScreen && files_page_ >= 0) from_files_ = false, open_game_page(files_page_);  // its page
      else screen_ = kMain, from_files_ = false, status_.clear(), changed();
      break;
    case kNotesOk:
      status_.clear();
      if (play_after_notes_ && pm_after_notes_) {
        play_after_notes_ = pm_after_notes_ = false;
        notes_refresh();  // MW3's again
        screen_ = kMain, changed();
        start_game(true);
      } else if (play_after_notes_) {
        play_after_notes_ = false;
        play();
      } else {
        screen_ = kMain, changed();
      }
      break;
    case kFind: search(); break;  // the usual places and the drives first, then the one picker
    case kPickFile:
    case kCopyPick:
      status_ = "Pick the copy to use: " + (kit_files() >= 0 ? finder_.words().pick_words : std::string("a disc image, a download, or Mech3.exe")) + ".";
      status_good_ = true;
      screen_ = kSetupScreen, changed();
      pick_file(kPoint, Picks::kGameFiles);
      break;
    case kPickFolder:  // a folder where the picker takes files only: an installed copy's, the disc's
      pick_folder(screen_ == kConfirm ? kAddDisc : kPoint);
      break;
    case kPlayNoMusic:  // the no-music dialog: on into the game it was for
      status_.clear();
      if (play_after_notes_) return screen_ = kNotes, activate(kNotesOk);
      screen_ = kMain, changed();
      if (files_pm_) start_pm();
      else play();
      break;
    case kPickOther:  // the found copy passed over: the one picker
      if (asked<core::NoMusic>()) {  // another than the one without music
        pick_file(kAddDisc, Picks::kDisc);
        break;
      }
      status_ = "Pick the copy to use: " + (kit_files() >= 0 ? finder_.words().pick_words : std::string("a disc image, a download, or Mech3.exe")) + ".";
      status_good_ = true;
      screen_ = kSetupScreen, changed();
      pick_file(kPoint, Picks::kGameFiles);
      break;
    case kAddDisc:  // one picker: its image or any file of the disc (b6: the drives' look is the game's)
      status_ = "No disc in a drive. Pick its image (.cue .iso), a download (.zip) or any file of the disc.", status_good_ = true;
      changed();
      pick_file(kAddDisc, Picks::kDisc);
      break;
    case kInstallTo:  // CHANGE FOLDER: the game's folder, picked (picked: game_folder_in)
      status_ = "Pick where the game goes. A folder that holds other files gets a folder of the game's own inside it.", status_good_ = true;
      pick_folder(kInstallTo);
      break;
    case kNeedsGo: needs_go(); break;
    case kPlaceGo: {  // the card's INSTALL, once asked where (LOCATE's file: installed from it, BT-117)
      const auto* asked_where = asked<core::Where>();
      if (!asked_where || asked_where->game >= upgrades::update::game_count()) break;
      const core::Where where = *asked_where;
      const int i = where.game;
      if (!where.folder.empty()) {
        std::string error;
        if (!sdlfe::games::claim_game_folder(where.folder, upgrades::update::game_at(i), &error)) {
          status_ = (where.what == core::Where::kFiles ? "Nothing was downloaded: " : "Nothing was installed: ") + error + ".", status_good_ = false, refusal_ = "no_write";
          std::printf(REKIT_LOG "launcher: %s\n", status_.c_str());
          changed();
          break;
        }
      }
      if (where.what == core::Where::kFiles) {  // a files row's DOWNLOAD: kept for its next one and the card's own fetch, then fetched
        const std::string key = std::string("files_") + upgrades::update::game_info(upgrades::update::game_at(i)).key;
        games_.set_files_place(i, where.folder == game_root(i) ? std::string() : where.folder), keep(key, games_[i].files_place);
        std::printf(REKIT_LOG "launcher: games: %s's game files go into %s\n", upgrades::update::game_info(upgrades::update::game_at(i)).key,
                    (fs::path(where.folder) / "install").make_preferred().string().c_str());
        return fetch_files(i);
      }
      if (where.what == core::Where::kFromFile) {
        install_file_go(where.picked, where);
        break;
      }
      install_game_now(i, where);
      break;
    }
    case kGo: {
      told(finder_.install());
      break;
    }
    case kCancel:
      group_.cancel();
      if (work()) work()->stop();
      break;
    default: break;
  }
}

}  // namespace sdlfe::app
