// A page's own small values (docs/plan-launcher-pages.md, 2.8): each JSON under a name, all in one file in the data
// folder. Nothing the launcher itself reads is in it, so a lost one costs a page's choices, never a game. The web pages
// are its first caller (BT-187: `store_set`, `launcher.state.store`); until then only its test is.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "core/json_text.h"

namespace sdlfe::core {

class Store {
 public:
  static constexpr const char* kFile = "page-store.json";
  static constexpr size_t kLongest = 64u << 10;  // all of it, as all() gives it
  enum class Result { kDone, kFull, kNotJson, kNotSaved };  // any but kDone changes nothing

  // Every value as one JSON object, "{}" when there are none. The data folder comes with each call: it can be moved
  // while the launcher is open, and what was read goes on in the new one.
  std::string all(const std::string& dir);
  // `value` (JSON) kept under `name`; null removes it. A file that does not read is kept as page-store.json.bad.
  Result set(const std::string& dir, const std::string& name, const std::string& value);

 private:
  void read(const std::string& dir);
  Json values_;
  bool read_ = false, broken_ = false;  // broken_: the file there does not read
};

}  // namespace sdlfe::core
