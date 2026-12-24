#pragma once
// The settings' switches (core/setting_rows.h) with the catalog in use, drawn as "switch" buttons (launcher_ui.cpp's
// markup, launcher.rcss's .switch) in whichever screen shows them.
#include <string>
#include <vector>

#include "core/setting_rows.h"
#include "frontend/sdl/launcher_ui.h"

namespace sdlfe::settings_list {

using Row = core::SettingRow;
std::vector<Row> rows();

// Each row as a button numbered from `first` (kind "switch", with " set" while on), its line or its brief line under
// the name, ON or OFF at its right end.
std::vector<UiButton> buttons(int first, bool brief = false);

// core::flip_setting.
bool flip(size_t row, const std::string& data_dir, std::vector<std::string>* lines);

}  // namespace sdlfe::settings_list
