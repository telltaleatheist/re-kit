#pragma once
// The settings' switches (core/setting_rows.h) with the catalog in use.
#include <string>
#include <vector>

#include "core/setting_rows.h"

namespace sdlfe::settings_list {

using Row = core::SettingRow;
std::vector<Row> rows();

// core::flip_setting.
bool flip(size_t row, const std::string& data_dir, std::vector<std::string>* lines);

}  // namespace sdlfe::settings_list
