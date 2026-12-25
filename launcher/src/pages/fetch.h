// Packages of the launcher's pages fetched while the launcher is open (docs/plan-launcher-pages.md, 3.2 and 3.5): on a
// thread of its own, one at a time. Nothing waits for it: a start with no connection shows what the keeper has.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "pages/keeper.h"

namespace rekit::pages {

// All of it is called on one thread, the launcher's own. The keeper outlives it.
class Fetch {
 public:
  // On the fetch's thread: the file at `url`, never more than `most` bytes of it, or false with why not. It ends within
  // moments once *stop is set (sdlfe::curl_get_pages).
  using Get = std::function<bool(const std::string& url, int seconds, uint64_t most, const std::atomic<bool>* stop, std::string* bytes, std::string* why)>;
  // `by_itself`: the launcher's switch "update the launcher by itself". Off: the network is left alone but for ask().
  Fetch(Keeper* keeper, bool by_itself, Get get);
  ~Fetch() { stop(); }

  void list(std::vector<LauncherPages> entries);  // a games list was put in use: what it offers
  void by_itself(bool on);                        // the switch: off stops a fetch begun by itself, at once
  int offered() const { return offered_; }        // with the switch off, the number there is to ask for; 0 none
  bool ask();                                     // the player did (UPDATE ALL). False: nothing is offered

  struct Ended {
    bool came = false;               // a package is in, for the next start
    std::vector<std::string> lines;  // for the log
  };
  // Again and again, `now_ms` the core's clock: what a fetch came to, once. After a failure it is tried again by itself.
  std::optional<Ended> tick(uint64_t now_ms);
  bool asking() const { return round_ != nullptr; }
  static constexpr uint64_t kAgainMs = 60 * 60 * 1000;

  // Before a quit and before the data folder moves: ended at once, the folder let go of, and nothing begun until go_on().
  void stop();
  void go_on();

 private:
  struct Round {
    std::thread th;
    std::atomic<bool> stop{false}, done{false};
    bool asked = false;
    Ended ended;  // the thread's until done
  };
  void begin(bool asked);
  void end();
  void look();
  void run(Round* r, const std::vector<LauncherPages>& entries);
  bool one(Round* r, const LauncherPages& e);

  Keeper* keeper_;
  Get get_;
  bool on_, stopped_ = false, failed_ = false;
  int offered_ = 0;
  uint64_t next_ = 0;  // when it is tried again; 0 not yet said
  std::vector<LauncherPages> entries_;
  std::unique_ptr<Round> round_;
};

}  // namespace rekit::pages
