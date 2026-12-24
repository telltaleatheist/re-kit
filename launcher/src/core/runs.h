// The games that run (docs/plan-launcher-core.md, 1.1): one run a game at most, from its start through its first frame to
// how it ended, and what is said of each. Starting a program, asking after it and letting it to the front are given
// here as Programs. One thread calls all of it.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/newest.h"

namespace sdlfe::core {

struct RunAsk {
  enum Kind {
    kSignals,    // says when its first frame is up (`ready_file`), and writes its own log
    kPlain,      // running from its start; asked again how it is once it has ended
    kConfigure,  // the game's settings in a window of their own: no play
  } kind = kPlain;
  int game = -1;
  std::string key, name;
  std::vector<std::string> args;  // its program first
  std::string ready_file, log;    // kSignals'
  std::string output;             // a file for what it prints, "" none
  // It runs from this program's own mount, which goes when this program ends: waited for then (leave), and a crash
  // said here.
  bool in_our_mount = false;
};

struct Programs {
  using Program = std::shared_ptr<void>;
  std::function<Program(RunAsk& ask, std::string* why)> start;  // null: it did not, `why`. Clears `output` when the file can't be written
  std::function<bool(const Program&, int* code)> ended;
  std::function<int(const Program&)> wait;
  std::function<bool(const Program&)> let_to_front;
  std::function<uint64_t()> now_ms;
  std::function<double()> slow_ms;               // without a first frame this long, it is said
  std::function<std::string(int)> exit_words;    // "closed with an error (1)"
};

struct RunEnd {
  RunAsk ask;
  int code = 0;
  double seconds = 0;
  bool again = false;     // it started itself again as a new process: it goes on, and nobody watches it
  bool at_start = false;  // it failed at its start: its files may be why
  std::string words;      // for the player, "" nothing to say
};

struct RunEvents {
  std::function<void(const std::string& words, bool good)> said;
  std::function<void()> changed;  // to be drawn again: a first frame, new words while it starts
  std::function<void(const RunAsk&, int code, bool leaving)> crashed;  // one in our mount
  std::function<void(const RunEnd&)> ended;
};

class Runs {
 public:
  Runs(std::string program, Programs programs, RunEvents events) : program_(std::move(program)), do_(std::move(programs)), on_(std::move(events)) {}

  bool start(RunAsk ask);  // false: it runs already, or it did not start (said)
  void look();             // each time round the loop
  // The launcher ends: a game goes on. One in our mount is waited for, `hide` called first.
  void leave(const std::function<void()>& hide);

  bool running(int game) const { return game >= 0 && runs_[game].program; }
  bool ready(int game) const { return running(game) && runs_[game].ready; }  // its first frame is up
  const std::string& name(int game) const { return runs_[game].ask.name; }
  bool any() const;
  bool any_starting() const;  // before its first frame

  static constexpr double kAtStartSeconds = 10;  // a kPlain one that fails sooner than this failed at its start

 private:
  struct Run {
    RunAsk ask;
    Programs::Program program;
    uint64_t began = 0;
    bool ready = false, slow = false;
    std::string words;  // the game's own before its first frame
    double words_read = -1e9;
    std::filesystem::file_time_type since{};  // its start, by the files' clock: a log older than it is not this run's
  };
  void over(int game, int code);
  double ms(const Run& r) const { return static_cast<double>(do_.now_ms() - r.began); }

  std::string program_;  // as log lines name it
  Programs do_;
  RunEvents on_;
  PerGame<Run> runs_;
};

}  // namespace sdlfe::core
