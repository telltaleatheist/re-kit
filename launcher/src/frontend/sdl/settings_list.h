#pragma once
// BT-152: the launcher's settings a player switches on and off, as rows: each a name, the line under it and its state,
// drawn as "switch" buttons (launcher_ui.cpp's markup, launcher.rcss's .switch) in whichever screen shows them. A row
// pressed flips its setting, in use at once and saved to the player's launcher-settings.json (settings::save).
#include <string>
#include <vector>

#include "frontend/sdl/launcher_settings.h"
#include "frontend/sdl/launcher_ui.h"

namespace sdlfe::settings_list {

struct Row {
  settings::Id id;
  const char* name;   // the row's name
  const char* line;   // the line under it
  const char* brief;  // the same, shorter, where a row has less room
};
// The switches, in the order shown: the launcher's updates, the games' updates, the usage counts.
std::vector<Row> rows();  // the counts switch last, only where the catalog in use names an address to send to

// Each row as a button numbered from `first` (kind "switch", with " set" while on), its line or its brief line under
// the name, ON or OFF at its right end.
std::vector<UiButton> buttons(int first, bool brief = false);

// Row `row` flipped and saved in `data_dir` (settings::save; its lines in `lines`). False: no such row, or not saved.
bool flip(size_t row, const std::string& data_dir, std::vector<std::string>* lines);

}  // namespace sdlfe::settings_list
