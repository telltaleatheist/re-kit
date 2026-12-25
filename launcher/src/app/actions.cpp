// App (app.h): what is asked for by name (docs/plan-launcher-pages.md, 2.3 and 2.4). Each action does what its button
// does; this file only finds it, says no when it can't be done now, and gives the answer once there is one.
#include "app/parts.h"
#include "core/json_text.h"
#include "window/window.h"

namespace sdlfe::app {

namespace {
using core::Json;

constexpr struct { const char *question, *choice; int id; } kButtons[] = {
    {"use_files", "other", kPickOther}, {"use_files", "yes", kGo},        {"move_data", "yes", kMoveGo},     {"remove_old_data", "yes", kRemoveOld},
    {"remove_old_data", "no", kKeepOld}, {"unchecked_file", "yes", kInstallFileGo}, {"where", "yes", kPlaceGo}, {"no_music", "yes", kPlayNoMusic},
    {"no_music", "file", kPickOther},   {"no_music", "folder", kPickFolder}, {"no_music", "no", kBack},      {"needs", "yes", kNeedsGo},
    {"graphics", "yes", kVulkanAgain},  {"before_play", "add", kAddDisc}, {"before_play", "yes", kNotesOk},  {"uninstall", "yes", kUninstallGo},
    {"uninstall", "all", kUninstallAll}, {"uninstall", "no", kBack},      {"quit", "no", kQuitStay},         {"quit", "yes", kQuitStop}};

std::string words_of(const std::string& code, int game = -1) { return state::sentence(code, {{"name", game >= 0 ? entry(game).name : std::string()}}); }
std::string words_of_launcher(const std::string& code) { return state::sentence(code, {{"name", "the " + sdlfe::family::get().launcher}}); }
std::string held() { return state::json_object({{"ok", "true"}, {"held", "true"}}); }
std::string ok(int job = 0) { return rekit::window::ok(job ? "j" + std::to_string(job) : std::string()); }
// The number after `mark` ("j7", "c2", "d0"), -1 when it is anything else.
int number_of(const std::string& id, char mark) {
  if (id.size() < 2 || id.size() > 8 || id[0] != mark || !std::all_of(id.begin() + 1, id.end(), [](char c) { return c >= '0' && c <= '9'; })) return -1;
  return std::atoi(id.c_str() + 1);
}
}  // namespace

int App::button_of(const std::string& question, const std::string& choice) {
  for (const auto& b : kButtons)
    if (question == b.question && choice == b.choice) return b.id;
  return kBack;
}

// A refusal is a message too, so that a page which only draws the state still shows it.
std::string App::refused(const std::string& code, const std::string& words) {
  if (!words.empty()) add_message("bad", code, words), state_said_ = status_;
  return rekit::window::refused(code, words);
}

// One function an action. Its answer, or none yet: then settle() finds it, or whoever is asked.
struct App::Actions {
  using Answer = std::optional<std::string>;
  struct Call {
    App& a;
    const Json& in;
    int game;  // the input's, -1 none named
    const Give& give;
    const Json* at(const char* key) const {
      const Json* v = in.at(key);
      return v && v->type != Json::kNull ? v : nullptr;
    }
    std::string text(const char* key) const { return at(key) ? at(key)->s : std::string(); }
  };
  static constexpr const char* kBad = "bad_input";

  // Why the game's `action` can't be asked for now: what its `can` says; when it doesn't apply, `code` and its words.
  static Answer no(Call& c, const char* action, const std::string& code, const std::string& words = {}) {
    for (const state::Can& can : c.a.fill_game(c.game, "").can) {
      if (can.action != action || can.can) continue;
      if (!can.code.empty()) return c.a.refused(can.code, can.why);
      return c.a.refused(code, words.empty() ? words_of(code, c.game) : words);
    }
    return {};
  }
  static bool here(const Call& c) { return !c.a.game_bin(c.game).empty(); }
  static Answer busy(Call& c) { return c.a.work() ? Answer(c.a.refused("busy", words_of("busy"))) : Answer(); }
  // The same asked for again while it is under way: its job.
  static Answer already(Call& c, core::Job::Kind kind) {
    const core::Job* j = c.a.work();
    return j && j->kind == kind && j->game == c.game ? Answer(ok(j->id)) : Answer();
  }

