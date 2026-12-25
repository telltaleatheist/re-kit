#pragma once
// How the lines get to the window and back: link_library_mac.mm (in the launcher's own process), link_program_posix.cpp and
// link_program_win.cpp (a program of its own).
#include <memory>
#include <string>

#include "window/lines.h"
#include "window/window.h"

namespace rekit::window {

class Link {
 public:
  virtual ~Link() = default;  // the window ends
  // False: *words says why. What the window says goes into `in`, which ends when the window does.
  virtual bool start(const Options& options, Queue* in, std::string* words) = 0;
  virtual bool send(std::string line, const std::string& key) = 0;  // never waits; false: the window takes nothing any more
  virtual void wait(int ms) = 0;
  const char* code = "start";  // start()'s False: why, by name
  bool failed = false;  // it is ended at once, not asked
};

std::unique_ptr<Link> make_link();

}  // namespace rekit::window
