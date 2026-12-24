// What a game's program says of itself (--status, rekit/status.h), asked on a thread of its own: one ask a game
// (core/games.h). An ask belongs to the copy it was begun for; let go of, nobody reads its answer and its program is
// ended, that one and no other.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "rekit/status.h"

namespace sdlfe::core {

struct Question {
  std::string bin;
  std::vector<std::string> args;  // after --status
  int seconds = 10;               // given this long
  std::string never;              // why it is not asked at all, "" it is
  bool same(const Question& q) const { return bin == q.bin && args == q.args; }
};

struct Answer {
  bool ok = false;
  rekit::Status said;
  std::string why;                // not ok
  std::function<void()> see_out;  // its program would not end when told to: returns once it has
};

// Asks and waits, on the ask's thread; `stop` set: its program is ended.
using AskFn = std::function<Answer(const Question&, const std::atomic<bool>& stop)>;

struct Asked {
  Question q;
  Answer a;  // once done
  std::atomic<bool> stop{false}, done{false};
  std::atomic<bool> ended{false};  // its program is gone
};
std::shared_ptr<Asked> begin_ask(const Question& q, const AskFn& ask);

// The programs still answering for a game whose files are about to change: waited for on the work's own thread.
class Ending {
 public:
  explicit Ending(std::vector<std::shared_ptr<Asked>> asks = {}) : asks_(std::move(asks)) {}
  bool wait(int ms) const;  // false: one still runs

 private:
  std::vector<std::shared_ptr<Asked>> asks_;
};

// A PLAY pressed while its game is being asked. Shown on its button; another press ends it. The answer starts the game
// only when the player could see that it would: at once, or the button still in sight.
class PlayWait {
 public:
  static constexpr unsigned long long kUnseenMs = 5000;
  void begin(int game, int press, unsigned long long now) { game_ = game, press_ = press, at_ = now; }
  bool on() const { return game_ >= 0; }
  int game() const { return game_; }
  int press() const { return press_; }  // 0: a press that starts nothing
  bool pressed(int id);                 // another press: true when it ended the wait
  void end() { game_ = -1, press_ = 0; }
  bool may_start(unsigned long long now, bool in_sight) const { return on() && press_ && (in_sight || now - at_ <= kUnseenMs); }

 private:
  int game_ = -1, press_ = 0;
  unsigned long long at_ = 0;
};

}  // namespace sdlfe::core
