// The state (launcher_state.h, docs/plan-launcher-pages.md 2.2) worked out from what the launcher holds (BT-195).
// Launcher's own members, included at the end of launcher.cpp, as the class is that file's. Read only: nothing here
// asks a program, changes the launcher or says a line. Each step of docs/plan-launcher-core.md moves its part into the
// core's own state.

namespace {
std::string launcher_version() {
  const std::string v = REKIT_LAUNCHER_VERSION;
  return v.size() > 1 && v[0] == 'v' && v[1] >= '0' && v[1] <= '9' ? v.substr(1) : v;
}
const upgrades::update::CatalogGame& entry(int i) { return upgrades::update::catalog_game(upgrades::update::game_at(i)); }
}  // namespace

state::Game Launcher::fill_game(int i, const std::string& featured) {
  using GC = upgrades::update::GameCheck;
  const upgrades::update::CatalogGame& e = entry(i);
  const GC& check = checks_[i];
  state::Game g;
  g.key = e.key, g.name = e.name, g.title = e.title, g.heading = e.heading, g.description = e.description, g.series = series_of(e);
  if (e.key == featured) g.featured = featured_new(featured) ? "new" : "featured";
  if (!e.cover.empty()) g.cover = "launcher://art/" + e.key + "/cover";
  if (!e.banner.empty()) g.scene = "launcher://art/" + e.key + "/scene";

  const std::string& bin = game_bin(i);
  const bool here = !bin.empty(), work = work_ != nullptr;
  if (running(i)) g.running = runs_[i].ready ? "running" : "starting";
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
    const std::string version = games_[i].source == kBeside ? launcher_version() : upgrades::update::game_version(tag_of(i));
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
    g.update = state::Game::Update{upgrades::update::game_version(check.release.tag), bg_game_ && bg_game_->game == i && bg_game_->held};

  // Its status, and what a player can do first.
  const Blocked b = blocked(i);
  const state::Values name = {{"name", e.name}};
  const bool needs = b.id >= kFixGet && b.id < kFixFiles;
  if (!here) {
    g.status = no_downloads(i) ? "unavailable" : check.kind == GC::kAsking ? "checking" : check.kind == GC::kFailed ? "unavailable" : check.kind != GC::kNoRelease ? "available"
               : e.state == upgrades::update::CatalogGame::kComingSoon ? "coming" : "unavailable";
    if (g.status == "unavailable") g.problem = state::error(check.kind == GC::kFailed ? "offline" : "no_build", name);
  } else {
    const bool silent = own.set.status == "unknown" || (i == kMw1At && !own.linked && !mw1_served());  // it said nothing of its files
    g.status = checking(i) ? "checking" : needs ? "needs_games" : own.linked || silent || (kit_game(i) && games_[i].known && kit_set_up(i)) ? "ready" : "needs_files";
    if (silent && !checking(i)) g.problem = state::error(games_[i].known ? "too_old" : "no_answer", name);
    if (!original_failed_[i].empty()) g.problem = state::Error{"", {}, original_failed_[i], {"files_download", "files_open"}};
  }
  std::string missing;
  for (const std::string& m : b.missing) missing += (missing.empty() ? "" : ", ") + m;
  const std::string busy = state::sentence("busy", {}), runs = state::sentence("running", name);
  // While something is at work no action waits its turn yet, but for MechWarrior 3's and Pirate's Moon's PLAY (step 7).
  const std::string play_why = running(i) ? runs : work && !own_path(i) ? busy : needs ? state::sentence("needs_games", {{"name", e.name}, {"missing", missing}})
                               : g.status == "needs_files" ? state::sentence("needs_files", name) : std::string();
  const auto can = [&](const char* action, bool applies, const std::string& why = {}) { g.can.push_back({action, applies && why.empty(), applies ? why : std::string()}); };
  const std::string held = work ? busy : running(i) ? runs : std::string();  // none under a running game, nor beside other work
  can("play", here, play_why);
  can("install", !here && g.status != "coming", g.problem ? g.problem->words : g.status == "checking" ? state::sentence("checking", name) : work ? busy : std::string());
  can("update", g.update.has_value(), work ? busy : update_after_[i] ? state::sentence("held", name) : std::string());
  std::string stays;
  if (games_[i].source == kLinked) {
    stays = sdlfe::games::removal_of(games_[i].linked, upgrades::update::game_at(i)).why;
    if (stays.empty()) stays = state::sentence("linked", name);
    else stays = static_cast<char>(std::toupper(static_cast<unsigned char>(stays[0]))) + stays.substr(1) + ".";
  } else if (games_[i].source == kBeside) {
    stays = state::sentence("with_launcher", name);
  }
  can("uninstall", here, stays.empty() ? held : stays);
  can("unlink", games_[i].source == kLinked, held);
  can("locate", games_[i].source != kBeside, held), can("install_file", games_[i].source != kBeside, held);
  can("files_open", can_open_files(i), held), can("files_download", own.can_download, held);
  can("configure", cfg_offered(i), held), can("controls_open", ctl_offered(i), running(i) ? runs : std::string());
  can("open_folder", here), can("repair", false), can("notes_get", true);

  state::Game::Next& next = g.next;
  next.missing = b.missing, next.why = running(i) ? runs : work && (!here || !own_path(i)) ? busy : std::string();
  if (original_auto_ && work_ && work_->kind == Work::kOriginal && work_game_ == i) {
    next.action = "cancel", next.input = {{"job", "j" + std::to_string(work_->id)}}, next.why.clear();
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

// The work under way and the background's, UPDATE ALL's rows as the jobs of one press. What ended is not kept yet (step 7).
void Launcher::fill_jobs(state::State* s) {
  const auto key = [](int i) { return i >= 0 ? state::Text(entry(i).key) : state::Text(); };
  const bool rows = (upd_box_ == kRunBox || upd_box_ == kEndBox) && !upd_rows_.empty();
  const std::string press = "g" + std::to_string(job_count_);
  if (job_) {
    const job::View v = job_->view(static_cast<double>(SDL_GetTicks()) / 1000.0);
    s->groups.push_back({press, v.line, v.part, std::clamp(v.fraction, 0.0, 1.0), true});
  }
  for (size_t k = 0; rows && k < upd_rows_.size(); ++k) {
    const UpdateRow& r = upd_rows_[k];
    if (r.state == UpdateRow::kLeft || r.state == UpdateRow::kAsk) continue;  // unticked: nothing asked of it
    static const std::map<int, const char*> kStates = {{UpdateRow::kWaiting, "waiting"}, {UpdateRow::kGoing, "working"}, {UpdateRow::kDone, "done"},
                                                       {UpdateRow::kSkipped, "skipped"}, {UpdateRow::kFailed, "failed"}};
    state::Job j;
    j.id = press + "." + std::to_string(k), j.kind = r.game < 0 ? "launcher_update" : "update", j.game = key(r.game), j.group = press;
    j.status = kStates.at(r.state), j.title = r.name, j.words = update_words(r), j.can_cancel = r.state == UpdateRow::kWaiting || r.state == UpdateRow::kGoing;
    j.to = r.to;
    if (!r.from.empty()) j.from = r.from;
    if (r.state == UpdateRow::kFailed) j.error = state::Error{"", {}, r.why, {}};
    s->jobs.push_back(std::move(j));
  }
  if (work_ && !(rows && upd_at_ >= 0)) {
    static const std::map<int, const char*> kKinds = {
        {Work::kLook, "files_look"}, {Work::kKitLook, "files_look"}, {Work::kInstallIt, "files_install"}, {Work::kKitInstall, "files_install"},
        {Work::kAddDisc, "files_add"}, {Work::kConvert, "movies_convert"}, {Work::kMoveData, "data_move"}, {Work::kRemoveData, "data_remove_old"},
        {Work::kUpdateDownload, "launcher_update"}, {Work::kGameFileCheck, "file_check"}, {Work::kUninstall, "uninstall"}, {Work::kOriginal, "files_download"}};
    state::Job j;
    j.id = "j" + std::to_string(work_->id);
    const bool update = work_->kind == Work::kGameInstall && work_game_ >= 0 && !game_bin(work_game_).empty();
    const auto kind = kKinds.find(work_->kind);
    j.kind = kind != kKinds.end() ? kind->second : update ? "update" : "install";
    switch (work_->kind) {
      case Work::kGameInstall:
      case Work::kOriginal: j.game = key(work_game_); break;
      case Work::kUninstall: j.game = key(page_game_); break;
      case Work::kUpdateDownload:
      case Work::kGameFileCheck: break;
      default: j.game = key(files_game()); break;
    }
    if (job_) j.group = press;
    std::lock_guard<std::mutex> lock(work_->m);
    j.title = work_->title, j.words = work_->progress.stage, j.part = work_->progress.message, j.fraction = std::clamp(work_->progress.fraction, 0.0, 1.0);
    s->jobs.push_back(std::move(j));
  }
  for (const int i : update_queue_) {  // a needed game's turn, or the game's after them
    state::Job j;
    j.id = press + "." + entry(i).key, j.kind = "install", j.game = key(i), j.group = press, j.status = "waiting", j.title = entry(i).name;
    s->jobs.push_back(std::move(j));
  }
  const auto background = [&](const std::string& kind, int i, const std::string& name, bool held) {
    state::Job j;
    j.id = "b." + (i >= 0 ? entry(i).key : std::string("launcher")), j.kind = kind, j.game = key(i), j.background = true;
    j.status = held ? "waiting" : "working", j.title = name, j.code = held ? "held" : "background", j.words = state::sentence(j.code, {{"name", name}});
    s->jobs.push_back(std::move(j));
  };
  if (bg_game_ && !bg_game_->done) background("update", bg_game_->game, entry(bg_game_->game).name, bg_game_->held);
  if (bg_stage_ && !bg_stage_->done) background("launcher_update", -1, "The " + s->name, false);
  for (int i = 0; i < upgrades::update::game_count(); ++i)
    if (update_after_[i] && running(i)) background("update", i, entry(i).name, true), s->jobs.back().background = false;
}

std::optional<state::Finder> Launcher::fill_finder() {
  const bool looks = work_ && (work_->kind == Work::kLook || work_->kind == Work::kKitLook);
  const bool offered = screen_ == kConfirm && confirm_go_ == 1;
  if (screen_ != kSetupScreen && screen_ != kCopies && !offered && !looks) return {};
  const int i = files_game();
  if (i < 0) return {};
  state::Finder f;
  f.game = entry(i).key, f.words = kit_files_ >= 0 ? kit_ask_.find_words : files_pm_ ? kFindWordsPm : kFindWords;
  f.pick_words = kit_files_ >= 0 ? kit_ask_.find_sub : kFindSub, f.searching = looks, f.takes_folder = kit_files_ < 0 || kit_ask_.folders;
  if (screen_ == kCopies)
    for (const Copy& c : copies_)
      f.found.push_back({"c" + std::to_string(f.found.size() + 1), fs::path(c.path).filename().string(), (files_pm_ ? "Pirate's Moon " : "MechWarrior 3 ") + c.version,
                         c.version, c.path, c.in_use, false, c.missing});
  if (offered) f.found.push_back({"c1", found_name_, files_words_, "", "", false, false, {}});
  if (screen_ == kSetupScreen && !status_good_ && !status_.empty()) f.refused = state::Error{"", {}, status_, {}};
  if (kit_files_ < 0 && files_pm_ && !pm_dir_.empty()) {
    if (pm_lacks_music_) f.can_add.push_back("music");
    if (pm_lacks_sounds_) f.can_add.push_back("full-quality sounds");
  } else if (kit_files_ < 0 && !files_pm_ && install_.ok) {
    if (lacks_music_) f.can_add.push_back("music");
    if (lacks_movies_) f.can_add.push_back("movies");
  }
  if (const int g = setup_game(); g >= 0) f.can_download = games_[g].known && games_[g].status.state == rekit::Status::kMissing && can_fetch_original(g);
  return f;
}

std::optional<state::Controls> Launcher::fill_controls() {
  if (screen_ != kControls || ctl_game_ < 0) return {};
  state::Controls c;
  c.game = entry(ctl_game_).key;
  const bool keys = ctl_toml_.has_table(rekit::kKeyboardTable);
  c.devices.push_back({"d0", "Keyboard", keys ? "set_up" : "usual", keys ? "Set up" : "The game's keys"});
  for (const CtlPad& p : ctl_pads_) {
    const bool set = p.gp && ctl_toml_.has_table(std::string(rekit::kDeviceTable) + "." + p.guid);
    c.devices.push_back({"d" + std::to_string(c.devices.size()), p.name, !p.gp ? "unknown" : set ? "set_up" : "usual",
                         !p.gp ? "Not set up: an unknown controller" : set ? "Set up" : "Ready (the game's buttons)"});
  }
  if (ctl_cap_) {
    state::Controls::SettingUp& up = c.setting_up.emplace();
    up.device = "d" + std::to_string(ctl_dev_), up.layout = ctl_generic_, up.stop = ctl_stop_words();
    if (!ctl_cap_->done()) {
      const rekit::CaptureStep& s = ctl_cap_->steps()[ctl_cap_->at()];
      up.words = (s.stick ? "MOVE THE STICK FOR " : "PRESS ") + s.label, up.can_skip = s.skippable;
      up.step = static_cast<int>(ctl_cap_->at()) + 1, up.steps = static_cast<int>(ctl_cap_->steps().size());
    }
  }
  return c;
}

// The question on screen, as step 6 of docs/plan-launcher-core.md will ask it; Vulkan's help is an error there, not one.
std::optional<state::Question> Launcher::question() {
  state::Question q;
  const auto two = [&](const char* yes, const char* yes_words, const char* no_words) {
    q.choices = {{yes, yes_words, "", false}, {"no", no_words, "", false}}, q.start_on = yes, q.back = "no";
  };
  if (quit_box_) {
    q.id = "quit", q.title = "QUIT NOW?", q.lines = {quit_words()};
    q.choices = {{"no", "KEEP GOING", "", false}, {"yes", quit_by_itself_ ? "QUIT" : "QUIT AND STOP", "", !quit_by_itself_}}, q.start_on = q.back = "no";
    return q;
  }
  if (screen_ == kNotes) {
    q.id = "before_play", q.title = "BEFORE YOU PLAY", q.lines = notes_;
    if (files_pm_ ? pm_lacks_music_ || pm_lacks_sounds_ : lacks_music_ || lacks_movies_) q.choices.push_back({"add", "ADD FROM MY DISC", kAddDiscSub, false});
    q.choices.push_back({"yes", "OK", "", false}), q.start_on = "yes", q.back = "no";
    return q;
  }
  if (screen_ == kGamePage && page_confirm_ && page_game_ >= 0) {
    const int i = page_game_;
    const std::string own = own_files(i);
    q.id = "uninstall", q.title = "UNINSTALL " + caps(entry(i).name) + "?";
    q.lines = {"Removes " + (fs::path(game_root(i)) / entry(i).key).make_preferred().string()};
    if (!own.empty()) q.lines.push_back((own_rest_.listed ? "Its game files: " : "No list says which files are the game's, so these stay: ") + own);
    else if (own_path(i) && has(kMw1At)) q.lines.push_back("MechWarrior 1 Remake plays these game files too, so they stay.");
    q.lines.push_back(std::string(games_[i].has_own && !games_[i].linked.empty() ? "Your other copy, " : "Your ") + sdlfe::family::get().saves_words + ", settings and mods stay.");
    q.choices.push_back({"yes", "UNINSTALL", !own.empty() || !own_path(i) ? "Your game files stay" : "", true});
    if (own_rest_.listed) q.choices.push_back({"all", "UNINSTALL AND REMOVE GAME FILES", kept_words(0), true});
    q.choices.push_back({"no", "KEEP IT", "", false}), q.start_on = q.back = "no";
    return q;
  }
  if (screen_ != kConfirm) return {};
  for (size_t at = 0; at != std::string::npos;) {  // its paragraphs
    const size_t end = confirm_text_.find("\n\n", at);
    if (const std::string line = confirm_text_.substr(at, end == std::string::npos ? end : end - at); !line.empty()) q.lines.push_back(line);
    at = end == std::string::npos ? end : end + 2;
  }
  switch (confirm_go_) {
    case 1:
      q.id = "use_files", q.title = "USE THESE GAME FILES?", q.folder = confirm_into_, two("yes", "INSTALL", "BACK");
      q.choices.insert(q.choices.begin(), {"other", found_name_, found_sub_, false});
      return q;
    case 2: q.id = "move_data", two("yes", "MOVE", "BACK"); return q;
    case 3: q.id = "remove_old_data", two("yes", "REMOVE THE OLD COPY", "KEEP IT"), q.choices[0].danger = true, q.start_on = "no"; return q;
    case 6: q.id = "unchecked_file", two("yes", "ADD ANYWAY", "BACK"), q.choices[0].danger = true, q.start_on = "no"; return q;
    case 7: {
      if (place_game_ < 0) return {};
      const upgrades::update::CatalogGame& e = entry(place_game_);
      q.id = "where", two("yes", place_file_ ? "INSTALL" : "DOWNLOAD", "BACK"), q.folder = fs::path(place_.empty() ? games_[place_game_].family : place_).make_preferred().string();
      q.title = place_files_  ? "DOWNLOAD " + caps(e.files_title.empty() ? e.title : e.files_title) + "?"
                : place_file_ ? "INSTALL " + caps(e.name) + " FROM " + caps(fs::u8path(install_file_).filename().string()) + "?"
                              : "DOWNLOAD " + caps(e.name) + " " + upgrades::update::game_version(checks_[place_game_].release.tag) + "?";
      q.lines = {place_files_ ? "The original game files go into the install folder inside this one. Beside the game unless you change it."
                              : "The game and its game files go into this folder. Your " + sdlfe::family::get().saves_words + ", settings and mods stay in your user folder."};
      if (std::string why = place_.empty() ? games_[place_game_].family_why : std::string(); !why.empty())
        why[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(why[0]))), q.lines.push_back(why + ".");
      return q;
    }
    case 8:
      q.id = "no_music", q.title = "NO MUSIC ADDED", two("yes", "PLAY WITHOUT MUSIC", "BACK");
      q.choices.insert(q.choices.begin() + 1, {{"file", "PICK A FILE", "An image, a .zip, or any file of it", false}, {"folder", "PICK A FOLDER", "The disc's, or its image's", false}});
      return q;
    case 9: {
      if (needs_game_ < 0) return {};
      const bool none = needs_missing_.empty();
      q.id = "needs", q.title = "DOWNLOAD " + caps(entry(needs_game_).name) + "?";
      two("yes", none ? "INSTALL ANYWAY" : needs_play_ ? "INSTALL" : "INSTALL ALL", none && needs_play_ ? "BACK" : "CANCEL");
      if (none && needs_play_) q.choices.erase(q.choices.begin()), q.start_on = "no";
      return q;
    }
    default: return {};
  }
}

// notes_get's answer for the page that shows its WHAT'S NEW.
std::optional<state::Notes> Launcher::notes_answer() const {
  using namespace upgrades::update;
  if (screen_ != kGamePage || !page_notes_ || page_confirm_ || page_game_ < 0) return {};
  state::Notes n;
  const CatalogGame& e = entry(page_game_);
  std::string at = e.credit_url;
  if (at.rfind("https://", 0) == 0) at.erase(0, 8);
  n.credit = e.credit.empty() || at.empty() ? e.credit : e.credit + " " + at;
  static const char* const kKinds[] = {"text", "heading", "item", "blank"};
  for (const upgrades::update::Notes& shown : notes_shown(page_game_, &n.words)) {
    state::Notes::Version v{game_version(shown.tag), shown.tag == tag_of(page_game_), {}};
    for (const NoteLine& l : whats_new_lines(shown.text)) v.lines.push_back({kKinds[l.kind], l.text});
    n.versions.push_back(std::move(v));
  }
  return n;
}

state::State Launcher::fill() {
  using GC = upgrades::update::GameCheck;
  state::State s;
  const sdlfe::family::Family& family = sdlfe::family::get();
  s.name = family.launcher, s.title = family.title, s.version = launcher_version();
#if defined(_WIN32)
  s.system = "windows";
#elif defined(__APPLE__)
  s.system = "mac";
#else
  s.system = "linux";
#endif
  for (const GC& c : checks_)
    if (!c.from_catalog && (c.kind == GC::kNewer || c.kind == GC::kUpToDate || c.kind == GC::kNoRelease)) s.online = true;
  if (checks_.offline()) s.online = false;
  s.checking = rechecking_ || checks_.asking() || self_check_;
  if (self_update_) {
    s.update = state::Game::Update{upgrades::update::plain_version(self_update_->release.tag), false};
    s.update_status = !bg_stage_ ? "available" : !bg_stage_->done ? "downloading" : bg_stage_->staged ? "restart" : "available";
  }
  const auto elsewhere = [](const std::string& in, const std::string& usual) {  // data_elsewhere's rule
    std::error_code ec;
    return !usual.empty() && in != usual && !fs::equivalent(in, usual, ec);
  };
  if (kMw3At >= 0) s.data_folders.push_back({{}, o_.write_dir, !o_.write_dir_fixed, elsewhere(o_.write_dir, own::usual_folder())});
  if (kPmAt >= 0 && !o_.pm_write_dir.empty()) s.data_folders.push_back({entry(kPmAt).key, o_.pm_write_dir, true, elsewhere(o_.pm_write_dir, pm_usual())});
  const SDL_WindowFlags window = win_ ? SDL_GetWindowFlags(win_) : 0;
  s.front = window & SDL_WINDOW_INPUT_FOCUS, s.full_screen = window & SDL_WINDOW_FULLSCREEN;
  s.quiet = any_running() || (window & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
  s.picking = asking_ || ask_pending_, s.asking = question().has_value();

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

  const bool graphics = screen_ == kConfirm && confirm_go_ == 4;  // Vulkan's help: an error, not a question (2.4)
  const std::string& said = graphics ? confirm_text_ : status_;
  if (state_said_ != said && !said.empty()) {
    messages_.push_back({messages_.empty() ? 1 : messages_.back().id + 1, !graphics && status_good_ ? "good" : "bad", graphics ? "graphics" : "", said});
    if (messages_.size() > 5) messages_.erase(messages_.begin());
  }
  state_said_ = said;
  s.messages = messages_;
  return s;
}

// Checks (MW3_LAUNCHER_STATE, a file or a folder for one a run): a line of JSON each time something changed, the state
// with, beside it, the question, the notes and every word and button of the screen at that moment (a tool of the family's
// repo compares them). A player's start never fills the state.
void Launcher::save_state() {
  const char* to = sdlfe::family::sdl_env("LAUNCHER_STATE");
  if (!to || !*to) return;
  using state::json_text;
  const auto flag = [](bool v) { return std::string(v ? "true" : "false"); };
  const auto lines = [&](const std::vector<UiLine>& v) {
    std::vector<std::string> out;
    for (const UiLine& l : v) out.push_back(state::json_object({{"kind", json_text(l.kind)}, {"text", json_text(l.text)}}));
    return state::json_array(out);
  };
  const auto panels = [&](const std::vector<UiPanel>& v) {
    std::vector<std::string> out;
    for (const UiPanel& p : v)
      out.push_back(state::json_object({{"title", json_text(p.title)}, {"tag", json_text(p.tag)}, {"eyebrow", json_text(p.eyebrow)}, {"desc", json_text(p.desc)},
                                        {"buttons", json_text(p.buttons)}, {"on", flag(p.on)}, {"lines", lines(p.lines)}}));
    return state::json_array(out);
  };
  UiModel m = model();
  state::State now = fill();
  for (int n = 0; n < 3; ++n) {  // the work's thread moved on in between: both again, so they are of one moment
    UiModel after = model();
    if (after == m) break;
    m = std::move(after), now = fill();
  }
  // The keys of the game the screen is about and of the banner's: a page keeps those itself.
  const std::string about = header_game() >= 0 ? entry(header_game()).key : std::string();
  const std::string picked = screen_ == kMain && sel_panel_ >= 0 ? cover_names_[static_cast<size_t>(sel_panel_)].second : std::string();
  std::vector<std::pair<std::string, std::string>> shown, groups;
  const std::pair<const char*, const std::string*> words[] = {
      {"screen", &m.screen}, {"heading", &m.heading}, {"game", &m.game}, {"title", &m.title}, {"words", &m.words}, {"text", &m.text}, {"path", &m.path},
      {"status", &m.status}, {"status_kind", &m.status_kind}, {"package", &m.package}, {"stage", &m.stage}, {"message", &m.message}, {"percent", &m.percent},
      {"picker", &m.picker}, {"variant", &m.variant}, {"about", &about}, {"picked", &picked}, {"empty", &m.empty}, {"quit", &m.quit}, {"quit_text", &m.quit_text}, {"drop", &m.drop}};
  for (const auto& [k, v] : words) shown.push_back({k, json_text(*v)});
  std::vector<std::string> notes, items;
  for (const std::string& n : m.notes) notes.push_back(json_text(n));
  for (const UiItem& i : m.items)
    items.push_back(state::json_object({{"name", json_text(i.name)}, {"version", json_text(i.version)}, {"state", json_text(i.state)}, {"kind", json_text(i.kind)}}));
  for (const auto& [group, buttons] : m.buttons) {
    std::vector<std::string> out;
    for (const UiButton& b : buttons)
      out.push_back(state::json_object({{"label", json_text(b.label)}, {"sub", json_text(b.sub)}, {"right", json_text(b.right)}, {"tag", json_text(b.tag)},
                                        {"kind", json_text(b.kind)}, {"on", flag(b.on)}}));
    groups.push_back({group, state::json_array(out)});
  }
  shown.push_back({"fraction", std::to_string(m.fraction)});
  shown.push_back({"lines", lines(m.lines)}), shown.push_back({"notes", state::json_array(notes)}), shown.push_back({"items", state::json_array(items)});
  shown.push_back({"banner", panels({m.banner})}), shown.push_back({"rows", panels(m.rows)}), shown.push_back({"files", panels(m.files)});
  shown.push_back({"page_notes", lines(m.page_notes)}), shown.push_back({"buttons", state::json_object(groups)});

  const std::optional<state::Question> asked = question();
  const std::optional<state::Notes> read = notes_answer();
  std::string line = state::json_object({{"interface", std::to_string(state::kInterface)}, {"state", state::to_json(now)}, {"question", asked ? state::to_json(*asked) : "null"},
                                         {"notes", read ? state::to_json(*read) : "null"}, {"shown", state::json_object(shown)}});
  if (line == state_saved_) return;
  static const std::string file = [&] {
    std::error_code ec;
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    return fs::is_directory(to, ec) ? (fs::path(to) / (std::to_string(now) + ".jsonl")).string() : std::string(to);
  }();
  std::ofstream(file, std::ios::app | std::ios::binary) << line << '\n';
  state_saved_ = std::move(line);
}
