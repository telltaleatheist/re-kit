#pragma once
// A game's settings file, which holds its controls (docs/controls.md): read whole ("" when it isn't there), and written
// through a .new file renamed over it.
#include <string>

namespace rekit {

std::string read_controls_text(const std::string& path);
bool write_controls_text(const std::string& path, const std::string& text);

}  // namespace rekit
