// The work under way and what follows it, without a window (docs/plan-launcher-core.md, step 7).
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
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

// ---- the background's line (step 9) ----

namespace {
struct Lines : World {
  std::atomic<bool> runs{false}, gone{false}, putting{false}, may_end{false};
  std::atomic<int> waited{0};
  bool playing = false, spoken = false;  // the launcher's own run of it; a PLAY that waits
  std::atomic<int> put{-1};
  // An update of `game` in the background: its download over at once, then the game waited for, then its files put in.
  Job& update(int game) {
    Job& j = jobs.begin(Job::kGameInstall, game, Job::kBackground);
    j.end = [this, game](const Job::Ended& e) {
      said.push_back("background " + std::to_string(game) + (e.r.ok ? " in" : " not in") + (e.closing ? " closing" : "") + (e.taken ? " taken" : ""));
    };
    j.start("Update", [this, &j](const own::ProgressFn&) {
      put = j.wait_to_put([this] { return gone ? Job::kGone : runs ? Job::kRuns : Job::kClosed; }, [this] { ++waited; });
      own::Result r;
      if (put != Job::kGo) return r;
      putting = true;  // files half in: only its own end stops it
      while (!may_end) nap(1);
      putting = false;
      r.ok = true;
      return r;
    });
    return j;
  }
  void give() {
    jobs.give([this](int) { return playing; }, [this](int) { return spoken; });
  }
  bool until(const std::function<bool()>& f, int ms = 3000) {
    for (int k = 0; k < ms; ++k, nap(1)) {
      give();
      if (f()) return true;
    }
    return false;
  }
  bool never(const std::function<bool()>& f) { return !until(f, 150); }
  bool finish_bg() {
    return until([this] { return jobs.finish(Job::kBackground); });
  }
};
}  // namespace

TEST(launcher_core_jobs_each_line_has_its_own_job) {
  Lines w;
  Job& bg = w.update(1);
  Job& mine = w.begin(true);
  EXPECT(w.jobs.now() == &mine && w.jobs.now(Job::kBackground) == &bg && bg.id != mine.id);
  EXPECT(w.until([&] { return w.putting.load(); }));  // the player's job, on another game, doesn't hold it up
  mine.stop();
  w.done();
  EXPECT(w.finish() && !w.jobs.now() && w.jobs.now(Job::kBackground) == &bg && w.putting);  // nor does a CANCEL reach it
  w.may_end = true;
  EXPECT(w.finish_bg() && !w.jobs.now(Job::kBackground) && !w.games.held(1));
  EXPECT(w.said == (Said{"Work went well", "end ok", "background 1 in"}));  // it is no part of the player's bar
}

TEST(launcher_core_jobs_a_background_job_gets_its_game_when_nothing_else_has_it) {
  Lines w;
  w.runs = true;  // a copy of its program, started by somebody else
  Job& bg = w.update(1);
  EXPECT(w.until([&] { return bg.held.load(); }) && w.waited == 1 && !w.jobs.changing(1) && !w.games.held(1));
  w.playing = true, w.runs = false;  // the launcher's own
  EXPECT(w.never([&] { return bg.putting(); }) && bg.held && w.waited == 1);
  w.playing = false, w.spoken = true;  // a PLAY that waits for it
  EXPECT(w.until([&] { return !bg.held; }) && w.never([&] { return bg.putting(); }));
  w.spoken = false;
  w.begin(false).holds = 1;  // the player's job has its files
  EXPECT(w.jobs.changing(1) && !w.jobs.changing(2) && w.never([&] { return bg.putting(); }));
  w.games.hold(1), w.done();
  EXPECT(w.finish() && !w.jobs.changing(1));
  EXPECT(w.until([&] { return w.putting.load(); }) && bg.putting() && w.games.held(1));
  EXPECT(w.jobs.changing(1) && !w.jobs.changing(2));  // LOCATE and UNLINK are refused from here to its end
  w.may_end = true;
  EXPECT(w.until([&] { return bg.done.load(); }) && w.jobs.changing(1));
  EXPECT(w.finish_bg() && !w.jobs.changing(1) && !w.games.held(1));
  // Its game removed meanwhile: nothing put in.
  Lines g;
  g.gone = true, g.update(1);
  EXPECT(g.finish_bg() && g.put == Job::kNoGame && g.said == Said{"background 1 not in"});
}

