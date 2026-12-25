#pragma once
// The libraries the window's program needs of a Linux system (docs/launcher-window.md, A package's libraries).
#include <string>
#include <vector>

namespace rekit::window {

struct Libraries {
  std::string path;                  // for LD_LIBRARY_PATH: the package's own copy of each one this system lacks, and of no other
  std::vector<std::string> missing;  // neither here nor in the package
};
// Asks the system's own loader, as ldd does. A program that can't be asked has nothing missing: starting it says why.
Libraries find_libraries(const std::string& program);

}  // namespace rekit::window
