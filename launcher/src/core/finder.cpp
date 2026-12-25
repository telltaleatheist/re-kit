#include "core/finder.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <utility>

namespace sdlfe::core {
namespace {
using rekit::SetupMessage;

const char kNoAnswer[] = "its setup did not answer.";
Refused too_old() { return {"too_old", ""}; }  // its update sets its files up
Refused busy() { return {"busy", "Wait until the work under way has ended."}; }
own::Result stopped() {
  own::Result r;
  return r.cancelled = true, r.summary = "Stopped.", r;
}
own::Progress progress_of(const SetupMessage& m) { return own::Progress{m.stage, m.fraction, m.message}; }
std::string join(const std::vector<std::string>& v, const char* between) {
  std::string out;
  for (const std::string& w : v) out += (out.empty() ? "" : between) + w;
  return out;
}
}  // namespace

#define LOOK(f) \
  if (!f) none.push_back(#f)
std::vector<std::string> SetupWork::missing() const {
  std::vector<std::string> none;
  LOOK(setup);
  LOOK(claim);
  LOOK(expect);
  LOOK(keep);
  LOOK(undo);
  return none;
}
std::vector<std::string> FinderEvents::missing() const {
  std::vector<std::string> none;
  LOOK(about);
  LOOK(here);
  LOOK(make_room);
  LOOK(opened);
  LOOK(not_opened);
  LOOK(work_begins);
  LOOK(listed);
  LOOK(nothing_found);
  LOOK(refused);
  LOOK(offered);
  LOOK(in_place);
  LOOK(installed);
  LOOK(added);
  return none;
}
#undef LOOK

Finder::Finder(Jobs* jobs, SetupWork work, FinderEvents events) : jobs_(jobs), work_(std::move(work)), on_(std::move(events)), missing_(work_.missing()) {
  for (std::string& n : on_.missing()) missing_.push_back(std::move(n));
}

std::optional<Refused> Finder::unfit(bool asked_right) const {
  if (!missing_.empty()) return Refused{"failed", "This launcher can't set up a game's files: a part of it is missing. Download the launcher again."};
  if (!asked_right) return Refused{"bad_input", ""};
  return {};
}

std::optional<Refused> Finder::open(int game, bool play) {
  if (auto no = unfit(game >= 0)) return no;
  const FinderGame g = on_.about(game);
  if (!g.older && jobs_->being_put(game)) return busy();
  close();
  if (g.older) {
    if (!g.serves) return too_old();
    set_game(game), play_ = play;
    on_.opened(game, play);
    return {};
  }
  ask(game, g, {"--describe"}, g.describe_seconds, [this, game, name = g.name, play](const Ask& a) {
    if (!a.answered || !a.said.ok)
      return on_.not_opened(game, {a.answered ? "failed" : "no_answer", name + ": " + (a.said.summary.empty() ? kNoAnswer : a.said.summary), false});
    game_ = game, play_ = play, words_ = a.said;
    on_.opened(game, play);
  });
  return {};
}

void Finder::set_game(int game) {
  if (game < 0 || game == game_ || !missing_.empty()) return;
  close();
  game_ = game, words_ = on_.about(game).words;
}

void Finder::close() {
  drop_ask();
  if (const Job* j = jobs_->now(); j && !j->done && (j->kind == Job::kLook || j->kind == Job::kKitLook)) jobs_->give_up();
  ++open_, game_ = -1, play_ = searched_ = false;
  words_ = {}, copies_.clear(), offered_.reset(), refused_.reset(), folder_.clear();
}

bool Finder::searching() const {
  const Job* j = jobs_->now();
  return (ask_ && game_ >= 0) || (j && (j->kind == Job::kLook || j->kind == Job::kKitLook));
}

std::optional<Refused> Finder::search() {
  if (auto no = unfit(game_ >= 0)) return no;
  const FinderGame g = on_.about(game_);
  if (g.older && jobs_->being_put(game_)) return busy();
  refused_.reset();
  if (!g.older) return look(g, "", true);
  const int game = game_, open = open_;
  const Here h = on_.here(game);
  if (open_ != open || h.what == Here::kDone) return {};
  if (h.what == Here::kLook) return look(g, h.path, true);
  if (h.what == Here::kList) return list();
  if (!g.serves) return not_found(game), std::nullopt;
  ask(game, g, {"--search"}, g.search_seconds, [this, game, g](const Ask& a) {
    if (!a.answered || !a.said.ok || a.said.path.empty()) return not_found(game);
    if (const auto no = look(g, a.said.path, true)) refuse(game, *no);
  });
  return {};
}

std::optional<Refused> Finder::pick(const std::string& path) {
  if (auto no = unfit(game_ >= 0 && !path.empty())) return no;
  return look(on_.about(game_), path, false);
}

std::optional<Refused> Finder::use(size_t copy) {
  if (copy >= copies_.size()) return Refused{"bad_input", ""};
  if (copies_[copy].in_use) return {};
  return pick(std::string(copies_[copy].path));
}

std::optional<Refused> Finder::list() {
  if (auto no = unfit(game_ >= 0)) return no;
  const int game = game_;
  const FinderGame g = on_.about(game);
  if (g.extras && jobs_->being_put(game)) return busy();
  copies_.clear();
  if (!g.extras) return searched_ = true, on_.listed(game), std::nullopt;
  ask(game, g, {"--copies"}, 60, [this, game, key = g.key](const Ask& a) {
    copies_ = a.copies, searched_ = true;
    for (const Copy& c : copies_)
      std::printf(REKIT_LOG "launcher: copy %s: %s%s%s\n", c.path.c_str(), c.version.c_str(), c.in_use ? ", in use" : "",
                  c.missing.empty() ? ", nothing missing" : (", missing " + join(c.missing, " and ")).c_str());
    if (!a.answered || !a.said.ok) std::printf(REKIT_LOG "launcher: games: %s: --copies: %s\n", key.c_str(), a.said.summary.c_str());
    on_.listed(game);
  });
  return {};
}

std::optional<Refused> Finder::look(const FinderGame& g, const std::string& pick, bool searched) {
  if (g.older && !g.serves) return too_old();
  const int game = game_, open = open_;
  if (g.older)
    return serve(Job::kLook, game, g, "LOOKING AT YOUR GAME", {"--look", pick}, "", [this, game, open, g, pick, searched](const Job::Ended& e, const SetupMessage& m) {
      if (!e.closing && open == open_) looked(game, g, pick, searched, e, m);
    });
  if (!on_.make_room()) return busy();
  refused_.reset(), offered_.reset();
  auto said = std::make_shared<SetupMessage>();
  Job& job = jobs_->begin(Job::kKitLook, game);
  job.changed = [game, said](const own::Result& r) { return r.ok && said->in_place ? game : -1; };
  job.end = [this, game, open, g, pick, searched, said](const Job::Ended& e) {
    if (!e.closing && open == open_) looked(game, g, pick, searched, e, *said);
  };
  job.start("LOOKING AT YOUR GAME", [setup = work_.setup, bin = g.bin, seconds = g.search_seconds, pick, said, first = clear(game, false)](const own::ProgressFn& f) {
    const auto step = [&f](const SetupMessage& m) { return f(progress_of(m)); };
    std::string at = pick;
    own::Result r;
    if (first && !first(f)) return stopped();
    bool answered = true;
    if (at.empty()) {
      answered = setup(bin, {"--search"}, seconds, step, said.get(), nullptr, 0);
      at = said->path;
    }
    if (answered && !at.empty()) answered = setup(bin, {"--look", at}, 0, step, said.get(), nullptr, 0);
    r.ok = answered && said->ok && !at.empty(), r.cancelled = said->cancelled, r.summary = r.ok ? said->words : said->summary;
    if (r.ok && said->path.empty()) said->path = at;
    if (r.ok && !said->in_place) said->where = at;  // what the install is given again: the pick itself
    return r;
  });
  on_.work_begins();
  return {};
}

void Finder::looked(int game, const FinderGame& g, const std::string& pick, bool searched, const Job::Ended& e, const SetupMessage& said) {
  if (e.alone) play_ = false;
  searched_ = searched_ || searched;
  if (!e.r.ok) {
    if (pick.empty() && e.r.summary.empty()) return not_found(game);  // nothing on this computer
    return refuse(game, {e.r.cancelled ? "canceled" : "failed", e.r.summary, e.r.cancelled});
  }
  if (said.in_place) return on_.in_place(game, said, e.r.summary, play_);
  offered_ = said;
  if (g.older) offered_->where = pick, offered_->path = said.path.empty() ? pick : said.path;
  folder_ = g.place;
  on_.offered(game, std::string(offered_->path), e.r.summary);
}

void Finder::not_found(int game) {
  searched_ = true;
  on_.nothing_found(game);
}

void Finder::refuse(int game, Refused r) {
  if (!r.good && game == game_) refused_ = r;  // one the player stopped is no fault of the pick
  on_.refused(game, r);
}

std::optional<Refused> Finder::install() {
  if (auto no = unfit(game_ >= 0 && offered_)) return no;
  const int game = game_, open = open_;
  const FinderGame g = on_.about(game);
  if (g.older && !g.serves) return too_old();
  SetupWork::Args args{"--install", offered_->where};
  if (!folder_.empty()) args.insert(args.end(), {"--folder", folder_});
  if (g.older) {
    std::string error;  // the game's own folder, made the game's before anything goes in
    if (!folder_.empty() && !work_.claim(folder_, g.id, &error)) return Refused{"no_write", "Nothing was copied: " + error + ".", false};
    return serve(Job::kInstallIt, game, g, "INSTALLING " + g.title, args, folder_, [this, game, open](const Job::Ended& e, const SetupMessage&) {
      if (!e.closing && open == open_ && !e.r.ok && !e.r.cancelled) refused_ = Refused{"failed", e.r.summary, false};
      on_.installed(game, e, open == open_ && play_ && !e.alone);
    });
  }
  if (!on_.make_room()) return busy();
  refused_.reset();
  auto said = std::make_shared<SetupMessage>();
  std::vector<LockHold> held;
  if (auto no = jobs_->claim(game, Locks::kSetUp, &held)) return no;
  Job& job = jobs_->begin(Job::kKitInstall, game);
  job.locks = std::move(held);
  job.changed = [game](const own::Result& r) { return r.ok ? game : -1; };
  job.end = [this, game, open](const Job::Ended& e) {
    if (!e.closing && open == open_ && !e.r.ok && !e.r.cancelled) refused_ = Refused{"failed", e.r.summary, false};
    on_.installed(game, e, open == open_ && play_ && !e.alone);
  };
  work_.expect(folder_);  // the game claims it itself
  job.start("INSTALLING " + g.title, [w = work_, bin = g.bin, args, said, into = folder_, first = clear(game, true)](const own::ProgressFn& f) {
    own::Result r;
    if (first && !first(f)) return w.undo(into), stopped();
    const bool answered = w.setup(bin, args, 0, [&f](const SetupMessage& m) { return f(progress_of(m)); }, said.get(), nullptr, 0);
    r.ok = answered && said->ok, r.cancelled = said->cancelled, r.summary = rekit::summary_alone(*said), r.warnings = said->warnings;
    r.ok ? w.keep(into) : w.undo(into);
    return r;
  });
  on_.work_begins();
  return {};
}

std::optional<Refused> Finder::add(const std::string& source) {
  if (auto no = unfit(game_ >= 0 && !source.empty())) return no;
  const int game = game_;
  const FinderGame g = on_.about(game);
  if (!g.extras) return too_old();
  return serve(Job::kAddDisc, game, g, "ADDING FROM YOUR DISC", {"--add", source}, "", [this, game, lacked = g.lacks](const Job::Ended& e, const SetupMessage&) { on_.added(game, e, lacked); });
}

std::optional<Refused> Finder::convert(int game, std::function<void(const Job::Ended&)> then) {
  if (auto no = unfit(game >= 0)) return no;
  const FinderGame g = on_.about(game);
  if (!g.extras) return too_old();
  return serve(Job::kConvert, game, g, "CONVERTING THE MOVIES", {"--first-run", "movies"}, "", [then = std::move(then)](const Job::Ended& e, const SetupMessage&) {
    if (then) then(e);
  });
}

std::optional<Refused> Finder::serve(Job::Kind kind, int game, const FinderGame& g, const std::string& title, SetupWork::Args args, const std::string& into,
                                     std::function<void(const Job::Ended&, const SetupMessage&)> then) {
  if (!on_.make_room()) return busy();
  refused_.reset();
  if (kind == Job::kLook) offered_.reset();
  auto said = std::make_shared<SetupMessage>();
  std::vector<LockHold> held;
  if (kind != Job::kLook)
    if (auto no = jobs_->claim(game, Locks::kSetUp, &held)) return no;
  Job& job = jobs_->begin(kind, game);
  job.locks = std::move(held);
  job.changed = [kind, game, said, again = g.asked_again](const own::Result& r) {
    if (kind == Job::kLook) return r.ok && said->in_place ? game : -1;
    if (kind == Job::kInstallIt) return r.ok || again ? game : -1;
    return game;
  };
  job.end = [said, then = std::move(then)](const Job::Ended& e) { then(e, *said); };
  std::printf(REKIT_LOG "launcher: games: %s: --setup %s\n", g.key.c_str(), args.front().c_str());
  args.insert(args.end(), g.args.begin(), g.args.end());
  const bool look = kind == Job::kLook;
  job.start(title, [w = work_, bin = g.bin, args, said, look, into, first = clear(game, !look)](const own::ProgressFn& f) {
    own::Result r;
    if (first && !first(f)) return w.undo(into), stopped();
    // Every step on the work screen (a quick one's come in one read).
    const bool answered = w.setup(bin, args, 0, [&f](const SetupMessage& m) { return f(progress_of(m)); }, said.get(),
                                                          [&f](const SetupMessage& m) {
                                                            if (m.copy.empty()) f(progress_of(m));
                                                          },
                                                          0);
    r.ok = answered && said->ok, r.cancelled = said->cancelled;
    r.ok ? w.keep(into) : w.undo(into);
    r.summary = r.ok && look ? said->words : said->summary, r.install_dir = said->where;
    return r;
  });
  on_.work_begins();
  return {};
}

void Finder::ask(int game, const FinderGame& g, SetupWork::Args args, int seconds, std::function<void(const Ask&)> end) {
  drop_ask();
  ask_ = std::make_shared<Ask>();
  ask_->game = game, ask_->end = std::move(end);
  if (g.older) args.insert(args.end(), g.args.begin(), g.args.end());
  Ask* a = ask_.get();  // joined before it goes
  a->th = std::thread([a, setup = work_.setup, bin = g.bin, args, seconds] {
    a->answered = setup(bin, args, seconds, [a](const SetupMessage&) { return !a->stop; }, &a->said,
                        [a](const SetupMessage& m) {
                          if (!m.copy.empty()) a->copies.push_back({m.copy, m.copy_data.empty() ? "unknown" : m.copy_data, m.copy_in_use, m.copy_missing});
                        },
                        kAskStopSeconds);
    a->done = true;
  });
}

void Finder::drop_ask() {
  if (!ask_) return;
  ask_->stop = true;
  given_up_.push_back(std::move(ask_));
}

void Finder::frame() {
  given_up_.erase(std::remove_if(given_up_.begin(), given_up_.end(), [](const auto& a) { return a->done.load(); }), given_up_.end());
  if (ask_ && ask_->done) tell();
}

void Finder::wait() {
  while (ask_) tell();  // an end may ask the next
}

void Finder::tell() {
  const std::shared_ptr<Ask> a = std::move(ask_);
  a->th.join();
  a->end(*a);
}

void Finder::leave() {
  if (ask_) ask_->stop = true;
}

void Finder::end() {
  drop_ask();
  given_up_.clear();
}

std::function<bool(const own::ProgressFn&)> Finder::ends_first(int game) {
  if (ask_ && (game < 0 || ask_->game == game)) drop_ask();
  if (game_ >= 0 && (game < 0 || game == game_)) close();
  return given_up_end(game);
}

bool Finder::at_work(int game) const {
  const auto on = [game](const auto& a) { return a->game == game && !a->done; };
  return (ask_ && on(ask_)) || std::any_of(given_up_.begin(), given_up_.end(), on) || !jobs_->given_up(game).empty();
}

Finder::First Finder::clear(int game, bool changes) {
  const std::shared_ptr<Job> update = jobs_->being_put(game);
  const First given_up = changes ? given_up_end(game) : nullptr;
  if (!update) return given_up;
  return [update, given_up](const own::ProgressFn& f) {
    while (!update->done) {
      if (!f(own::Progress{"Waiting for its update", 0, ""})) return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return !given_up || given_up(f);
  };
}

Finder::First Finder::given_up_end(int game) {
  std::vector<std::shared_ptr<Ask>> asks;
  for (const auto& a : given_up_)
    if (!a->done && (game < 0 || a->game == game)) asks.push_back(a);
  std::vector<std::shared_ptr<Job>> looks = jobs_->given_up(game);
  if (asks.empty() && looks.empty()) return nullptr;
  return [asks, looks](const own::ProgressFn& f) {
    const auto all = [](const auto& v) { return std::all_of(v.begin(), v.end(), [](const auto& x) { return x->done.load(); }); };
    while (!all(asks) || !all(looks)) {
      if (!f(own::Progress{"Stopping the search", 0, ""})) return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return true;
  };
}

}  // namespace sdlfe::core
