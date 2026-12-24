// The newest version of each game and of the list they come from (docs/plan-launcher-core.md, 1.1): asked on threads,
// their answers taken on the main thread.
#pragma once
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "upgrades/update/games.h"

namespace sdlfe::core {

// Something for each game, by its place in the catalog: as many as are asked for. A reference stays good as it grows.
template <class T>
class PerGame {
 public:
  T& operator[](int i) {
    if (static_cast<size_t>(i) >= all_.size()) all_.resize(static_cast<size_t>(i) + 1);
    return all_[static_cast<size_t>(i)];
  }
  const T& operator[](int i) const {  // one never set: a new one's
    static const T none{};
    return static_cast<size_t>(i) < all_.size() ? all_[static_cast<size_t>(i)] : none;
  }
  int size() const { return static_cast<int>(all_.size()); }  // of those ever set
  auto begin() { return all_.begin(); }
  auto end() { return all_.end(); }
  auto begin() const { return all_.begin(); }
  auto end() const { return all_.end(); }

 private:
  std::deque<T> all_;
};

class Newest {
 public:
  using Check = upgrades::update::GameCheck;
  using CheckFn = std::function<Check(int game, const std::string& tag)>;  // on a thread of its own
  struct Ask {
    int game;
    std::string tag;     // the installed copy's, "" none
    bool asked = true;   // false: not asked, nothing known of it
    bool counts = true;  // false: no answer says nothing of the connection (a coming game may have no releases to read)
  };
  ~Newest() { stop(); }

  Check& operator[](int i) { return checks_[i]; }
  const Check& operator[](int i) const { return checks_[i]; }
  auto begin() const { return checks_.begin(); }
  auto end() const { return checks_.end(); }

  void ask(std::vector<Ask> asks, CheckFn check);  // every game at once
  bool asking() const { return round_ != nullptr; }
  // The answers once all are in: false until then. `tag_now`: the copy's now, as it may have been installed or updated
  // meanwhile; `took` each game whose answer counts, in order. No answer where there was one before: as known.
  bool take(const std::function<std::string(int)>& tag_now, const std::function<void(int, const Check&)>& took);
  void installed(int i, const std::string& tag);  // the copy's now: what is known judged against it
  // None of the games asked in the last round was answered for, not counting those whose silence says nothing.
  bool offline() const { return offline_; }
  void set_offline(bool on) { offline_ = on; }
  void stop();  // waits for the threads: the caller stops their asks first (stop_asking)

 private:
  struct Round {
    std::thread th;
    std::atomic<bool> done{false};
    std::vector<Ask> asks;
    std::vector<Check> answers;
  };
  std::unique_ptr<Round> round_;
  PerGame<Check> checks_;
  bool offline_ = false;
};

// The catalog fetched while the launcher is open: one fetch at a time, and a newer one that waits to be used.
class CatalogFetch {
 public:
  ~CatalogFetch() { stop(); }
  // `fetch` on a thread: true when it cached a newer one. False: one is under way.
  bool begin(std::function<bool()> fetch);
  bool asking() const { return th_.joinable(); }
  void collect();                             // a finished one's answer
  bool pending() const { return pending_; }   // a newer one waits
  bool waits(const std::string& why);         // it can't be used yet: true once for each reason
  void used() { pending_ = start_ = false, why_.clear(); }

  void next_at(uint64_t ms) { next_ = ms; }   // the next fetch, by the core's clock; 0 none
  bool due(uint64_t now) const { return !asking() && next_ && now >= next_; }

  // The start's fetch isn't in use yet: until it is, or has nothing newer, an older cached list may name what the live
  // one no longer does.
  void begun_at_start() { start_ = asking(); }
  bool start_waits() const { return start_; }
  void stop();  // as Newest's

 private:
  std::thread th_;
  std::atomic<bool> done_{false};
  bool newer_ = false;  // the thread's until done_
  bool pending_ = false, start_ = false;
  std::string why_;
  uint64_t next_ = 0;
};

}  // namespace sdlfe::core