  static Answer play(Call& c) {
    if (Answer w = no(c, "play", "not_installed")) return w;
    c.a.leave_screens();
    c.a.activate(c.game == kMw3At ? static_cast<int>(kMw3) : c.game == kPmAt ? static_cast<int>(kPm) : c.game == kMw1At ? static_cast<int>(kMw1) : kKitPlay + c.game);
    return {};
  }
  static Answer install(Call& c) {
    if (Answer w = already(c, core::Job::kGameInstall)) return w;
    if (Answer w = no(c, "install", "no_release", entry(c.game).name + (here(c) ? " is installed already." : " isn't out yet."))) return w;
    c.a.leave_screens(), c.a.install_game(c.game);
    return {};
  }
  // Its program's answer first, when it is being asked: the work needs it, and no page stands still for it.
  static bool asks_first(Call& c, Answer (*again)(Call&)) {
    App& a = c.a;
    if (!a.wanted_ || !a.games_[c.game].checking || !a.games_.asking(c.game)) return false;
    a.wanted_->asks_first = true;
    a.then_[c.game] = [&a, game = c.game, again, in = std::make_shared<Json>(c.in)] {
      if (!a.wanted_ || !a.wanted_->asks_first) return;
      a.wanted_->asks_first = false;
      Call same{a, *in, game, a.wanted_->gives.front()};
      if (const Answer now = again(same)) {
        const Wanted w = std::move(*a.wanted_);
        a.wanted_.reset();
        for (const Give& g : w.gives) g(*now);
      }
    };
    return true;
  }
  static Answer update(Call& c) {
    if (Answer w = already(c, core::Job::kGameInstall)) return w;
    if (c.a.installs_.waits(c.game)) return held();
    if (const core::Job* j = c.a.jobs_.updating(c.game)) return j->held ? held() : rekit::window::ok("b." + entry(c.game).key);  // it comes by itself: joined
    if (Answer w = no(c, "update", here(c) ? "no_release" : "not_installed")) return w;
    if (asks_first(c, update)) return {};
    c.a.leave_screens(), c.a.install_game(c.game);
    return {};
  }
  static Answer update_all(Call& c) {
    App& a = c.a;
    bool launcher = c.at("launcher")->b;
    if (Answer w = a.upd_box_ == kRunBox ? Answer(a.refused("busy", words_of("busy"))) : busy(c)) return w;
    std::set<int> games;
    for (const Json& key : c.at("games")->items) {
      upgrades::update::Game g;
      if (!upgrades::update::game_of_key(key.s, &g)) return a.refused(kBad, "There is no game " + key.s.substr(0, 60) + ".");
      games.insert(static_cast<int>(g));
    }
    if (games.empty() && !launcher) return a.refused(kBad, "Nothing was named to update.");
    const bool pages = launcher && !a.own_update_.newer() && a.pages_offered();  // no newer launcher, but newer pages for this one
    if (launcher && !pages && !a.own_update_.newer()) return a.refused("no_release", words_of_launcher("no_release"));
    const std::vector<int> have = a.game_updates();
    for (int g : games)
      if (std::find(have.begin(), have.end(), g) == have.end()) return a.refused("no_release", words_of("no_release", g));
    const bool asked = pages && a.ask_pages();
    if (pages && games.empty()) return asked ? ok() : a.refused("no_release", words_of_launcher("no_release"));
    if (const std::string why = launcher && !pages ? a.own_update_.cannot() : std::string(); !why.empty()) {  // the games go without it
      if (games.empty()) return a.refused("not_allowed", why);
      a.add_message("bad", "not_allowed", why), launcher = false;
    }
    a.leave_screens(), a.open_update_box();
    bool any = false;
    for (UpdateRow& r : a.upd_rows_) r.ticked = r.can_tick() && (r.game < 0 ? launcher : games.count(r.game) > 0), any = any || r.ticked;
    if (!any) {  // all of them run, or go only by their own UPDATE
      const int g = *games.begin();
      const bool runs = a.running(g);
      a.upd_box_ = kNoBox, a.upd_rows_.clear();
      return a.refused(runs ? "running" : "needs_admin", runs ? words_of("running", g) : entry(g).name + " is installed for all users: update it on its own.");
    }
    a.update_all_go();
    return ok();
  }
  static Answer uninstall(Call& c) {
    if (Answer w = already(c, core::Job::kUninstall)) return w;
    if (Answer w = no(c, "uninstall", "not_installed")) return w;
    if (asks_first(c, uninstall)) return {};
    c.a.leave_screens();
    c.a.page_game_ = c.game, c.a.page_confirm_ = true, c.a.screen_ = kGamePage;
    c.a.read_own_rest(), c.a.changed();
    return {};
  }

