// WHAT'S NEW, kept (docs/plan-launcher-core.md, 1.1; mw3-re's docs/launcher.md, A game's page): each game's release
// notes, cached for a start without a connection, and the version whose notes each page last knew installed, for the
// one landing on them after an update. In <data folder>/whats-new: <key>.json and seen.txt. The data folder comes with
// each call: it can be moved while the launcher is open, and what was read goes on in the new one.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "upgrades/update/whats_new.h"

namespace sdlfe::core {

class Notes {
 public:
  using List = std::vector<upgrades::update::Notes>;  // newest first
  const List& of(const std::string& dir, const std::string& game) const;
  // A check's notes in use, and cached when they changed; none given changes nothing. `merge`: some releases' only (the
  // catalog's one, a short list's), put into those known.
  void keep(const std::string& dir, const std::string& game, const List& notes, bool merge);
  // The version last marked, "" never.
  const std::string& seen(const std::string& dir, const std::string& game) const;
  void mark_seen(const std::string& dir, const std::string& game, const std::string& tag);

 private:
  List& read(const std::string& dir, const std::string& game) const;
  // Each file is read at the first ask.
  mutable std::map<std::string, List> notes_;
  mutable std::map<std::string, std::string> seen_;
  mutable bool seen_read_ = false;
};

}  // namespace sdlfe::core
