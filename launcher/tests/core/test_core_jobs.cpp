// The work under way and what follows it, without a window (docs/plan-launcher-core.md, step 7).
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/jobs.h"

using sdlfe::core::Answer;
using sdlfe::core::Games;
using sdlfe::core::Job;
using sdlfe::core::Jobs;
using sdlfe::core::Question;
namespace own = sdlfe::own;

namespace {
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct World {
  std::atomic<bool> held{false};  // no game answers yet
  std::vector<std::string> said;  // in order
  Games games{[this](const Question&, const std::atomic<bool>& stop) {
    while (held && !stop) nap(1);
    Answer a;
    a.ok = !stop;
    return a;
  }};
  Jobs jobs{&games,
            [this](int i) {
              said.push_back("ask " + std::to_string(i));
              games.changed(i), games.ask(i, Question{"game"});
            },
            [this](const Job& j, const own::Result& r) { said.push_back(j.title + (r.ok ? " went well" : " failed")); }};

  std::atomic<bool> go{false};  // the job's work may end
  Job& begin(bool ok, int changed = -1) {
    go = false;
    Job& j = jobs.begin(Job::kGameInstall, 0);
    if (changed >= 0) j.changed = [changed](const own::Result& r) { return r.ok ? changed : -1; };
    j.end = [this](const Job::Ended& e) {
      said.push_back(std::string("end") + (e.r.ok ? " ok" : "") + (e.closing ? " closing" : "") + (e.alone ? " alone" : "") + (jobs.now() ? " still there" : ""));
    };
    j.start("Work", [this, ok](const own::ProgressFn& f) {
      own::Result r;
      f(own::Progress{"Working", 0.5, ""});
      while (!go) nap(1);
      r.ok = ok, r.summary = ok ? "Done." : "Not done.";
      return r;
    });
    return j;
  }
  void done() {
    go = true;
    while (!jobs.now()->done) nap(1);
  }
  bool finish() {  // its game's answer waited for
    for (int k = 0; k < 2000; ++k, nap(1))
      if (jobs.finish()) return true;
    return false;
  }
};
using Said = std::vector<std::string>;
}  // namespace

TEST(launcher_core_jobs_one_ends_once_the_game_it_changed_has_answered) {
  World w;
  w.games.set_place(0, "");
  EXPECT(!w.jobs.now() && !w.jobs.finish());
  Job& j = w.begin(true, 0);
  w.games.hold(j.holds = 0);
  const int first = j.id;
  EXPECT(!w.jobs.finish() && w.said.empty() && w.games.held(0));
  w.held = true, w.done();
  EXPECT(!w.jobs.finish() && !w.jobs.finish());  // the game asked once, given back first
  EXPECT(!w.games.held(0) && w.games.asking(0) && w.said == Said{"ask 0"});
  EXPECT(w.jobs.now() && w.jobs.now()->progress().stage == "Working");
  w.held = false, w.games.wait(0), w.games.take(0);
  EXPECT(w.finish() && !w.jobs.now());
  EXPECT(w.said == (Said{"ask 0", "Work went well", "end ok"}));
  // One that failed changed nothing: no game asked. Its number is another.
  w.said.clear();
  EXPECT(w.begin(false, 0).id != first);
  w.done();
  EXPECT(w.jobs.finish() && w.said == (Said{"Work failed", "end"}));
}

TEST(launcher_core_jobs_an_end_may_begin_the_next) {
  World w;
  w.begin(true).end = [&w](const Job::Ended& e) {
    w.said.push_back("first" + e.r.summary);
    w.begin(true);
  };
  w.done();
  EXPECT(w.jobs.finish() && w.jobs.now());
  w.done();
  EXPECT(w.jobs.finish() && !w.jobs.now());
  EXPECT(w.said == (Said{"Work went well", "firstDone.", "Work went well", "end ok"}));
}

TEST(launcher_core_jobs_cancel_once_a_job_is_done_only_keeps_what_follows_from_starting) {
  World w;
  Job& j = w.begin(true);
  j.stop();  // still at work: it is told, and may end well all the same
  EXPECT(j.cancel);
  w.done();
  EXPECT(w.jobs.finish() && w.said == (Said{"Work went well", "end ok"}));
  w.said.clear(), w.begin(true), w.done();
  w.jobs.now()->stop();
  EXPECT(w.jobs.finish() && w.said == (Said{"Work went well", "end ok alone"}));
}

TEST(launcher_core_jobs_closing_keeps_only_what_ended_well) {
  for (const bool ok : {true, false}) {
    World w;
    Job& j = w.begin(ok, 0);
    w.jobs.leave();
    EXPECT(j.quitting && j.cancel);
    w.go = true;
    w.jobs.close();  // waits for it; asks no game
    EXPECT(w.said == (ok ? Said{"Work went well", "end ok closing"} : Said{}));
  }
  World w;
  w.jobs.leave(), w.jobs.close();
  EXPECT(w.said.empty());
}
