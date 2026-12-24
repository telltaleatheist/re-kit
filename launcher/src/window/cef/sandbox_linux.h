#pragma once
#include <string>

namespace rekit::window {
// What Chromium's sandbox needs, tried in a process of its own: a user namespace with rights in it. Some systems give
// none, some (Ubuntu since 23.10, unless the program has a rule there) one without rights. Without this check
// Chromium would end the program. "" when it can be had, else why not.
std::string sandbox_refused();
}  // namespace rekit::window
