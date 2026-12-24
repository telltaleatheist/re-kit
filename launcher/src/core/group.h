// All that one press starts (docs/plan-launcher-pages.md, 2.6): UPDATE ALL's games and the launcher, or a game and those it
// needs, one after another in the player's line, and how each went.
#pragma once
#include <string>
#include <vector>

namespace sdlfe::core {

class Group {
 public:
  enum State { kWaiting, kWorking, kDone, kFailed, kCanceled, kSkipped };
  static const char* name(State s);  // the interface's word for it, which pages rely on
  // kEach: one that fails stops none of the others. kNeeded: it leaves out all after it, which need it.
  enum Rule { kEach, kNeeded };
  static constexpr int kLauncher = -1;  // an item's game: the launcher itself, which restarts. Last.
  struct Item {
    int game = kLauncher;
    State state = kWaiting;
    std::string words;  // failed or skipped: why
  };

  Group() = default;
  Group(Rule rule, const std::vector<int>& games);

  // The next in turn, at work from now on; null while one is, or with none left. The launcher only when none failed, or
  // once `launcher_go`: until then it waits.
  Item* next();
  Item* at_work();
  void done();
  void failed(const std::string& why);
  void canceled();                      // with all that wait; what is done stays
  void skipped(const std::string& why);  // left out: nothing to do for it, or not now
  void again();                         // back in turn: what it waited for did not do its work
  void launcher_go() { launcher_go_ = true; }

  bool any(State s) const;
  bool over() const;  // none at work, none to begin
  std::vector<int> waiting() const;
  const std::vector<Item>& items() const { return items_; }

 private:
  int turn() const;  // the next one's place; -1 none
  void end(State s, const std::string& why);
  void leave_out(State s, const std::string& why);  // all that wait
  Rule rule_ = kEach;
  std::vector<Item> items_;
  int at_ = -1;
  bool launcher_go_ = false;
};

}  // namespace sdlfe::core