  static Answer cancel(Call& c) {
    App& a = c.a;
    const std::string id = c.at("job") ? c.text("job") : c.text("group");
    if (id.empty()) return a.refused(kBad, "It needs job or group.");
    core::Job* j = a.work();
    const std::string press = "g" + std::to_string(a.job_count_);
    // A press's jobs stop together, as its CANCEL does.
    const bool pressed = (id == press || id.rfind(press + ".", 0) == 0) && (a.job_ || a.upd_box_ == kRunBox);
    if (pressed || (j && number_of(id, 'j') == j->id)) {
      if (!a.can_cancel()) return a.refused("too_late", words_of("too_late"));
      if (a.upd_box_ == kRunBox) a.activate(kUpdateCancel);
      else a.activate(kCancel);
      return ok();
    }
    if (id.rfind("b.", 0) == 0) {
      if (core::Job* own = a.jobs_.now(core::Job::kOwnDownload); own && id == "b.launcher" && !own->done) return own->stop(), ok();
      for (int i = 0; i < upgrades::update::game_count(); ++i) {
        if (id != "b." + entry(i).key) continue;
        if (a.installs_.waits(i)) return a.installs_.drop_waiting(i, "canceled"), a.changed(), ok();
        core::Job* b = a.jobs_.now(core::Job::kBackground);
        if (b && b->game == i && !b->done && !a.jobs_.being_put(i)) return b->stop(), ok();
      }
    }
    return a.refused("too_late", words_of("too_late"));
  }
  static Answer job_close(Call& c) {  // UPDATE ALL's go together; a quiet update's, once it has ended
    App& a = c.a;
    const std::string id = c.text("job");
    for (int i = -1; i < upgrades::update::game_count(); ++i) {
      if (id != "b." + (i >= 0 ? entry(i).key : std::string("launcher"))) continue;
      (i >= 0 ? a.auto_failed_[i] : a.own_failed_) = {};
      a.came_in_.drop(a.o_.write_dir, i >= 0 ? entry(i).key : std::string());
      a.save([&a] { a.came_in_.write(a.o_.write_dir); });
      return a.changed(), ok();
    }
    const bool pressed = id.rfind("g" + std::to_string(a.job_count_) + ".", 0) == 0;
    if (pressed && a.upd_box_ == kEndBox) a.activate(kUpdateClose);
    else if ((pressed && a.job_) || (a.work() && number_of(id, 'j') == a.work()->id)) return a.refused("busy", words_of("busy"));
    return ok();
  }

  static Answer pick_for(Call& c, const char* action, int what) {
    if (Answer w = no(c, action, "no_uninstaller", words_of("with_launcher", c.game))) return w;
    c.a.leave_screens();
    c.a.page_game_ = c.game;
    c.a.pick_file(what, what == kInstallFile ? Picks::kDownload : Picks::kAny);
    return {};
  }
  static Answer install_file(Call& c) { return pick_for(c, "install_file", kInstallFile); }
  static Answer locate(Call& c) { return pick_for(c, "locate", kGameLocate); }
  static Answer unlink(Call& c) {
    if (Answer w = no(c, "unlink", here(c) ? kBad : "not_installed", here(c) ? entry(c.game).name + " isn't linked." : "")) return w;
    c.a.leave_screens();
    c.a.page_game_ = c.game, c.a.unlink_game();
    return {};
  }
  static Answer open_folder(Call& c) {
    if (c.game < 0) return c.a.open(c.a.o_.write_dir), ok();  // "data"
    const state::Game g = c.a.fill_game(c.game, "");
    if (!g.installed) return c.a.refused("not_installed", words_of("not_installed", c.game));
    // A linked copy's is its program: never opened itself, that would start it.
    const std::string& at = g.installed->folder;
    return c.a.open(g.installed->from == "linked" ? fs::path(at).parent_path().string() : at), ok();
  }
  static Answer configure(Call& c) {
    if (Answer w = no(c, "configure", here(c) ? "too_old" : "not_installed", here(c) ? "This " + entry(c.game).name + " has no settings window to open from here." : "")) return w;
    c.a.configure_game(c.game);
    return {};
  }

