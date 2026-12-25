// One changer at a time, over every launcher and command on one data folder (docs/plan-launcher-pages.md, 2.12): locks of
// the system's on files in <data folder>/locks. A file there means nothing by itself and stays for good; the system frees
// a lock when its program ends, however it ends. Where the system can't lock (some network drives, a folder that can't be
// written to) every take is given, as before there were any. Any thread may call it.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sdlfe::core {

using LockHold = std::shared_ptr<void>;  // held until the last one goes

struct LockGot {
  LockHold hold;         // null: refused, or no locks here
  bool refused = false;
  bool shared = false;   // refused as others share it (a game that runs), not as one has it alone
  std::string doing;     // what that one does: one of the words below, "" not known
};

class Locks {
 public:
  enum How { kAlone, kShared };
  static constexpr const char* kFolder = "locks";
  static constexpr int kSaveWaitMs = 2000;
  // What a game's lock is held for, in its file for the others' words alone.
  static constexpr const char *kInstalled = "installed", *kUpdated = "updated", *kRemoved = "uninstalled", *kSetUp = "set up", *kMoved = "moved";

  ~Locks();
  // The data folder in use, "" none yet: no locks. This launcher is open in it from then on (its open.lock shared).
  // False: another one is moving it.
  bool open(const std::string& data_folder, int wait_ms = kSaveWaitMs);
  const std::string& folder() const { return folder_; }

  // Of these, one this launcher holds already is given again, however it is asked for: what may go on at once in here is
  // Jobs' to say. A take is tried for a moment, so that another's look (below) never refuses one.
  // The game, to change it: said to the others now, and once it is let go of.
  LockGot change(const std::string& game, const char* doing);
  LockGot mend(const std::string& game);      // the same, unsaid: a start's mending
  LockGot play(const std::string& game);      // shared by every launcher it runs from
  LockGot download(const std::string& game);  // its release's file coming, the game itself free
  LockGot own_update(int wait_ms = 250);      // the launcher's own: its download, and its putting in place
  // One window for each data folder: true, this launcher's now, for as long as it is open, in the folder it moves to as
  // well. False: another launcher has its window there, still after `wait_ms`. A command, a check and an update's helper
  // never ask for it, so they are never in the way of one.
  bool only_window(int wait_ms);
  void window_closed();  // this launcher goes on without one (leave() waits for a game): another may open its own
  // The data folder itself, to move it: no other launcher open in it. Two that ask at once: one wins or both are refused.
  LockGot everything();

  // Another launcher has this game, as last seen: what it does with it. look: seen now.
  bool elsewhere(const std::string& game, std::string* doing = nullptr) const;
  bool look(const std::string& game);
  // Once a second: the games others began or ended work on since the last time, one whose launcher was killed too.
  std::vector<std::string> news();

  // `write`, which reads its file again and changes its own part of it, with launcher.lock held; every such write of this
  // launcher one after the other. False: another has had the lock for 2 seconds. It is kept then, and written, in its
  // turn, as soon as that one lets go (write_kept, once a second), so whoever asked goes on as if it were written.
  bool save(std::function<void()> write);
  bool save_now(const std::function<void()>& write);  // or not at all: false, and nothing is kept
  bool saves_kept() const;
  bool write_kept();                       // true: the last of them is written now
  void write_kept_at_end();                // waits 2 seconds, then writes without the lock: a late write before a lost one

 private:
  struct File;
  LockGot take(const std::string& name, How how, int wait_ms, const char* doing = "");
  bool raise_now(const std::string& game);
  void raise(const std::string& game);
  std::map<std::string, std::string> counts() const;
  std::string path(const std::string& name) const;

  mutable std::recursive_mutex m_;         // the maps
  std::recursive_mutex saving_;            // one save at a time in here too
  std::string folder_;
  bool said_ = false;                      // that there are no locks here
  std::map<std::string, std::weak_ptr<File>> mine_;
  LockHold open_, window_;
  std::map<std::string, std::string> seen_, others_;  // each game's count; the games another has, and what for
  std::vector<std::string> owed_;          // counts not raised yet
  std::vector<std::function<void()>> kept_;
};

}  // namespace sdlfe::core
