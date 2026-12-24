// The day each game was last played (docs/plan-launcher-pages.md, `last_played`), in <data folder>/last-played.txt. It
// stays on the player's computer: it is never sent, and no report or count reads it. The data folder comes with each
// call, as it can be moved while the launcher is open.
#pragma once
#include <map>
#include <string>

namespace sdlfe::core {

class Played {
 public:
  static constexpr const char* kFile = "last-played.txt";
  // "2026-12-23"; "" never: also when its line is missing, damaged, or later than `today` (a clock put right since).
  std::string last(const std::string& dir, const std::string& game, const std::string& today) const;
  void mark(const std::string& dir, const std::string& game, const std::string& today);

 private:
  using Days = std::map<std::string, std::string>;
  static Days read(const std::string& dir);
  mutable Days days_;
  mutable std::string read_from_;
  mutable bool read_ = false;
};

}  // namespace sdlfe::core
