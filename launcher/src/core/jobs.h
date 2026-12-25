// The work under way (docs/plan-launcher-core.md, 1.1, steps 7, 9 and 12): the player's line, the background's and the
// launcher's own download, one job at a time in each, on a thread of its own, and what follows it. Each job is given its own end where it starts,
// with all that end needs. One thread owns all of it but what a job's thread writes (its progress, its result, the atomics).
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/games.h"
#include "core/locks.h"
#include "frontend/sdl/launcher_own.h"

namespace sdlfe::core {

// Why an action did not start: the interface's name for it (plan-launcher-pages.md, 2.3), which pages rely on, and
// today's words, "" when today says nothing.
struct Refused {
  std::string code, words;
  bool good = false;  // no error: it comes by itself, or there is nothing to do
};

struct Job {
  // The background's and the own download's (the launcher's newer version, which waits for no game and no game for it) say
  // nothing of themselves: their ends do.
  enum Line { kPlayer, kBackground, kOwnDownload, kLines };
  enum Kind { kOther, kLook, kInstallIt, kAddDisc, kConvert, kMoveData, kRemoveData, kUpdateDownload, kGameInstall, kGameFileCheck, kUninstall, kKitLook, kKitInstall, kOriginal, kUpdateStage };
  struct Ended {
    own::Result r;
    bool closing = false;  // the launcher closes: what the job did is kept, nothing said, shown, asked or started
    bool alone = false;    // CANCEL came once it was done: kept, and nothing started after it
    bool taken = false;    // the background's, taken over by the player's work, which has ended (Jobs::take)
  };

  Job(int id, Kind kind, int game, Line line = kPlayer) : id(id), kind(kind), game(game), line(line) {}
  ~Job();
  Job(const Job&) = delete;
  Job& operator=(const Job&) = delete;

  void start(std::string t, std::function<own::Result(const own::ProgressFn&)> op);
  void stop();                // CANCEL
  // The player's: its game's files go in from here to their end, and a CANCEL comes too late (BT-255). On its thread.
  // False: one came first, and nothing may go in.
  bool go_in();
  bool goes_in() const { return goes_in_; }
  bool can_stop() const { return !goes_in_ && !by_itself; }
  own::Progress progress() const;  // its progress
  void show(const own::Progress& p);

  const int id;
  const Kind kind;
  const int game;  // whose; -1: none, or not known yet
  const Line line;
  std::string title;
  static constexpr int kNothing = -2;
  int holds = kNothing;  // the game whose files it changes, not asked meanwhile (Games::hold)
  std::vector<LockHold> locks;  // against another launcher (Jobs::claim), held until its end has run
  // What follows it. `changed`: the game it changed (-1 none), asked again before the end, its bar up meanwhile.
  std::function<int(const own::Result&)> changed;
  std::function<void(const Ended&)> end;

  std::atomic<bool> cancel{false}, done{false};
  std::atomic<bool> quitting{false};   // set before cancel: the launcher closes, no press on CANCEL
  std::atomic<bool> by_itself{false};  // BT-203: a quit no longer stops it (its Setup has it)
  // Its share of the press's one bar (launcher_job.h): the parts it fills, its download's bytes, and its phase (0 not
  // yet, 1 the bytes coming, 2 past them, 3 the game's setup).
  std::string job_key, setup_key;
  std::atomic<uint64_t> got{0};
  std::atomic<int> phase{0};

  // A background job's: its game's files are ready to go in. On its thread, until the launcher gives it the game
  // (Jobs::give); then nothing asks the game, no other job has it, and the files go in to their end. `look`, twice a
  // second: whether a copy of its program runs, or the game has gone. `waits`: said once, when it has to wait.
  enum Look { kClosed, kRuns, kGone };
  enum Put { kGo, kStopped, kNoGame, kStuck };  // kStuck: its program won't stop answering
  Put wait_to_put(const std::function<Look()>& look, const std::function<void()>& waits);
  bool putting() const { return given_; }
  std::atomic<bool> held{false};     // it waits for its game to close
  std::atomic<bool> see_out{false};  // stopped by work that takes its game: what the game puts in itself is waited for
  // For the work that took it over (Jobs::take), on that work's thread: returns once this one has ended. False: canceled.
  bool end_first(const own::ProgressFn& f);