  static Answer files_open(Call& c) {
    if (Answer w = no(c, "files_open", !here(c) ? "not_installed" : c.a.games_[c.game].known ? "too_old" : "no_answer")) return w;
    c.a.leave_screens(), c.a.open_files(c.game);
    if (c.game == kMw3At) c.a.notes_refresh();  // what its copy lacks: can_add
    return {};
  }
  static bool finder_open(const Call& c) { return c.a.screen_ == kSetupScreen || c.a.screen_ == kCopies; }
  static Answer files_close(Call& c) {
    if (finder_open(c) && c.a.files_game() == c.game) c.a.leave_screens(), c.a.changed();
    return ok();
  }
  // What the finder can do needs it open, and nothing at work.
  static Answer finder_no(Call& c) {
    if (Answer w = busy(c)) return w;
    return finder_open(c) && c.a.files_game() >= 0 ? Answer() : Answer(c.a.refused(kBad, words_of("nothing_open")));
  }
  static Answer files_search(Call& c) {
    if (Answer w = finder_no(c)) return w;
    const int g = c.a.files_game();
    if (!own_path(g)) return c.a.search(), std::nullopt;
    c.a.kit_ask(g, kReadNotes);  // where its files are now, first
    c.a.then_[g] = [&a = c.a, g] {
      if ((a.screen_ == kSetupScreen || a.screen_ == kCopies) && a.files_game() == g && !a.work()) a.search();
    };
    return ok();
  }
  static Answer kind_no(Call& c) {
    const std::string kind = c.text("kind");
    return kind == "file" || kind == "folder" ? Answer() : Answer(c.a.refused(kBad, "kind is file or folder."));
  }
  static Answer files_pick(Call& c) {
    if (Answer w = kind_no(c)) return w;
    if (Answer w = finder_no(c)) return w;
    const bool folder = c.text("kind") == "folder";
    if (folder && !c.a.find_words(c.a.files_game()).folders) return c.a.refused(kBad, "This game takes a file, not a folder.");
    c.a.activate(folder ? kPickFolder : kPickFile);
    return {};
  }
  static Answer files_use(Call& c) {
    if (Answer w = finder_no(c)) return w;
    const int n = number_of(c.text("found"), 'c');
    if (c.a.screen_ != kCopies || n < 1 || static_cast<size_t>(n) > c.a.finder_.copies().size()) return c.a.refused(kBad, "There is no such copy in the list.");
    c.a.told(c.a.finder_.use(static_cast<size_t>(n - 1)));
    return {};
  }
  static Answer files_add(Call& c) {
    if (Answer w = kind_no(c)) return w;
    if (Answer w = finder_no(c)) return w;
    const std::optional<state::Finder> f = c.a.fill_finder();
    if (!f || f->can_add.empty()) return c.a.refused(kBad, entry(c.a.files_game()).name + " lacks nothing that its disc has.");
    if (c.text("kind") == "folder") c.a.pick_folder(kAddDisc);
    else c.a.activate(kAddDisc);
    return {};
  }
  static Answer files_download(Call& c) {
    if (Answer w = already(c, core::Job::kOriginal)) return w;
    if (Answer w = no(c, "files_download", here(c) ? kBad : "not_installed", here(c) ? "There are no game files of " + entry(c.game).name + " to download." : "")) return w;
    App& a = c.a;
    a.leave_screens();
    a.page_game_ = c.game;
    a.ask_where(core::Where::kFiles, c.game, a.games_[c.game].files_place.empty() ? a.game_root(c.game) : a.games_[c.game].files_place);
    return {};
  }

