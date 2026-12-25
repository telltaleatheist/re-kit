// App (app.h): the state (launcher_state.h, docs/plan-launcher-pages.md 2.2) worked out from what the launcher holds (BT-195).
// Read only: nothing here
// asks a program, changes the launcher or says a line. Each step of docs/plan-launcher-core.md moves its part into the
// core's own state.

#include "app/parts.h"

#include <cmath>

#ifndef REKIT_LAUNCHER_VERSION
#define REKIT_LAUNCHER_VERSION ""
#endif

namespace sdlfe::app {

std::string App::own_version() {
  const std::string v = REKIT_LAUNCHER_VERSION;
  return v.size() > 1 && v[0] == 'v' && v[1] >= '0' && v[1] <= '9' ? v.substr(1) : v;
}

state::Game App::fill_game(int i, const std::string& featured) {
  using GC = upgrades::update::GameCheck;
  const upgrades::update::CatalogGame& e = entry(i);
  const GC& check = checks_[i];
  state::Game g;
  g.key = e.key, g.name = e.name, g.title = e.title, g.heading = e.heading, g.description = e.description, g.series = series_of(e);
  g.system_key = e.system_key, g.system_name = e.system_name, g.year = e.year, g.look = e.look;
  if (e.key == featured) g.featured = featured_new(featured) ? "new" : "featured";
  if (!e.cover.empty()) g.cover = "launcher://art/" + e.key + "/cover";
  if (!e.banner.empty()) g.scene = "launcher://art/" + e.key + "/scene";

  const std::string& bin = game_bin(i);
  const bool here = !bin.empty(), at_work = work() != nullptr;
  if (running(i)) g.running = runs_.ready(i) ? "running" : "starting";
  g.last_played = played_.last(o_.write_dir, e.key, upgrades::update::today_date());
  const FilesRow own = files_row(i, true);
  g.files.push_back(own.set);
  for (const std::string& key : e.needs)
    if (upgrades::update::Game n; upgrades::update::game_of_key(key, &n) && static_cast<int>(n) != i) g.files.push_back(files_row(static_cast<int>(n), false).set);
  for (state::FileSet& f : g.files) {
    upgrades::update::Game of;
    upgrades::update::game_of_key(f.game, &of);
    const int n = static_cast<int>(of);
    const upgrades::update::CatalogGame& c = entry(n);
    if (!c.original.empty() || !c.compact.empty()) {
      const upgrades::update::CatalogGame::Original& o = c.original.empty() ? c.compact.front() : c.original.front();
      f.download = state::FileSet::Download{static_cast<double>(o.size), o.note};
    }
    if (!f.folder) continue;
    if (const std::string v = n == kMw3At ? install_.version : n == kPmAt ? pm_data_ : games_[n].status.data; !v.empty()) f.version = v;
    if (n == kMw3At) {
      if (lacks_movies_) f.lacks.push_back("movies");
      if (lacks_music_) f.lacks.push_back("music");
    } else if (n == kPmAt) {
      if (pm_lacks_music_) f.lacks.push_back("music");
      if (pm_lacks_sounds_) f.lacks.push_back("full-quality sounds");
    } else {
      f.lacks = games_[n].status.lacks;
    }
  }

  if (here) {
    const std::string version = games_[i].source == kBeside ? own_version() : upgrades::update::game_version(tag_of(i));
    fs::path at = games_[i].source == kLinked ? games_[i].linked : bin;
    if (const size_t in = at.string().find(".app/Contents/MacOS/"); in != std::string::npos) at = at.string().substr(0, in + 4);
    if (games_[i].source != kLinked) at = at.parent_path();
    g.installed = state::Game::Installed{version, games_[i].source == kLinked ? "linked" : games_[i].source == kBeside ? "package" : "launcher", at.make_preferred().string()};
    g.linked_too = games_[i].source == kOwnCopy && !games_[i].linked.empty();
  }
  if ((check.kind == GC::kNewer || check.kind == GC::kUpToDate) && !check.release.tag.empty()) {
    g.newest = state::Game::Newest{upgrades::update::game_version(check.release.tag), {}};
    if (const upgrades::update::Asset* a = check.asset(); a && a->size > 0) g.newest->bytes = static_cast<double>(a->size);
  }
  if (here && !games_[i].beside && check.kind == GC::kNewer)
    g.update = state::Game::Update{upgrades::update::game_version(check.release.tag), jobs_.updating(i) && jobs_.updating(i)->held, by_setup(i) && setup_copy_[i].all_users, g.newest ? g.newest->bytes : state::Number{}};
  g.delisted = no_downloads(i);

  // Its status, and what a player can do first.
  const Blocked b = blocked(i);
  const state::Values name = {{"name", e.name}};
  const bool needs = b.id >= kFixGet && b.id < kFixFiles;
  if (!here) {
    g.status = no_downloads(i) ? "unavailable" : coming(i) ? "coming" : check.kind == GC::kAsking ? "checking" : check.kind == GC::kFailed ? "unavailable" : check.kind != GC::kNoRelease ? "available" : "unavailable";
    if (g.status == "unavailable") g.problem = state::error(no_downloads(i) ? "not_listed" : check.kind == GC::kFailed ? "offline" : "no_build", name);
    if (g.problem && g.problem->code == "no_build" && !check.other_system) g.problem->code = "no_release", g.problem->words = e.name + " isn't out yet.";
  } else {
    const bool silent = own.set.status == "unknown" || (i == kMw1At && !own.linked && !mw1_served());  // it said nothing of its files
    g.status = checking(i) ? "checking" : needs ? "needs_games" : own.linked || silent || (kit_game(i) && games_[i].known && kit_set_up(i)) ? "ready" : "needs_files";
    if (silent && !checking(i)) g.problem = state::error(games_[i].known ? "too_old" : "no_answer", name);
    if (!original_failed_[i].empty()) g.problem = state::Error{"", {}, original_failed_[i], {"files_download", "files_open"}};
  }
  std::string missing;
  for (const std::string& m : b.missing) missing += (missing.empty() ? "" : ", ") + m;
  const std::string busy = state::sentence("busy", {}), runs = state::sentence("running", name);
  g.can = offers(i, g, needs ? missing : std::string());

  state::Game::Next& next = g.next;
  next.missing = b.missing, next.why = running(i) ? runs : at_work && (!here || !own_path(i)) ? busy : std::string();
  if (const auto other = jobs_.elsewhere(i); other && next.why.empty()) next.why = other->words;
  if (original_auto_ && work() && work()->kind == core::Job::kOriginal && work()->game == i) {
    next.action = "cancel", next.input = {{"job", "j" + std::to_string(work()->id)}}, next.why.clear();
  } else if (running(i)) {
  } else if (!here) {
    if (g.status == "available") next.action = "install";
    else next.why = g.can[1].why;
  } else if (needs) {
    next.action = b.id < kFixSetUp ? "install" : "files_open";
    next.input = {{"game", entry(b.id - (b.id < kFixSetUp ? kFixGet : kFixSetUp)).key}};
  } else if (g.status == "needs_files") {
    next.action = own.can_download ? "files_download" : "files_open";
  } else {
    next.action = "play";
  }
  next.can = next.action != "none" && next.why.empty();
  if (here) g.unseen_notes = upgrades::update::land_on_whats_new(whats_new_.seen(o_.write_dir, e.key), tag_of(i));
  return g;
}

// Each action of a game, whether it applies and, when it can't be done now, why: what a page may light, and what act()
// refuses with. `missing`: the games it needs and hasn't, in words.
std::vector<state::Can> App::offers(int i, const state::Game& g, const std::string& missing) {
  const upgrades::update::CatalogGame& e = entry(i);
  const state::Values name = {{"name", e.name}};
  const bool here = !game_bin(i).empty(), at_work = work() != nullptr;
  std::vector<state::Can> out;
  const std::optional<core::Refused> other = jobs_.elsewhere(i);  // nothing of it here while another launcher is at it
  const auto offer = [&](const char* action, bool applies, std::string code = {}, std::string words = {}) {
    static const std::set<std::string> kStill{"open_folder", "notes_get", "controls_open"};
    if (other && code.empty() && !kStill.count(action)) code = other->code, words = other->words;
    out.push_back({action, applies && code.empty(), !applies || code.empty() ? std::string() : !words.empty() ? words : state::sentence(code, name), applies ? code : std::string()});
  };
  // While something is at work no action waits its turn yet, but for MechWarrior 3's and Pirate's Moon's PLAY (step 7).
  offer("play", here, running(i) ? "running" : at_work && !own_path(i) ? "busy" : !missing.empty() ? "needs_games" : g.status == "needs_files" ? "needs_files" : "",
        !running(i) && !(at_work && !own_path(i)) && !missing.empty() ? state::sentence("needs_games", {{"name", e.name}, {"missing", missing}}) : "");
  if (g.problem) offer("install", !here && g.status != "coming", g.problem->code.empty() ? "failed" : g.problem->code, g.problem->words);
  else offer("install", !here && g.status != "coming", g.status == "checking" ? "busy" : at_work ? "busy" : "", g.status == "checking" ? state::sentence("checking", name) : "");
  offer("update", g.update.has_value(), at_work ? "busy" : installs_.waits(i) ? "held" : "");
  std::string stays;
  if (games_[i].source == kLinked) {
    stays = sdlfe::games::removal_of(games_[i].linked, upgrades::update::game_at(i)).why;
    if (stays.empty()) stays = state::sentence("linked", name);
    else stays = static_cast<char>(std::toupper(static_cast<unsigned char>(stays[0]))) + stays.substr(1) + ".";
  } else if (games_[i].source == kBeside) {
    stays = state::sentence("with_launcher", name);
  }
  const std::string held = at_work ? "busy" : running(i) ? "running" : "";  // none under a running game, nor beside other work
  offer("uninstall", here, stays.empty() ? held : "no_uninstaller", stays);
  offer("unlink", games_[i].source == kLinked, held);
  offer("locate", games_[i].source != kBeside, held), offer("install_file", games_[i].source != kBeside, held);
  offer("files_open", can_open_files(i), held);
  offer("files_download", files_row(i, true).can_download || (!original_failed_[i].empty() && can_fetch_original(i)), held);
  offer("configure", cfg_offered(i), held), offer("controls_open", ctl_offered(i), screen_ == kWorking ? "busy" : "");  // while it runs too: only controls_start waits
  offer("open_folder", here), offer("notes_get", true);
  return out;
}

// The work under way and the background's, UPDATE ALL's rows as the jobs of one press. What ended is not kept yet (step 7).
void App::fill_jobs(state::State* s) {
  const auto key = [](int i) { return i >= 0 ? state::Text(entry(i).key) : state::Text(); };
  const bool rows = (upd_box_ == kRunBox || upd_box_ == kEndBox) && !upd_rows_.empty();
  const std::string press = "g" + std::to_string(job_count_);
  if (job_) {
    const job::View v = job_->view(static_cast<double>(SDL_GetTicks()) / 1000.0);
    state::Group g{press, v.line, v.part, std::clamp(v.fraction, 0.0, 1.0)};
    g.can_cancel = can_cancel();
    if (v.bytes_all) g.bytes_done = static_cast<double>(v.bytes_done), g.bytes_all = static_cast<double>(v.bytes_all);
    if (v.rate > 0) g.bytes_a_second = std::round(v.rate), g.seconds_left = std::ceil(v.seconds_left);
    s->groups.push_back(std::move(g));
  }
  for (size_t k = 0; rows && k < upd_rows_.size(); ++k) {
    const UpdateRow& r = upd_rows_[k];
    const Item* i = row_item(r);
    if (!i) continue;  // unticked: nothing asked of it
    state::Job j;
    j.id = press + "." + std::to_string(k), j.kind = r.game < 0 ? "launcher_update" : "update", j.game = key(r.game), j.group = press;
    j.status = core::Group::name(i->state), j.title = r.name, j.words = update_words(r), j.can_cancel = i->state == core::Group::kWaiting || (i->state == core::Group::kWorking && can_cancel());
    j.to = r.to;
    if (!r.from.empty()) j.from = r.from;
    if (i->state == core::Group::kFailed) j.error = state::Error{i->code, {}, i->words, {}};
    s->jobs.push_back(std::move(j));
  }
  if (work() && !(rows && group_.group().any(core::Group::kWorking))) {
    static const std::map<int, const char*> kKinds = {
        {core::Job::kLook, "files_look"}, {core::Job::kKitLook, "files_look"}, {core::Job::kInstallIt, "files_install"}, {core::Job::kKitInstall, "files_install"},
        {core::Job::kAddDisc, "files_add"}, {core::Job::kConvert, "movies_convert"}, {core::Job::kMoveData, "data_move"}, {core::Job::kRemoveData, "data_remove_old"},
        {core::Job::kUpdateDownload, "launcher_update"}, {core::Job::kGameFileCheck, "file_check"}, {core::Job::kUninstall, "uninstall"}, {core::Job::kOriginal, "files_download"}};
    state::Job j;
    j.id = "j" + std::to_string(work()->id);
    const bool update = work()->kind == core::Job::kGameInstall && work()->game >= 0 && !game_bin(work()->game).empty();
    const auto kind = kKinds.find(work()->kind);
    j.kind = kind != kKinds.end() ? kind->second : update ? "update" : "install";
    switch (work()->kind) {
      case core::Job::kGameInstall:
      case core::Job::kOriginal:
      case core::Job::kUninstall: j.game = key(work()->game); break;
      case core::Job::kUpdateDownload:
      case core::Job::kGameFileCheck: break;
      default: j.game = key(files_game()); break;
    }
    if (job_) j.group = press;
    const own::Progress p = work()->progress();
    j.can_cancel = can_cancel();
    j.title = work()->title, j.words = p.stage, j.part = p.message, j.fraction = std::clamp(p.fraction, 0.0, 1.0);
    s->jobs.push_back(std::move(j));
  }
  for (const int i : group_.needs_wait() ? group_.group().waiting() : std::vector<int>()) {  // a needed game's turn, or the game's after them
    state::Job j;
    j.id = press + "." + entry(i).key, j.kind = "install", j.game = key(i), j.group = press, j.status = "waiting", j.title = entry(i).name;
    s->jobs.push_back(std::move(j));
  }
  const auto background = [&](const std::string& kind, int i, const std::string& name, bool held, double at = 0) {
    state::Job j;
    j.id = "b." + (i >= 0 ? entry(i).key : std::string("launcher")), j.kind = kind, j.game = key(i), j.background = true;
    j.status = held ? "waiting" : "working", j.title = name, j.code = held ? "held" : "background", j.words = state::sentence(j.code, {{"name", name}});
    if (at > 0 && !held) j.fraction = std::min(at, 1.0);
    if (i >= 0) j.from = upgrades::update::game_version(tag_of(i)), j.to = upgrades::update::game_version(checks_[i].release.tag);
    else j.from = own_version(), j.to = own_update_.newer() ? upgrades::update::plain_version(own_update_.newer()->release.tag) : std::string();
    s->jobs.push_back(std::move(j));
  };
  if (const core::Job* j = jobs_.now(core::Job::kBackground); j && !j->done && jobs_.updating(j->game)) background("update", j->game, entry(j->game).name, j->held, j->progress().fraction);
  if (own_update_.staging()) background("launcher_update", -1, "The " + s->name, false);
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (installs_.waits(i) && running(i)) background("update", i, entry(i).name, true), s->jobs.back().background = false;
  fill_quiet_jobs(s);
}

// What updates that come by themselves leave to say: one job for each game and for the launcher, none while another is
// under way (BT-266).
void App::fill_quiet_jobs(state::State* s) {
  using GC = upgrades::update::GameCheck;
  const auto has = [&](const char* kind, const state::Text& game) {
    return std::any_of(s->jobs.begin(), s->jobs.end(), [&](const state::Job& j) { return j.kind == kind && j.game == game && (j.status == "working" || j.status == "waiting"); });
  };
  const core::CameIn::All& came = came_in_.all(o_.write_dir);
  const auto say = [&](int i, const std::string& name, const std::string& version, const std::string& newer, const NotIn& failed, const std::optional<ByHand>& by_hand,
                       const std::optional<core::Refused>& other) {
    state::Job j;
    j.kind = i >= 0 ? "update" : "launcher_update";
    if (i >= 0) j.game = entry(i).key;
    if (has(j.kind.c_str(), j.game)) return;
    j.id = "b." + (i >= 0 ? entry(i).key : std::string("launcher")), j.title = name, j.background = true, j.can_cancel = false;
    if (!newer.empty()) {
      j.from = version, j.to = newer;
      if (by_hand) j.status = "waiting", j.code = by_hand->code, j.words = by_hand->words;
      else if (failed.to == newer) j.status = "failed", j.words = failed.words, j.error = state::Error{failed.code, {}, failed.words, {i >= 0 ? "update" : "update_launcher"}};
      else if (other) j.status = "waiting", j.code = other->code, j.words = other->words;
      if (j.status != "working") return void(s->jobs.push_back(std::move(j)));
    }
    const auto at = came.find(i >= 0 ? entry(i).key : std::string());
    if (at == came.end() || at->second.to != version) return;
    j.status = "done", j.from = at->second.from, j.to = version, j.words = name + " is updated to " + version + ".";
    s->jobs.push_back(std::move(j));
  };
  for (int i = 0; i < upgrades::update::game_count(); ++i) {
    if (game_bin(i).empty()) continue;
    const bool newer = auto_games() && !games_[i].beside && checks_[i].kind == GC::kNewer;
    say(i, entry(i).name, upgrades::update::game_version(tag_of(i)), newer ? upgrades::update::game_version(checks_[i].release.tag) : std::string(), auto_failed_[i],
        newer ? needs_player(i) : std::nullopt, jobs_.elsewhere(i));
  }
  const bool newer = own_update_.newer() && !own_update_.staging() && settings::on(settings::kAutoUpdateLauncher) && !own_failed_.to.empty();  // tried
  say(-1, "The " + s->name, own_version(), newer ? upgrades::update::plain_version(own_update_.newer()->release.tag) : std::string(), own_failed_, newer ? own_needs_player() : std::nullopt, {});
}

std::optional<state::Finder> App::fill_finder() {
  const bool looks = work() && (work()->kind == core::Job::kLook || work()->kind == core::Job::kKitLook);
  const auto* offered = asked<core::UseFiles>();
  if (screen_ != kSetupScreen && screen_ != kCopies && !offered && !looks) return {};
  const int i = files_game();
  if (i < 0) return {};
  state::Finder f;
  const rekit::SetupMessage words = find_words(i);
  f.game = entry(i).key, f.words = words.find_words;
  f.pick_words = words.find_sub, f.searching = looks || finder_.asking() || (by_name_ && then_.count(i)), f.searched = finder_.game() == i && finder_.searched(), f.takes_folder = words.folders;
  f.can_search = !f.searching && !work();
  if (own_path(i)) f.copies_words = kCopiesWords, f.file_words = kCopiesFile, f.folder_words = kCopiesFolder;  // the others' are in pick_words
  f.in_use = files_in_use(i);
  f.keeps_data = own_path(i) && (i == kPmAt || !o_.write_dir_fixed);
  if (screen_ == kCopies)
    for (const Copy& c : finder_.copies())
      f.found.push_back({"c" + std::to_string(f.found.size() + 1), fs::path(c.path).filename().string(), (files_pm_ ? "Pirate's Moon " : "MechWarrior 3 ") + c.version,
                         c.version, c.path, c.in_use, c.missing});
  if (offered) f.found.push_back({"c1", offered->name, offered->words, "", "", false, {}});
  if (screen_ == kSetupScreen && !status_good_ && !status_.empty()) f.refused = state::Error{"", {}, status_, {}};
  if (kit_files() < 0 && files_pm_ && !pm_dir_.empty()) {
    if (pm_lacks_music_) f.can_add.push_back("music");
    if (pm_lacks_sounds_) f.can_add.push_back("full-quality sounds");
  } else if (kit_files() < 0 && !files_pm_ && install_.ok) {
    if (lacks_music_) f.can_add.push_back("music");
    if (lacks_movies_) f.can_add.push_back("movies");
  }
  if (const int g = setup_game(); g >= 0) f.can_download = games_[g].known && games_[g].status.state == rekit::Status::kMissing && can_fetch_original(g);
  return f;
}

std::optional<state::Controls> App::fill_controls() {
  if (screen_ != kControls || controllers_.game() < 0) return {};
  state::Controls c;
  c.game = entry(controllers_.game()).key;
  const bool keys = controllers_.settings().has_table(rekit::kKeyboardTable);
  c.devices.push_back({"d0", "Keyboard", keys ? "set_up" : "usual", keys ? "Set up" : "The game's keys"});
  for (const core::Controller& p : controllers_.controllers()) {
    const bool set = p.known && controllers_.settings().has_table(std::string(rekit::kDeviceTable) + "." + p.guid);
    c.devices.push_back({"d" + std::to_string(c.devices.size()), p.name, !p.known ? "unknown" : set ? "set_up" : "usual",
                         !p.known ? "Not set up: an unknown controller" : set ? "Set up" : "Ready (the game's buttons)"});
  }
  if (const rekit::Capture* cap = controllers_.capture()) {
    state::Controls::SettingUp& up = c.setting_up.emplace();
    up.device = "d" + std::to_string(controllers_.device()), up.layout = controllers_.layout(), up.stop = ctl_stop_words();
    if (!cap->done()) {
      const rekit::CaptureStep& s = cap->steps()[cap->at()];
      up.words = (s.stick ? "MOVE THE STICK FOR " : "PRESS ") + s.label, up.can_skip = s.skippable;
      if (const double held = cap->hold(SDL_GetTicks()); held > 0) up.hold = held;
      up.step = static_cast<int>(cap->at()) + 1, up.steps = static_cast<int>(cap->steps().size());
    }
  }
  return c;
}

// The status line as one of the last five messages, once.
void App::keep_message() {
  const auto* graphics = asked<core::Graphics>();  // Vulkan's help: an error, not a question (2.4)
  const std::string& said = graphics ? graphics->words : status_;
  if (state_said_ != said && !said.empty()) add_message(!graphics && status_good_ ? "good" : "bad", graphics ? "graphics" : !status_good_ && status_code_.first == said ? status_code_.second : "", said);
  state_said_ = said;
}

void App::add_message(const std::string& kind, const std::string& code, const std::string& words) {
  messages_.push_back({++message_, kind, code, words});
  if (messages_.size() > 5) messages_.erase(messages_.begin());
}

bool App::asking() const {
  return quit_box_ || screen_ == kNotes || (screen_ == kGamePage && page_confirm_ && page_game_ >= 0) ||
         (screen_ == kConfirm && !asked<core::Graphics>() && !std::holds_alternative<std::monostate>(asked_));
}

// The question on screen (core/questions.h); Vulkan's help is an error for a page, not one.
std::optional<state::Question> App::question() {
  if (quit_box_) return core::question_of(core::Quit{quit_words(), quit_by_itself_});
  if (screen_ == kNotes) return core::question_of(core::BeforePlay{notes_, disc_adds() ? kAddDiscSub : ""});
  if (screen_ == kGamePage && page_confirm_ && page_game_ >= 0) return core::question_of(uninstall_asked(0));
  return asked<core::Graphics>() ? std::nullopt : confirm_question();
}

// notes_get's answer: today's screens for the page that shows its WHAT'S NEW.
std::optional<state::Notes> App::notes_answer() const {
  if (screen_ != kGamePage || !page_notes_ || page_confirm_ || page_game_ < 0) return {};
  return notes_of(page_game_);
}

state::Notes App::notes_of(int i) const {
  using namespace upgrades::update;
  state::Notes n;
  const CatalogGame& e = entry(i);
  std::string at = e.credit_url;
  if (at.rfind("https://", 0) == 0) at.erase(0, 8);
  n.credit = e.credit.empty() || at.empty() ? e.credit : e.credit + " " + at;
  static const char* const kKinds[] = {"text", "heading", "item", "blank"};
  for (const upgrades::update::Notes& shown : notes_shown(i, &n.words)) {
    state::Notes::Version v{game_version(shown.tag), shown.tag == tag_of(i), {}};
    for (const NoteLine& l : whats_new_lines(shown.text)) v.lines.push_back({kKinds[l.kind], l.text});
    n.versions.push_back(std::move(v));
  }
  return n;
}

std::vector<const rekit::LauncherBanner*> App::banner_items() {
  std::vector<const rekit::LauncherBanner*> out;
  const std::string today = upgrades::update::today_date();
  for (const rekit::LauncherBanner& b : upgrades::update::active_catalog().launcher_banner)
    if (b.until.empty() || today <= b.until) out.push_back(&b);
  return out;
}

state::State App::fill() {
  using GC = upgrades::update::GameCheck;
  state::State s;
  const sdlfe::family::Family& family = sdlfe::family::get();
  s.name = family.launcher, s.title = family.title, s.version = own_version();
#if defined(_WIN32)
  s.platform = "windows";
#elif defined(__APPLE__)
  s.platform = "mac";
#else
  s.platform = "linux";
#endif
  for (const GC& c : checks_)
    if (!c.from_catalog && (c.kind == GC::kNewer || c.kind == GC::kUpToDate || c.kind == GC::kNoRelease)) s.online = true;
  if (checks_.offline()) s.online = false;
  s.checking = rechecking_ || checks_.asking() || own_update_.checking();
  if (own_update_.newer()) {
    s.update = state::Game::Update{upgrades::update::plain_version(own_update_.newer()->release.tag), false};
    if (const uint64_t bytes = sdlfe::self_size(own_update_.newer()->release, o_.write_dir)) s.update->bytes = static_cast<double>(bytes);
    s.update_status = own_update_.status();
  }
  const auto elsewhere = [](const std::string& in, const std::string& usual) {  // data_elsewhere's rule
    std::error_code ec;
    return !usual.empty() && in != usual && !fs::equivalent(in, usual, ec);
  };
  if (pages_) {
    const rekit::pages::Keeper::State p = pages_->state();
    state::State::Pages& to = s.pages.emplace();
    to.number = p.number, to.waiting = p.waiting, to.offered = fetch_ ? fetch_->offered() : 0, to.coming = fetch_ && fetch_->asking();
    for (const auto& o : p.passed) to.passed.push_back({o.number, o.why});
  }
  if (kMw3At >= 0) s.data_folders.push_back({{}, o_.write_dir, !o_.write_dir_fixed, elsewhere(o_.write_dir, own::usual_folder())});
  if (kPmAt >= 0 && !o_.pm_write_dir.empty()) s.data_folders.push_back({entry(kPmAt).key, o_.pm_write_dir, true, elsewhere(o_.pm_write_dir, pm_usual())});
  const Window w = window();
  s.front = w.front, s.quiet = runs_.any() || w.hidden;
  s.picking = picking(), s.picking_what = s.picking ? picking_what() : std::string(), s.asking = asking();
  s.input = input(), s.store = o_.write_dir.empty() ? "{}" : store_.all(o_.write_dir);

  const std::string featured = featured_game();
  std::vector<int> games = shown_games();
  std::stable_sort(games.begin(), games.end(), [&](int a, int b) { return (entry(a).key == featured) > (entry(b).key == featured); });
  const size_t listed = games.size();
  const auto also = [&](int i) {
    if (i >= 0 && i < upgrades::update::game_count() && std::find(games.begin(), games.end(), i) == games.end()) games.push_back(i);
  };
  also(header_game());
  for (size_t k = 0; k < games.size(); ++k)
    for (const std::string& key : entry(games[k]).needs)
      if (upgrades::update::Game n; upgrades::update::game_of_key(key, &n)) also(static_cast<int>(n));
  for (size_t k = 0; k < games.size(); ++k) s.games.push_back(fill_game(games[k], featured)), s.games.back().listed = k < listed;
  fill_jobs(&s);
  s.finder = fill_finder(), s.controls = fill_controls();
  for (const settings_list::Row& r : settings_list::rows())
    for (const settings::Key& k : settings::keys())
      if (k.id == r.id) s.settings.push_back({k.name, r.name, r.line, r.brief, settings::on(r.id), k.def != 0});

  s.banner_hidden = banner_hidden_.has(o_.write_dir, core::BannerHidden::kAll);
  for (const rekit::LauncherBanner* b : banner_items()) {
    state::BannerItem& to = s.banner.emplace_back(state::BannerItem{b->key, b->title, b->words, {}, !b->link.empty(), banner_hidden_.has(o_.write_dir, b->key)});
    for (const rekit::LauncherBanner::Picture& p : b->pictures)
      if (!sdlfe::catalog::banner_picture(o_.write_dir, p).empty()) to.art.push_back({p.name, "launcher://art/" + banner_art(*b, p)});
  }

  keep_message();
  s.messages = messages_;
  if (s.front && !w.hidden) shown_ = true;
  return s;
}

}  // namespace sdlfe::app
