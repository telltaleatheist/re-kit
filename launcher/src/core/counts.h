// What the launcher counts, and what of it is still to send (docs/plan-launcher-core.md, 1.1): finished installs and
// updates, the start's report and each PLAY's (docs/launcher.md in mw3-re, Counts and The report). Each is sent once
// on a thread of its own, never retried or kept for later. It knows no screen, catalog or family: they come as values.
#pragma once
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/clock.h"

namespace sdlfe::core {

// Where a count goes, asked for each: the switch, the catalog and the data folder change while the launcher is open.
struct CountsTo {
  bool on = true;                                // send_update_counts, the one switch for all that is sent
  std::string counts, report;                    // the addresses the catalog in use names, "" none
  std::string counts_stand_in, report_stand_in;  // the checks' server instead (MW3_COUNTS_TO, MW3_REPORT_TO)
  bool check_run = false;                        // sends to a stand-in only: each one's fresh folder is a "first install"
  std::string dir;                               // the data folder: the dates of the reports sent
};

// One finished install or update: `kind` install|update|self, `src` github|mirror|none, `via` launcher|hand.
struct Count {
  std::string kind, game, from, to, src, via = "launcher";
};

class Counts {
 public:
  // One address asked within `seconds`, its answer dropped; false with why it failed. Called on a thread of Counts'.
  using Send = std::function<bool(const std::string& url, int seconds, std::string* error)>;
  // `family` and `version`: the names the counts and reports go under (family.h's report_name, own_version()).
  Counts(std::string family, std::string version, Clock clock, Send send);
  ~Counts() { stop(); }
  Counts(const Counts&) = delete;
  Counts& operator=(const Counts&) = delete;

  void update(const CountsTo& to, const Count& c);
  // The launcher's own install or update: sent by start().
  void own(Count c) { own_.push_back(std::move(c)); }
  bool start_waits() const { return start_ || !own_.empty(); }
  // What the start has to send, once: each part waits for a catalog that names its address, until `final` (no other
  // catalog is coming). `games`: the installed ones.
  void start(const CountsTo& to, const std::vector<report::Game>& games, bool final);
  void play(const CountsTo& to, const report::Game& game);
  // Waits for the threads: the caller stops their asks first (stop_asking).
  void stop();

 private:
  std::string report_base(const CountsTo& to, const char* what) const;
  void send_report(const CountsTo& to, const std::string& url, const std::string& subject, const report::Date& today);

  const std::string family_, version_;
  const Clock clock_;
  const Send send_;
  std::vector<Count> own_;
  bool start_ = true;  // the start's report is still to go
  std::vector<std::thread> threads_;
};

}  // namespace sdlfe::core
