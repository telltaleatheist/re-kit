#include "core/setting_rows.h"

namespace sdlfe::core {

namespace {
// The words as the mock-up has them (BT-100).
const std::vector<SettingRow> kRows = {
    {settings::kAutoUpdateLauncher, "Update the launcher automatically",
     "New versions download in the background and install the next time you open the launcher.",
     "Installs new versions the next time you open it."},
    {settings::kAutoUpdateGames, "Update games automatically",
     "Game updates download in the background and install when the game isn't running.",
     "Installs game updates when the game isn't running."},
    {settings::kSendUpdateCounts, "Send anonymous usage counts",
     "Tells the site which versions are in use and how many people played. No ID, nothing about you.",
     "Versions and how many played. Nothing about you."},
};
}  // namespace

std::vector<SettingRow> setting_rows(bool counted) {
  std::vector<SettingRow> out = kRows;
  if (!counted) out.pop_back();
  return out;
}

bool flip_setting(size_t row, bool counted, const std::string& data_dir, std::vector<std::string>* lines) {
  if (row >= setting_rows(counted).size()) return false;
  const settings::Id id = kRows[row].id;
  return settings::save(id, settings::on(id) ? 0 : 1, data_dir, lines);
}

}  // namespace sdlfe::core
