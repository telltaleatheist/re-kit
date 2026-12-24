// BT-152: the launcher's settings a player switches on and off, as rows: each a name, the line under it and its state.
// How a row looks is a screen's (settings_list.h).
#pragma once
#include <string>
#include <vector>

#include "frontend/sdl/launcher_settings.h"

namespace sdlfe::core {

struct SettingRow {
  settings::Id id;
  const char* name;   // the row's name
  const char* line;   // the line under it
  const char* brief;  // the same, shorter, where a row has less room
};
// The switches, in the order shown: the launcher's updates, the games' updates and, last, the usage counts: only with
// `counted`, when the catalog in use names an address to send to.
std::vector<SettingRow> setting_rows(bool counted);

// Row `row` of those flipped, in use at once and saved to the player's file in `data_dir` (settings::save; its lines in
// `lines`). False: no such row, or not saved.
bool flip_setting(size_t row, bool counted, const std::string& data_dir, std::vector<std::string>* lines);

}  // namespace sdlfe::core
