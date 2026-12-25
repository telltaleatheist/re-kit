// The banner items the player put away (docs/plan-launcher-pages.md, `banner_hide`), a key a line in
// <data folder>/banner-hidden.txt; kAll: the banner itself. The data folder comes with each call, as it can be moved while
// the launcher is open.
#pragma once
#include <set>
#include <string>

namespace sdlfe::core {

class BannerHidden {
 public:
  static constexpr const char* kFile = "banner-hidden.txt";
  static constexpr const char* kAll = "*";
  bool has(const std::string& dir, const std::string& key) const;
  // False: it couldn't be written, and nothing changed.
  bool set(const std::string& dir, const std::string& key, bool hidden);

 private:
  mutable std::set<std::string> keys_;
  mutable std::string read_from_;
  mutable bool read_ = false;
};

}  // namespace sdlfe::core
