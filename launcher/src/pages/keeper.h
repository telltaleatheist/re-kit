// The launcher's pages updated on their own (docs/plan-launcher-pages.md, 3.3 to 3.5): which packages are kept, which
// pages the window is given, in what order, and what became of them. Neither window nor network here.
//
// In the data folder, pages/: each package's zip with its .sig, pages.json (which came up last, which are given up on),
// and trying/, whose note says which package is being opened, while its lock says that a launcher is still at it.
#pragma once
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "pages/package.h"
#include "rekit/catalog.h"
#include "rekit/folder_update.h"

namespace rekit::pages {

class Keeper {
 public:
  struct Setup {
    std::string dir;       // <data folder>/pages; made when something is kept
    std::string name;      // whose pages this launcher takes (family.json)
    std::string launcher;  // this launcher's version; not X.Y.Z ("", "3.0.0-dev-g1a2b3c4"): a development build
    int interface_no = 1;     // the newest it has
    std::string own;       // the app's own pages: a folder with page.json
    std::vector<std::string> keys;  // the ones good now
    bool own_only = false;  // --own-pages: this start shows the app's own, fetches none, and leaves what is kept and noted as it is
  };
  // A development build is new enough for every package, as for the games' (core/catalog.cpp), and keeps its own in
  // <dir>-development: it changes nothing of the player's launcher that has the same data folder.
  explicit Keeper(Setup setup);
  ~Keeper();  // a launcher that ends in order: what it was opening isn't held against that package

  // Pages for the window to try: a package's zip with the sum it must have when it is read, or the app's own folder.
  struct Set {
    int number = 0;
    std::string launcher, at, sha256;  // sha256 "": the folder
  };
  // Best first, the app's own last and always there. Chosen once: a package that comes in later is for the next start.
  std::vector<Set> order();
  // What the window says of the n-th of them. passed(): it went on to the next. `code`: "late" (given up on the second
  // time), "damaged" (thrown away, and fetched again), anything else (given up on at once).
  void up(size_t n);
  void passed(size_t n, const std::string& code, const std::string& words);

  // Of a list's entries, the one to fetch now, if any: better than all there is here.
  std::optional<LauncherPages> wanted(const std::vector<LauncherPages>& entries);
  // Before it is fetched, until let_go(): the folder is this launcher's to write, and has room. "" or why not. What
  // another launcher put there meanwhile is then known.
  std::string hold(const LauncherPages& entry);
  void let_go();
  // Its bytes as they came, whoever sent them: checked, and kept for the next start. "" or why not.
  static constexpr char kNotTheFile[] = "not the file the list names";
  std::string take(const LauncherPages& entry, const std::string& zip);

  struct Passed {
    int number = 0;
    std::string launcher, why;
  };
  struct State {
    int number = 0, waiting = 0;  // on the screen (0: none yet, or pages without one); in at the next start
    std::vector<Passed> passed;
  };
  State state();
  std::string said();  // for the log and the crash report: "pages 13; passed over 14: a script's error: ..."

  void keys(std::vector<std::string> now);
  void move_to(const std::string& dir);  // the data folder was moved, with what is in it

 private:
  struct Kept : Set {
    bool operator<(const Kept& o) const;  // o is the better one
  };
  bool usable(int number, const std::string& launcher) const;  // by this launcher, better than its own, not given up on
  std::vector<Kept> read_kept();                                // the good ones, best first
  void tidy();
  void give_up(const Set& s, const std::string& why);
  bool hold_trying(bool* busy = nullptr);
  bool note(const Set& s);
  void note_done();
  void load();
  void read_state();
  bool save();
  std::string file(int number) const;
  std::string folder(const std::string& dir) const { return development_ ? dir + "-development" : dir; }

  std::mutex m_;
  Setup s_;
  bool development_ = false;
  About own_;
  std::vector<Set> order_;
  size_t shown_ = SIZE_MAX;
  std::vector<Kept> kept_;
  bool loaded_ = false;
  int good_ = 0, before_ = 0;  // came up last, and before that
  std::vector<int> late_;      // once
  std::vector<Passed> passed_;
  std::unique_ptr<FolderLock> trying_, held_;  // held_: the folder, from hold() to let_go()
};

}  // namespace rekit::pages
