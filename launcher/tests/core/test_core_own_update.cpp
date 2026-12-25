// The launcher's own newer version, with stand-ins for the asking, the download and putting it in place
// (docs/plan-launcher-core.md, step 12). The real ones are the hub's to test (sdl_update_*).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "check.h"
#include "core/own_update.h"

using namespace sdlfe::core;
namespace own = sdlfe::own;
using Verdict = upgrades::update::Verdict;

namespace {
using Said = std::vector<std::string>;
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
Verdict newer(const std::string& tag) {
  Verdict v;
  v.kind = Verdict::kNewer, v.release.tag = tag, v.words = tag + " is out.";
  return v;
}
struct World {
  std::mutex m;
  Said heard, quietly;
  void say(const std::string& s) {
    std::lock_guard<std::mutex> l(m);
    heard.push_back(s);
  }
  Said take() {
    std::lock_guard<std::mutex> l(m);
    return std::exchange(heard, {});
  }
  Verdict answer = newer("v9.0.0");
  std::string cannot, too_old, folder = "data", restart = "new one";
  bool may_stage = true, stages = true, back = false, may_restart = true, starts = true;
  OwnUpdateWork::Got got{true, false, true, "file", "Downloaded and checked."};
  std::atomic<bool> held{false};  // the check, the quiet download and the player's wait
  Games games{[](const Question&, const std::atomic<bool>&) { return Answer{}; }};
  Jobs jobs{&games, [](int) {}, [](const Job&, const own::Result&) {}};
  OwnUpdate update{&jobs, "Rebuild", work(), events()};

  OwnUpdateWork work() {
    OwnUpdateWork w;
    w.check = [this] {
      while (held) nap(1);
      return answer;
    };
    w.stage = [this](const std::string& dir, const upgrades::update::Release& r, const std::function<bool()>& go_on, std::string* words) {
      say("stage " + r.tag + " in " + dir);
      while (held && go_on()) nap(1);
      return *words = "Staged or not.", stages && go_on();
    };
    w.download = [this](const std::string& dir, const upgrades::update::Release& r, const std::function<bool(double, uint64_t, bool)>& progress) {
      say("download " + r.tag + " in " + dir);
      bool go = progress(0.5, 50, false);
      while (held && (go = progress(0.5, 50, false))) nap(1);
      if (!go) return OwnUpdateWork::Got{false, true, false, "", "The download was canceled."};
      progress(1, 100, true);
      return got;
    };
    w.forget = [this](const std::string& dir) { say("forget " + dir); };
    w.install = [this](const std::string& dir, const std::string& path) {
      say("install " + path + " " + dir);
      return OwnUpdateWork::In{restart != "refused", restart == "refused" ? "It cannot be replaced." : "Installed.", restart == "refused" ? "" : restart};
    };
    w.folder = [this] { return folder; };
    w.too_old = [this](const Verdict&, bool asked) { return asked ? too_old : std::string(); };
    w.cannot = [this] { return cannot; };
    w.taken_back = [this](const upgrades::update::Release&) { return back; };
    w.note = [this](const upgrades::update::Release& r, bool github) { say("note " + r.tag + (github ? " github" : "")); };
    w.start = [this](const std::string& p) { return say("start " + p), starts; };
    return w;
  }
  OwnUpdateEvents events() {
    OwnUpdateEvents on;
    on.may_stage = [this] { return may_stage; };
    on.staged = [this](bool ok, const std::string& words) { quietly.push_back((ok ? "in: " : "not in: ") + words); };
    on.begins = [this](const upgrades::update::Release& r) { say("begins " + r.tag); };
    on.work_begins = [this] { say("work"); };
    on.ended = [this](const own::Result& r) { say(std::string(r.ok ? "ended: " : r.cancelled ? "canceled: " : "failed: ") + r.summary); };
    on.may_restart = [this] { return may_restart; };
    on.leave = [this](bool started) { say(started ? "leave" : "start it yourself"); };
    return on;
  }
  bool until(const std::function<bool()>& f) {
    for (int k = 0; k < 3000; ++k, nap(1)) {
      jobs.finish(), jobs.finish(Job::kOwnDownload);
      if (f()) return true;
    }
    return false;
  }
  bool checked(bool asked = false) {
    update.check();
    return until([&] { return update.look(asked); });
  }
  bool quiet() { return until([&] { return !update.staging() && !jobs.now(); }); }
};
}  // namespace

