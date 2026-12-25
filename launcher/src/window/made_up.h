#pragma once
// A launcher that isn't there, for a page that is only looked at (tools/page_picture, check.h): the state of
// docs/examples/launcher-state.json, and the answers it gives.
#include <string>

#include "json.h"
#include "window/window.h"

namespace rekit::window {

class MadeUp {
 public:
  MadeUp();
  detail::Json state;
  static const char* text();       // the state as it is written
  static const char* questions();  // docs/examples/questions.json
  void give(Window* w) const;      // all of it
  // What an action is answered with when nothing goes wrong. store_set is done: a page can't show itself without it.
  std::string answer(Window* w, const Action& a);
};

std::string json(const detail::Json& v);
detail::Json* field(detail::Json* in, const std::string& key);  // null: there is none

}  // namespace rekit::window
