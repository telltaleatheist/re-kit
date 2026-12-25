// All that one press starts (docs/plan-launcher-pages.md, 2.6): UPDATE ALL's games and the launcher, or a game and those it
// needs, one after another in the player's line, and how each went.
#pragma once
#include <functional>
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
    std::string code = {};  // failed: the interface's name for that; "": the words alone
  };

  Group() = default;
  Group(Rule rule, const std::vector<int>& games);

  // The next in turn, at work from now on; null while one is, or with none left. The launcher only when none failed, or
  // once `launcher_go`: until then it waits.
  Item* next();
  Item* at_work();
  void done();
  void failed(const std::string& why, const std::string& code = "");
  void canceled();                      // with all that wait; what is done stays
  void skipped(const std::string& why);  // left out: nothing to do for it, or not now
  void again();                         // back in turn: what it waited for did not do its work
  void launcher_go() { launcher_go_ = true; }

  bool any(State s) const;
  bool over() const;  // none at work, none to begin
  std::vector<int> waiting() const;
  const std::vector<Item>& items() const { return items_; }
  Rule rule() const { return rule_; }

 private:
  int turn() const;  // the next one's place; -1 none
  void end(State s, const std::string& why);
  void leave_out(State s, const std::string& why);  // all that wait
  Rule rule_ = kEach;
  std::vector<Item> items_;
  int at_ = -1;
  bool launcher_go_ = false;
};

// A press's group at work: each game's job begun in its turn, and what its end does to the rest. One at a time.
class GroupRun {
 public:
  enum Coming { kNo, kNow, kHeld };  // the background's update of a game: none, under way, waiting for it to close
  struct On {
    std::function<std::string(int)> leave;  // why the game's turn is passed over ("it's running"); "": it isn't
    std::function<Coming(int)> coming;
    std::function<bool(int)> start;         // its job, in the player's line; false: none began
    std::function<bool(int)> is_in;         // the background's update of it went in
    std::function<void(const Group::Item&)> said;  // its state changed: at work, waiting for the background, or over
    std::function<void()> over;             // the last one's end
  };
  explicit GroupRun(On on) : on_(std::move(on)) {}

  void begin(Group::Rule rule, const std::vector<int>& games);
  void ended(bool ok, bool canceled, const std::string& why, const std::string& code = "");  // the one at work's job; nothing without one
  void look();  // each time round the loop: the background's update that is waited for
  // CANCEL: the one at work's job is the caller's to stop; the rest are canceled as it ends, however it ends. True: it
  // only waited for the background's update, which goes on: over at once.
  bool cancel();
  void launcher_go();  // the launcher after a failure: its press
  void clear() { group_ = {}, background_ = canceled_ = false; }

  const Group& group() const { return group_; }
  bool background() const { return background_; }  // the one at work is the background's update, waited for
  // A game that others wait for: what it needs besides comes before them (its original files).
  bool needs_wait() const { return group_.rule() == Group::kNeeded && group_.any(Group::kWaiting); }

 private:
  void go_on();
  On on_;
  Group group_;
  bool background_ = false, canceled_ = false;
};

}  // namespace sdlfe::core