  static Answer notes_get(Call& c) {
    App& a = c.a;
    a.mark_seen(c.game);
    a.start_notes_ask(c.game);
    if (!a.notes_ask_ || a.notes_ask_->game != c.game) return notes(a, c.game);
    a.notes_wanted_.push_back({c.game, c.give});
    return {};
  }
  static std::string notes(App& a, int game) {
    const state::Notes n = a.notes_of(game);
    if (n.versions.empty() && a.checks_[game].kind == upgrades::update::GameCheck::kFailed) return a.refused("offline", n.words);
    return "{\"ok\": true, " + state::to_json(n).substr(1);
  }

  static const settings::Key* setting_of(Call& c) {
    for (const settings_list::Row& r : settings_list::rows())
      for (const settings::Key& k : settings::keys())
        if (k.id == r.id && c.text("key") == k.name) return &k;
    return nullptr;
  }
  static Answer keep_setting(Call& c, const settings::Key& k, double value) {
    std::vector<std::string> lines;
    const bool saved = c.a.save_setting(k.id, value, &lines);
    std::printf(REKIT_LOG "launcher: setting %s: %s%s\n", k.name, settings::on(k.id) ? "on" : "off", saved ? ", saved" : ", not saved");
    for (const std::string& l : lines) std::printf(REKIT_LOG "launcher: settings: %s\n", l.c_str());
    c.a.changed();
    return saved ? ok() : c.a.refused("failed", words_of("not_saved"));
  }
  static Answer setting_set(Call& c) {
    const settings::Key* k = setting_of(c);
    if (!k || !c.at("value") || c.at("value")->type != Json::kBool) return c.a.refused(kBad, k ? "This setting is on or off." : "There is no such setting.");
    return keep_setting(c, *k, c.at("value")->b ? 1 : 0);
  }
  static Answer setting_reset(Call& c) {
    const settings::Key* k = setting_of(c);
    return k ? keep_setting(c, *k, k->def) : Answer(c.a.refused(kBad, "There is no such setting."));
  }

  static Answer controls_open(Call& c) {
    if (Answer w = no(c, "controls_open", here(c) ? "too_old" : "not_installed", here(c) ? "This version of " + entry(c.game).name + " has no controller setup here: update it first." : "")) return w;
    c.a.leave_screens(), c.a.open_controls(c.game);
    return {};
  }
  static Answer controls_start(Call& c) {
    if (c.a.screen_ != kControls || (c.game >= 0 && c.game != c.a.controllers_.game())) return c.a.refused(kBad, "Open the game's controllers first.");
    if (const auto w = c.a.controllers_.start(number_of(c.text("device"), 'd'))) return c.a.refused(w->code, w->words);
    return ok();
  }
  static Answer controls_cancel(Call& c) { return c.a.controllers_.cancel("CANCEL"), ok(); }
  static Answer controls_close(Call& c) {
    if (c.a.screen_ == kControls) c.a.leave_screens(), c.a.changed();
    return ok();
  }