// What can't be put in place (the Mac's App Management) is said before anything is begun or downloaded.
TEST(launcher_core_own_update_that_cannot_go_in_downloads_nothing) {
  World w;
  w.may_stage = false, w.cannot = "It isn't let.";
  EXPECT(w.checked() && w.take().empty());
  const auto no = w.update.install();
  EXPECT(no && no->code == "not_allowed" && no->words == w.cannot && !w.jobs.now() && w.take().empty());
  w.cannot.clear();  // allowed meanwhile
  EXPECT(!w.update.install() && w.quiet() && w.take().front() == "begins v9.0.0");
}

// Asked for on a thread, then downloaded quietly: beside the player's work and a game's own update, once.
TEST(launcher_core_own_update_is_found_and_staged) {
  World w;
  EXPECT(w.update.missing().empty() && w.update.failed() && !w.update.newer() && w.update.install()->code == "no_release");
  w.held = true;
  w.update.check(), w.update.check();
  EXPECT(w.update.checking() && !w.update.look(false));
  w.held = false;
  EXPECT(w.until([&] { return w.update.look(false); }) && !w.update.look(false) && !w.update.checking());
  EXPECT(!w.update.failed() && w.update.newer() && w.update.newer()->release.tag == "v9.0.0" && w.quiet());
  EXPECT((w.take() == Said{"stage v9.0.0 in data"}) && std::string(w.update.status()) == "restart");
  EXPECT(w.checked(true) && w.quiet() && w.take().empty());  // found again: staged already

  World b;
  b.held = false, b.stages = false;
  Job& game = b.jobs.begin(Job::kGameInstall, 1, Job::kBackground);
  std::atomic<bool> go{false};
  game.start("Update", [&](const own::ProgressFn&) {
    while (!go) nap(1);
    return own::Result{};
  });
  EXPECT(b.checked() && b.quiet() && b.jobs.now(Job::kBackground) && std::string(b.update.status()) == "available");
  go = true;

  World no;  // off, or the check failed
  no.may_stage = false;
  EXPECT(no.checked() && !no.update.staging() && no.take().empty() && std::string(no.update.status()) == "available");
  no.answer = Verdict{}, no.too_old = "Needs a newer system.";
  EXPECT(no.checked(true) && no.update.failed() && no.update.newer() && no.update.too_old() == "Needs a newer system.");  // what was found stays
  EXPECT(no.checked() && no.update.too_old().empty());
}

// Taken back: nothing is offered, and the next one found is staged in its turn.
TEST(launcher_core_own_update_taken_back) {
  World w;
  EXPECT(w.checked() && w.quiet() && !w.update.taken_back() && w.update.newer());
  w.take(), w.back = true;
  EXPECT(w.update.taken_back() && !w.update.newer() && !w.update.taken_back() && w.update.install()->code == "no_release");
  w.back = false, w.answer = newer("v8.0.0");
  EXPECT(w.checked() && w.quiet() && (w.take() == Said{"stage v8.0.0 in data"}));
}

// UPDATE: the note for the new one is written before it starts, and then this one leaves.
TEST(launcher_core_own_update_goes_in) {
  World w;
  w.may_stage = false;
  EXPECT(w.checked() && !w.update.install() && w.jobs.now() && w.jobs.now()->job_key == "launcher");
  EXPECT(w.update.install()->code == "busy");
  w.folder = "moved";  // the data folder, meanwhile: this work keeps the one it began with
  EXPECT(w.quiet());
  const Said whole{"begins v9.0.0", "work", "download v9.0.0 in data", "install file data", "note v9.0.0 github", "ended: Installed.", "start new one", "leave"};
  Said got = w.take();
  EXPECT(got.size() == whole.size() && got.back() == "leave");
  std::sort(got.begin() + 1, got.begin() + 3);  // the work's thread began meanwhile
  EXPECT((Said(got.begin() + 3, got.end()) == Said(whole.begin() + 3, whole.end())));
  w.restart.clear();  // Windows: its Setup has it
  EXPECT(!w.update.install() && w.quiet() && w.take().back() == "leave");
  w.restart = "new one", w.starts = false;
  EXPECT(!w.update.install() && w.quiet() && w.take().back() == "start it yourself");
  w.may_restart = false;
  EXPECT(!w.update.install() && w.quiet() && w.take().back() == "ended: Installed.");
}