  static constexpr int kAskEndMs = 6000;  // a stopped ask's program, given this long to end (run_program's own 5 s)

 private:
  friend class Jobs;
  own::Result result() const;
  std::thread th_;
  mutable std::mutex m_;
  own::Progress progress_;
  own::Result result_;
  bool alone_ = false, settling_ = false;
  std::atomic<bool> goes_in_{false};
  int asks_ = -1;
  std::atomic<bool> wants_{false}, busy_{false}, given_{false};  // given_: ending_ set before it
  int taken_by_ = 0;  // the player's job
  std::chrono::steady_clock::time_point again_{};  // when another launcher's lock is tried again (Jobs::give)
  Ending ending_;
};

class Jobs {
 public:
  // `ask`: a game whose files changed, asked again. `ending`: a job over, before its end (its part of the bar).
  Jobs(Games* games, std::function<void(int)> ask, std::function<void(const Job&, const own::Result&)> ending)
      : games_(games), ask_(std::move(ask)), ending_(std::move(ending)) {}

  // Another launcher on this data folder (core/locks.h). `named`: a game's key and name. Never called: this one is alone.
  struct Named {
    std::string key, name;
  };
  void share(Locks* locks, std::function<Named(int)> named) { locks_ = locks, named_ = std::move(named); }
  Locks* locks() const { return locks_; }
  // The game's lock before begin(), for what changes its files: put into `held`, which then goes into Job::locks. Its
  // download's too when a release's file is fetched first. Refused: another launcher has it, or runs the game.
  std::optional<Refused> claim(int game, const char* doing, std::vector<LockHold>* held, bool downloads = false);
  std::optional<Refused> elsewhere(int game) const;  // what another launcher does with it, as last seen
  Refused taken(int game, const LockGot& got) const;

  Job& begin(Job::Kind kind, int game = -1, Job::Line line = Job::kPlayer);  // one still going in its line is stopped first
  int last() const { return last_; }  // the last one begun: its id, 0 none
  Job* now(Job::Line line = Job::kPlayer) const { return now_[line].get(); }  // null: none
  // The line's job done and its game's answer in: its end run. False: not yet.
  bool finish(Job::Line line = Job::kPlayer);
  // The launcher closes. leave: all told to stop. close: waited for, the player's first; one that ended well all the
  // same runs its end, closing.
  void leave();
  void close();
  void drop() { let_go(Job::kPlayer); }  // stopped, its end never run
  // The player's, one that only looks: told to stop, its end never run, and not waited for. The line is free at once.
  void give_up();
  std::vector<std::shared_ptr<Job>> given_up(int game) const;  // those on `game` (-1: any) that still run

  // Whether a job changes this game's files now: the player's from its start, the background's once it is given the game.
  bool changing(int game) const;
  // The background's job gets its game, once it wants it: `running`, a run of the launcher's; `spoken_for`, anything else
  // that needs the game as it is (a PLAY that waits). Never while the player's job has that game. Each time round the loop.
  void give(const std::function<bool(int)>& running, const std::function<bool(int)>& spoken_for);
  // The background's job on `game` (-1: any) told to stop for the player's job, which changes that game: its thread
  // calls end_first before it touches a file. The taken one may have gone in all the same: its end (Ended::taken) runs
  // once the player's job has ended, however that went. Null: none.
  std::shared_ptr<Job> take(int game);
  std::shared_ptr<Job> being_put(int game) const;  // the background's update of it whose files are going in; null: none
  const Job* updating(int game) const;  // the background's job on it, not taken over; null: none

 private:
  void run_end(Job::Line line, bool closing);
  void let_go(Job::Line line);
  Games* games_;
  Locks* locks_ = nullptr;
  std::function<Named(int)> named_;
  std::function<void(int)> ask_;
  std::function<void(const Job&, const own::Result&)> ending_;
  std::shared_ptr<Job> now_[Job::kLines];
  std::vector<std::shared_ptr<Job>> given_up_;
  int last_ = 0;
};

}  // namespace sdlfe::core