  static Answer data_move(Call& c) {
    App& a = c.a;
    const std::string to = c.text("to");
    if (to != "pick" && to != "usual") return a.refused(kBad, "to is pick or usual.");
    const int g = c.game < 0 ? kMw3At : c.game;  // Pirate's Moon has one of its own
    if (g >= 0 && g != kMw3At && g != kPmAt) return a.refused(kBad, entry(g).name + " has no data folder of its own to move.");
    if (g < 0 || (g == kMw3At && a.o_.write_dir_fixed) || (g == kPmAt && a.pm_wd().empty())) return a.refused(kBad, "This launcher's data folder can't be moved.");
    if (Answer w = busy(c)) return w;
    if (a.running(g)) return a.refused("running", words_of("running", g));
    a.leave_screens();
    a.files_pm_ = g == kPmAt;
    if (to == "pick") a.pick_folder(kDataPick);
    else a.ask_move(a.files_usual());
    return {};
  }
  static Answer check_updates(Call& c) {
    if (!c.a.rechecking_) {
      if (Answer w = busy(c)) return w;
      c.a.recheck();
    }
    c.a.checks_wanted_.push_back(c.give);
    return {};
  }
  static Answer update_launcher(Call& c) {
    if (Answer w = already(c, core::Job::kUpdateDownload)) return w;
    if (c.a.own_update_.staging()) return rekit::window::ok("b.launcher");  // joined
    if (!c.a.own_update_.newer() && c.a.pages_offered() && c.a.ask_pages()) return ok();
    if (Answer w = busy(c)) return w;
    if (!c.a.own_update_.newer()) return c.a.refused("no_release", words_of_launcher("no_release"));
    c.a.leave_screens();
    c.a.upd_box_ = kNoBox, c.a.upd_rows_.clear();
    if (const auto w = c.a.own_update_.install()) return c.a.refused(w->code, w->words);
    return {};
  }
  static Answer open_link(Call& c) {  // a game's credit, or a banner item's own link; the catalog's other links are to come
    upgrades::update::Game g;
    std::string at;
    if (c.text("link") == "credit" && upgrades::update::game_of_key(c.text("item"), &g)) at = upgrades::update::catalog_game(g).credit_url;
    if (c.text("link") == state::kBannerLink)
      for (const rekit::LauncherBanner* b : banner_items())
        if (b->key == c.text("item")) at = b->link;
    if (at.rfind("https://", 0) != 0) return c.a.refused("no_link", words_of("no_link"));
    return c.a.open(at), ok();
  }
  static Answer banner_hide(Call& c) {
    const std::string item = c.text("item");
    const auto all = banner_items();
    if (!item.empty() && std::none_of(all.begin(), all.end(), [&](const rekit::LauncherBanner* b) { return b->key == item; })) return c.a.refused(kBad, "The banner has no such item.");
    bool saved = false;
    if (!c.a.locks_->save_now([&] { saved = c.a.banner_hidden_.set(c.a.o_.write_dir, item.empty() ? core::BannerHidden::kAll : item, c.at("hidden")->b); }))
      return c.a.refused("busy_elsewhere", words_of("store_busy"));
    return saved ? ok() : c.a.refused("failed", words_of("not_saved"));
  }
  static Answer message_close(Call& c) {
    const double id = std::atof(c.text("id").c_str());
    std::vector<state::Message>& all = c.a.messages_;
    all.erase(std::remove_if(all.begin(), all.end(), [id](const state::Message& m) { return m.id == id; }), all.end());
    return ok();
  }
  static Answer store_set(Call& c) {
    using R = core::Store::Result;
    R r = R::kNotSaved;
    if (!c.a.locks_->save_now([&] { r = c.a.store_.set(c.a.o_.write_dir, c.text("key"), core::text_of(*c.in.at("value"))); }))
      return c.a.refused("busy_elsewhere", words_of("store_busy"));
    if (r == R::kDone) return ok();
    return c.a.refused(r == R::kFull ? "store_full" : r == R::kNotJson ? kBad : "failed", words_of(r == R::kFull ? "store_full" : "not_saved"));
  }
  static Answer quit(Call& c) {
    if (!c.a.quit_box_) c.a.ask_quit("asked for");
    c.a.quits_wanted_.push_back(c.give);
    return {};
  }

