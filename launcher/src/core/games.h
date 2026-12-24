// The games on this computer (docs/plan-launcher-core.md, 1.1): for each, which copy is in use and what its program
// says of itself (core/asks.h). No fixed number of games. One thread owns all of it.
//
// A late answer never counts for another copy: whatever changes a copy or its files lets go of the ask under way.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/asks.h"
#include "upgrades/update/games.h"

namespace sdlfe::core {

struct Game {
  // The copy PLAY starts (2026-11-24): the package's own beside this program, the launcher's (its games folder or the
  // player's picked one), or one installed without the launcher and linked.
  enum Source { kNoCopy, kBeside, kOwnCopy, kLinked };
  Source source = kNoCopy;
  std::string bin;                   // its program, "" none
  bool beside = false;
  bool has_own = false;              // the launcher's copy is there, in use or not
  upgrades::update::InstalledGame own;
  std::string linked, linked_tag;
  std::string place, files_place;    // the folders picked for it and for its original files, "" the usual
  std::string family, family_why;    // its folder in the family folder, and why another than the usual
  // What its program said last.
  rekit::Status status;
  bool known = false;                // false: nothing yet, or no answer (`why`)
  bool fresh = false;                // said since the last frame() began
  bool checking = false;             // nothing known, and being asked
  std::string why;
  std::string tag() const { return source == kOwnCopy ? own.tag : source == kLinked ? linked_tag : std::string(); }
};

class Games {
 public:
  explicit Games(AskFn ask) : ask_(std::move(ask)) {}
  ~Games() { close(0); }
  Games(const Games&) = delete;
  Games& operator=(const Games&) = delete;

  const Game& operator[](int i) const;  // one never set: no copy

  void set_place(int i, const std::string& dir) { at(i).g.place = dir; }
  void set_files_place(int i, const std::string& dir) { at(i).g.files_place = dir; }
  void set_family(int i, const std::string& folder, const std::string& why) { at(i).g.family = folder, at(i).g.family_why = why; }
  void set_beside(int i, const std::string& bin);  // "" none
  // Its copies as found: the launcher's (`program` "" none) and the linked one. The newer is in use, the launcher's on a
  // tie (an UPDATE of a linked copy goes into the launcher's folder, and takes over from it); one beside before both.
  // Another copy or version than before: nothing is known of it.
  void set_copies(int i, const upgrades::update::InstalledGame& own, const std::string& program, const std::string& linked, const std::string& linked_tag);
  void set_installed(int i, const upgrades::update::InstalledGame& own, const std::string& program);  // just put in, and in use
  void set_status(int i, const rekit::Status& s);  // asked another way

  void ask(int i, const Question& q);  // joins the same question's ask; another question's is let go of
  void changed(int i);                 // its files: what is being said of them is dropped
  void forget(int i, bool checking);   // nothing known until the next answer
  bool asking(int i) const;            // under way, answered and not taken yet, or owed
  bool answered(int i) const;
  bool take(int i);                    // the answer in use; false: none yet
  void wait(int i) const;              // until answered; at once when none is under way
  bool any_asking() const;
  void frame();                        // a new frame: nothing is fresh

  // Work about to change a game's files (-1: any game's): its asks stopped, none begun until as many release() calls.
  Ending hold(int i);
  void release(int i);
  bool held(int i) const;
  bool owed(int i) const;  // an ask the hold stopped or kept back, not begun again yet

  void close(int ms);  // every ask let go of, and given `ms` to end

 private:
  struct Entry {
    Game g;
    std::shared_ptr<Asked> now;
    std::vector<std::shared_ptr<Asked>> old;  // let go of, their programs perhaps still ending
    int holds = 0;
    bool owed = false;
  };
  Entry& at(int i);
  const Entry* find(int i) const { return i >= 0 && i < static_cast<int>(all_.size()) ? &all_[static_cast<size_t>(i)] : nullptr; }
  static void drop(Entry& e);
  void use(int i, Game::Source source, const std::string& bin, const std::string& was);
  AskFn ask_;
  std::vector<Entry> all_;
  int holds_all_ = 0;
};

// A copy installed without the launcher (2026-11-24): which one is linked. `kept`: the one linked before, still there
// and this game's (program "" none); `found` elsewhere, in the order looked; `unlinked`: the one the player unlinked,
// never taken by itself. The kept one stays unless a newer release was found (mech1-remake-re #2).
struct FoundCopy {
  std::string program, version;
};
FoundCopy choose_link(const FoundCopy& kept, const std::vector<FoundCopy>& found, const std::string& unlinked);

}  // namespace sdlfe::core