// One that fails or is canceled: said once, nothing noted or started, and it is there to press again.
TEST(launcher_core_own_update_fails_and_stays_offered) {
  World w;
  w.may_stage = false;
  w.checked(), w.restart = "refused";
  EXPECT(!w.update.install() && w.quiet() && w.update.newer());
  Said s = w.take();
  EXPECT(s.back() == "failed: It cannot be replaced." && std::count(s.begin(), s.end(), "note v9.0.0 github") == 0);
  w.got = {false, false, false, "", "It arrived damaged."};
  EXPECT(!w.update.install() && w.quiet() && w.take().back() == "failed: It arrived damaged." && w.update.newer());
  w.held = true;
  EXPECT(!w.update.install());
  w.jobs.now()->stop();
  EXPECT(w.quiet());
  s = w.take();
  EXPECT(s.back() == "canceled: The download was canceled." && std::count(s.begin(), s.end(), "forget data") == 1);
}

// The launcher closes: both downloads are told to stop, and the player's part is kept for the next time.
TEST(launcher_core_own_update_and_a_quit) {
  World w;
  w.checked(), w.quiet(), w.take();
  w.held = true;
  EXPECT(!w.update.install() && w.until([&] { return w.jobs.now()->got == 50; }));
  w.jobs.leave(), w.jobs.close();
  Said s = w.take();
  EXPECT(std::count(s.begin(), s.end(), "forget data") == 0 && s.back() != "canceled: The download was canceled.");

  World q;
  q.update.check();
  while (!q.update.look(false)) nap(1);
  q.take(), q.held = true, q.jobs.leave(), q.jobs.close();
  EXPECT(q.jobs.now(Job::kOwnDownload)->done && std::string(q.update.status()) != "restart");

  World in;  // in place as the quit came: noted, and nothing started
  in.may_stage = false, in.checked();
  EXPECT(!in.update.install());
  while (!in.jobs.now()->done) nap(1);
  in.take(), in.jobs.leave(), in.jobs.close();
  EXPECT((in.take() == Said{"note v9.0.0 github"}));
}

TEST(launcher_core_own_update_needs_all_its_functions) {
  World w;
  OwnUpdateWork half = w.work();
  half.install = nullptr;
  OwnUpdateEvents on = w.events();
  on.leave = nullptr;
  OwnUpdate u(&w.jobs, "Rebuild", half, on);
  EXPECT((u.missing() == Said{"install", "leave"}));
  u.check();
  EXPECT(!u.checking() && u.install()->code == "bad_input");
}

TEST(launcher_core_own_update_one_launcher_at_a_time) {
  World w;
  const std::string dir = (std::filesystem::path(REKIT_TEST_TMP) / "own_update_shared").string();
  std::filesystem::remove_all(dir);
  Locks mine, other;
  EXPECT(mine.open(dir) && other.open(dir));
  w.jobs.share(&mine, [](int) { return Jobs::Named{"oak", "Oak"}; });
  LockGot theirs = other.own_update();
  EXPECT(w.checked() && w.quiet() && w.take().empty() && std::string(w.update.status()) == "available");
  const auto no = w.update.install();
  EXPECT(no && no->code == "busy_elsewhere" && !w.jobs.now() && w.take().empty());
  theirs = {};
  EXPECT(w.checked() && w.update.staging() && other.own_update().refused && w.quiet());
  EXPECT(std::string(w.update.status()) == "restart" && !other.own_update().refused);
}

TEST(launcher_core_own_update_says_how_the_quiet_one_ended) {
  World w;
  EXPECT(w.checked() && w.quiet() && w.quietly == Said{"in: Staged or not."});
  World b;
  b.stages = false;
  EXPECT(b.checked() && b.quiet() && b.quietly == Said{"not in: Staged or not."} && std::string(b.update.status()) == "available");
  World c;  // stopped: nothing to say
  EXPECT(c.checked());
  World d;
  d.update.check_now(false);
  d.held = true;
  EXPECT(d.jobs.now(Job::kOwnDownload) != nullptr);
  d.jobs.now(Job::kOwnDownload)->stop();
  EXPECT(d.quiet() && d.quietly.empty());
}
