// The launcher's own newer version (docs/plan-launcher-core.md, step 12): asked for on a thread, downloaded quietly in a
// line of its own to be put in place at the next start, or at once when the player says so. The asking, the download and
// the way it is put in place are given here (sdl_update's). One thread calls all of it.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/installs.h"
#include "core/jobs.h"
#include "upgrades/update/update.h"

namespace sdlfe::core {

struct OwnUpdateWork {
  using Release = upgrades::update::Release;
  using Verdict = upgrades::update::Verdict;
  struct Got {
    bool ok = false, cancelled = false, github = false;
    std::string path, words;
  };
  struct In {
    bool ok = false;
    std::string words, restart;  // what to start next, "" nothing
  };
  // On threads. `dir`: folder() as the work began, so a data folder moved meanwhile changes nothing for it.
  std::function<Verdict()> check;
  std::function<bool(const std::string& dir, const Release&, const std::function<bool()>& go_on, std::string* words)> stage;
  std::function<Got(const std::string& dir, const Release&, const std::function<bool(double fraction, uint64_t got, bool checking)>&)> download;
  std::function<void(const std::string& dir)> forget;  // a canceled download's part
  std::function<In(const std::string& dir, const std::string& path)> install;
  // On the caller's.
  std::function<std::string()> folder;  // the launcher's data folder
  std::function<std::string(const Verdict&, bool asked)> too_old;  // the next one needs a newer system: said once, or when asked; "" no
  std::function<bool(const Release&)> taken_back;
  std::function<std::string()> cannot;  // why nothing can be put in place, looked at before anything is downloaded; "" it can
  std::function<void(const Release&, bool github)> note;  // for the new one, at its first start
  std::function<bool(const std::string& program)> start;
  std::vector<std::string> missing() const;
};

struct OwnUpdateEvents {
  std::function<bool()> may_stage;  // whether it may be downloaded quietly now
  std::function<void(bool ok, const std::string& words)> staged;  // by itself: ready for the next start, or not, and why. None for one stopped
  std::function<void(const upgrades::update::Release&)> begins;  // the player's: its notes, its bar
  std::function<void()> work_begins;
  std::function<void(const own::Result&)> ended;
  std::function<bool()> may_restart;
  // It is in. `started`: the new one runs already, or its Setup does; false: it could not be started, and the player does.
  std::function<void(bool started)> leave;
  std::vector<std::string> missing() const;
};

class OwnUpdate {
 public:
  using Verdict = upgrades::update::Verdict;
  // `product`: its name, as the download's line says it.
  OwnUpdate(Jobs* jobs, std::string product, OwnUpdateWork work, OwnUpdateEvents events);
  ~OwnUpdate() { stop(); }
  const std::vector<std::string>& missing() const { return missing_; }

  void check();                 // on a thread; one that is out is this one's
  bool checking() const { return asked_ != nullptr; }
  bool look(bool asked);        // the answer in: true once. `asked`: by the player, not at the start
  void check_now(bool asked);   // here, waited for (a picture's)
  void stop();                  // waits for the check: the caller stops its asks first (stop_asking)

  std::string cannot() const { return missing_.empty() ? work_.cannot() : std::string(); }
  const Verdict* newer() const { return newer_.get(); }  // null: none known
  bool failed() const { return failed_; }                // the last check, or none yet
  const std::string& too_old() const { return too_old_; }

  // What is offered was taken back: forgotten, and another asked for. True: it was.
  bool taken_back();

  // UPDATE: downloaded, checked, put in place, the new one started.
  std::optional<Refused> install();

  bool staging() const { return stage_ == kComing; }
  const char* status() const;  // of a newer one: "available", "downloading" or "restart"

 private:
  enum Stage { kNone, kComing, kStaged, kNotStaged };
  struct Asked {
    std::thread th;
    std::atomic<bool> done{false};
    Verdict verdict;
  };
  void answered(const Verdict& v, bool asked);
  void stage();
  Jobs* jobs_;
  std::string product_;
  OwnUpdateWork work_;
  OwnUpdateEvents on_;
  std::vector<std::string> missing_;
  std::unique_ptr<Asked> asked_;
  std::shared_ptr<const Verdict> newer_;
  bool failed_ = true;
  std::string too_old_;
  Stage stage_ = kNone;
};

}  // namespace sdlfe::core