TEST(launcher_core_jobs_work_that_takes_a_game_ends_its_background_job_first) {
  const auto asks = [](int* times, int stop_at) {
    return [times, stop_at](const own::Progress& p) { return p.stage == "Stopping its update" && ++*times != stop_at; };
  };
  int times = 0;
  Lines w;  // still waiting for its game: told to, and gone at once
  w.runs = true, w.update(1);
  EXPECT(w.jobs.updating(1) && !w.jobs.updating(2) && !w.jobs.take(1));  // only work of the player's takes it
  w.begin(true);
  EXPECT(!w.jobs.take(2) && w.jobs.updating(1));  // another game's work leaves it alone
  std::shared_ptr<Job> bg = w.jobs.take(1);
  EXPECT(bg && !w.jobs.updating(1) && w.jobs.changing(1) && bg->end_first(asks(&times, 0)) && w.put == Job::kStopped);
  w.done();
  EXPECT(!w.jobs.finish(Job::kBackground) && w.finish() && w.finish_bg() && !w.jobs.changing(1));  // its end after the other's
  EXPECT(w.said == (Said{"Work went well", "end ok", "background 1 not in taken"}) && !w.jobs.take(-1));

  for (const int cancel_at : {0, 2}) {  // its files half in, under a picked file, which may be of any game
    Lines h;
    h.update(1);
    EXPECT(h.until([&] { return h.putting.load(); }) && h.games.held(1));
    h.begin(false);
    bg = h.jobs.take(-1);
    EXPECT(bg && bg->cancel && bg->see_out && !h.games.held(1));  // the work that took it holds the game now
    times = 0;
    std::atomic<bool> ended{false}, on{false};
    std::thread t([&] { on = bg->end_first(asks(&times, cancel_at)), ended = true; });
    nap(150);
    EXPECT(h.putting && !ended && !bg->done);  // never stopped half way: waited for, canceled or not
    EXPECT(bg->see_out == (cancel_at == 0));
    h.may_end = true;
    t.join();
    EXPECT(on == (cancel_at == 0) && bg->done && !h.putting && h.said.empty());
    h.done();  // canceled, or failed: the game was updated all the same, and that is heard
    EXPECT(h.finish() && h.finish_bg() && h.said == (Said{"Work failed", "end", "background 1 in taken"}));
  }
}

TEST(launcher_core_jobs_closing_sees_a_background_job_out_once_its_files_go_in) {
  {
    Lines w;  // it only waits: stopped, nothing said
    w.runs = true, w.update(1);
    w.jobs.leave(), w.jobs.close();
    EXPECT(w.put == Job::kStopped && w.jobs.now(Job::kBackground)->done && w.said.empty());
  }
  Lines w;
  Job& bg = w.update(1);
  EXPECT(w.until([&] { return w.putting.load(); }));
  Job& mine = w.begin(true);
  w.jobs.leave();  // both told before either is waited for
  EXPECT(bg.quitting && bg.cancel && mine.quitting && mine.cancel);
  w.go = true;
  std::thread t([&] { nap(100), w.may_end = true; });
  w.jobs.close();
  t.join();
  EXPECT(!w.jobs.now() && !w.jobs.now(Job::kBackground) && !w.putting);
  EXPECT(w.said == (Said{"Work went well", "end ok closing", "background 1 in closing"}));
}

TEST(launcher_core_jobs_one_replaced_gives_its_game_back) {
  World w;
  Job& j = w.jobs.begin(Job::kGameInstall, 1);
  j.end = [&w](const Job::Ended&) { w.said.push_back("replaced one's end"); };
  j.start("Work", [](const own::ProgressFn& f) {
    while (f(own::Progress{})) nap(1);  // until it is told to stop
    return own::Result();
  });
  w.games.hold(j.holds = 1);
  w.begin(true);
  EXPECT(!w.games.held(1) && w.said.empty());  // its end never ran
  w.games.hold(w.jobs.now()->holds = 1), w.go = true;
  w.jobs.drop();
  EXPECT(!w.games.held(1) && !w.jobs.now());
}