  // How it goes beside one that waits for the player. kAsks may ask something itself, or change the screens: refused
  // while a question or the file window is open; it takes the place of one that waits for a program's answer.
  enum Beside { kAsks, kAlong };
  struct Known {
    const char* name;
    Beside beside;
    Answer (*run)(Call&);  // null: the interface names it, this launcher hasn't it yet
  };
  static const Known kAll[];
};

const App::Actions::Known App::Actions::kAll[] = {
    {"play", kAsks, play}, {"install", kAsks, install}, {"update", kAsks, update}, {"update_all", kAsks, update_all}, {"uninstall", kAsks, uninstall},
    {"cancel", kAlong, cancel}, {"job_close", kAlong, job_close}, {"install_file", kAsks, install_file}, {"locate", kAsks, locate},
    {"unlink", kAsks, unlink}, {"open_folder", kAlong, open_folder}, {"configure", kAsks, configure}, {"files_open", kAsks, files_open},
    {"files_close", kAsks, files_close}, {"files_search", kAsks, files_search}, {"files_pick", kAsks, files_pick}, {"files_use", kAsks, files_use},
    {"files_add", kAsks, files_add}, {"files_download", kAsks, files_download}, {"notes_get", kAlong, notes_get}, {"setting_set", kAlong, setting_set},
    {"setting_reset", kAlong, setting_reset}, {"controls_open", kAsks, controls_open}, {"controls_start", kAlong, controls_start},
    {"controls_cancel", kAlong, controls_cancel}, {"controls_close", kAsks, controls_close}, {"data_move", kAsks, data_move},
    {"check_updates", kAlong, check_updates}, {"update_launcher", kAsks, update_launcher}, {"open_link", kAlong, open_link},
    {"banner_hide", kAlong, banner_hide},
    {"message_close", kAlong, message_close}, {"store_set", kAlong, store_set}, {"quit", kAlong, quit}};

void App::act(const std::string& name, const std::string& input, Give give) {
  by_name_ = true;
  bool known = false;
  const std::string wrong = rekit::window::check_action(name, input, &known);
  const Actions::Known* does = nullptr;
  for (const Actions::Known& k : Actions::kAll)
    if (name == k.name && k.run) does = &k;
  if (!known || !does) return give(rekit::window::refused("unknown_action", known ? "this launcher has no action " + name : wrong));
  if (!wrong.empty()) return give(rekit::window::refused("bad_input", wrong));
  if (done_) return give(rekit::window::refused("canceled", "The launcher is closing."));
  Json in;
  upgrades::update::detail::Reader(input).value(&in);
  int game = -1;
  if (const Json* g = in.at("game"); g && g->type == Json::kString && !(name == "open_folder" && g->s == "data")) {
    upgrades::update::Game of;
    if (!upgrades::update::game_of_key(g->s, &of)) return give(rekit::window::refused("bad_input", "There is no game " + g->s.substr(0, 60) + "."));
    game = static_cast<int>(of);
  }
  const bool asks = does->beside == Actions::kAsks;
  if (asks) {
    if (wanted_ && wanted_->name == name && wanted_->input == input) return wanted_->gives.push_back(std::move(give));  // asked for twice: one answer for both
    if (asking() || picking() || (wanted_ && work())) return give(refused("busy", words_of("not_now")));
    if (wanted_) {  // it waits for a program: left, as when another button is pressed
      const Wanted left = std::move(*wanted_);
      wanted_.reset(), needs_wait_ = -1, end_wait(0);
      if (finder_.asking()) finder_.close();
      if (controllers_.asking()) controllers_.close();
      for (const Give& g : left.gives) g(rekit::window::refused("canceled", ""));
    }
    wanted_ = Wanted{name, input, game, {give}, jobs_.last(), status_};
    refusal_.clear();
  }
  Actions::Call call{*this, in, game, give};
  if (const auto now = does->run(call)) {
    if (!asks) {
      give(*now);
    } else {
      const Wanted w = std::move(*wanted_);
      wanted_.reset();
      for (const Give& g : w.gives) g(*now);
    }
  }
  if (wanted_ && picking()) wanted_->picks = true;
  settle();
}

bool App::answer(const std::string& question, const std::string& choice) {
  const std::optional<state::Question> q = this->question();
  if (!q || q->id != question || picking()) return false;
  const bool folder = choice == kChangeFolder && q->folder, back = choice == q->back;
  if (!folder && !back && std::none_of(q->choices.begin(), q->choices.end(), [&](const auto& c) { return c.id == choice; })) return false;
  by_name_ = true;
  if (wanted_ && question != "quit") wanted_->said_no = back, wanted_->picks = false;
  if (folder) {
    activate(kInstallTo);
  } else if (question == "before_play" && back) {  // nothing starts; today's screens have no way back there
    play_after_notes_ = pm_after_notes_ = false;
    status_.clear(), screen_ = kMain, changed();
  } else {
    activate(button_of(question, choice));
  }
  if (wanted_ && picking()) wanted_->picks = true;
  settle();
  return true;
}

// The screens an action leaves behind it.
void App::leave_screens() {
  if (screen_ == kSetupScreen || screen_ == kCopies) finder_.close(), from_files_ = false, files_page_ = -1;
  if (screen_ == kControls) controllers_.close();
  if (screen_ != kWorking) screen_ = kMain, status_.clear();
}

bool App::still_open() const {
  return wanted_->asks_first || asking() || picking() || wait_.on() || needs_wait_ >= 0 || (finder_.asking() && wanted_->name != "files_search") || controllers_.asking() ||
         (work() && work()->kind == core::Job::kGameFileCheck);
}

// Each turn, once anything was asked for by name: what has come to its end is answered, and no screen of today's stays
// open over nothing.
void App::settle() {
  if (!by_name_) return;
  const auto all = [](std::vector<Give>& gives, const std::string& said) {
    for (const Give& g : std::exchange(gives, {})) g(said);
  };
  if (done_) {
    const std::string closing = rekit::window::refused("canceled", "The launcher is closing.");
    all(quits_wanted_, ok()), all(checks_wanted_, closing);
    if (wanted_) {
      std::vector<Give> gives = std::move(wanted_->gives);
      wanted_.reset(), all(gives, closing);
    }
    for (const auto& [game, give] : std::exchange(notes_wanted_, {})) give(closing);
    return;
  }
  if (!quit_box_ && !quits_wanted_.empty()) all(quits_wanted_, rekit::window::refused("declined", ""));
  if (!rechecking_ && !checks_wanted_.empty()) {
    if (const bool said = !status_good_ && status_.rfind("Couldn't check", 0) == 0; said || checks_.offline())  // offline, but one was out before
      all(checks_wanted_, refused("offline", said ? status_ : "Couldn't check for updates. Check your connection and try again."));
    else all(checks_wanted_, ok());
  }
  for (size_t k = 0; k < notes_wanted_.size();) {
    if (notes_ask_ && notes_ask_->game == notes_wanted_[k].first) {
      ++k;
      continue;
    }
    const auto [game, give] = notes_wanted_[k];
    notes_wanted_.erase(notes_wanted_.begin() + static_cast<std::ptrdiff_t>(k));
    give(Actions::notes(*this, game));
  }
  if (wanted_ && work() && work()->kind == core::Job::kGameFileCheck) wanted_->job = work()->id;  // its look at the file: no answer yet
  if (wanted_ && !still_open()) {
    Wanted w = std::move(*wanted_);
    wanted_.reset();
    const auto* graphics = asked<core::Graphics>();
    const bool play = w.name == "play", played = !play || running(w.game);
    std::string said;
    if (graphics) said = refused("graphics", graphics->words);
    else if (jobs_.last() > w.job) said = ok(jobs_.last());
    else if (w.held) said = held();
    else if (!refusal_.empty()) said = refused(refusal_, status_);
    else if (w.said_no || w.picks) said = rekit::window::refused("declined", "");
    else if (!played && screen_ == kSetupScreen) said = refused("needs_files", words_of("needs_files", w.game));
    else if (!status_good_ && !status_.empty() && status_ != w.status) said = refused("failed", status_);
    else said = played ? ok() : refused("failed", entry(w.game).name + " wasn't started.");
    if (play && screen_ == kSetupScreen) leave_screens(), changed();
    all(w.gives, said);
    if (wanted_) return;  // something asked for by whoever got the answer
  }
  keep_message();
  if (!asking() && !picking() && !work() && screen_ != kMain && screen_ != kSetupScreen && screen_ != kCopies && screen_ != kControls)
    asked_ = {}, screen_ = kMain, changed();
  if (screen_ == kMain && !finder_.asking() && finder_.game() >= 0) finder_.close();
  if (screen_ != kControls && !controllers_.asking() && controllers_.game() >= 0) controllers_.close();
}

}  // namespace sdlfe::app
