// The work under way (docs/plan-launcher-core.md, 1.1 and step 7): one job at a time, on a thread of its own, and what
// follows it. Each job is given its own end where it starts, with all that end needs. One thread owns all of it but
// what a job's thread writes (its progress, its result, the atomics).
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "core/games.h"
#include "frontend/sdl/launcher_own.h"

namespace sdlfe::core {

struct Job {
  enum Kind { kOther, kLook, kInstallIt, kAddDisc, kConvert, kMoveData, kRemoveData, kUpdateDownload, kGameInstall, kGameFileCheck, kUninstall, kKitLook, kKitInstall, kOriginal };
  struct Ended {
    own::Result r;
    bool closing = false;  // the launcher closes: what the job did is kept, nothing said, shown, asked or started
    bool alone = false;    // CANCEL came once it was done: kept, and nothing started after it
  };

  Job(int id, Kind kind, int game) : id(id), kind(kind), game(game) {}
  ~Job();
  Job(const Job&) = delete;
  Job& operator=(const Job&) = delete;

  void start(std::string t, std::function<own::Result(const own::ProgressFn&)> op);
  void stop();                // CANCEL
  own::Progress progress() const;  // its progress
  void show(const own::Progress& p);

  const int id;
  const Kind kind;
  const int game;  // whose; -1: none, or not known yet
  std::string title;
  static constexpr int kNothing = -2;
  int holds = kNothing;  // the game whose files it changes, not asked meanwhile (Games::hold)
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

 private:
  friend class Jobs;
  own::Result result() const;
  std::thread th_;
  mutable std::mutex m_;
  own::Progress progress_;
  own::Result result_;
  bool alone_ = false, settling_ = false;
  int asks_ = -1;
};

class Jobs {
 public:
  // `ask`: a game whose files changed, asked again. `ending`: a job over, before its end (its part of the bar).
  Jobs(Games* games, std::function<void(int)> ask, std::function<void(const Job&, const own::Result&)> ending)
      : games_(games), ask_(std::move(ask)), ending_(std::move(ending)) {}

  Job& begin(Job::Kind kind, int game = -1);  // one still going is stopped first
  Job* now() const { return now_.get(); }     // null: none
  // The job done and its game's answer in: its end run. False: not yet.
  bool finish();
  // The launcher closes. leave: told to stop. close: waited for; one that ended well all the same runs its end, closing.
  void leave();
  void close();
  void drop() { now_.reset(); }  // stopped, its end never run

 private:
  void run_end(bool closing);
  Games* games_;
  std::function<void(int)> ask_;
  std::function<void(const Job&, const own::Result&)> ending_;
  std::unique_ptr<Job> now_;
  int last_ = 0;
};

}  // namespace sdlfe::core
