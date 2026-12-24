#include "frontend/sdl/settings_list.h"

#include "upgrades/update/games.h"

namespace sdlfe::settings_list {

namespace {
// The words as Owen's mock-up has them (BT-100, Q695).
const std::vector<Row> kRows = {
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

std::vector<Row> rows() {
  std::vector<Row> out = kRows;
  const upgrades::update::Catalog& c = upgrades::update::active_catalog();
  if (c.counts.empty() && c.report.empty()) out.pop_back();
  return out;
}

std::vector<UiButton> buttons(int first, bool brief) {
  std::vector<UiButton> out;
  const std::vector<Row> shown = rows();
  for (size_t i = 0; i < shown.size(); ++i) {
    const Row& r = shown[i];
    UiButton b;
    b.i = first + static_cast<int>(i);
    const bool on = settings::on(r.id);
    b.kind = on ? "switch set" : "switch";
    b.label = r.name;
    b.sub = brief ? r.brief : r.line;
    b.right = on ? "ON" : "OFF";
    out.push_back(b);
  }
  return out;
}

bool flip(size_t row, const std::string& data_dir, std::vector<std::string>* lines) {
  if (row >= rows().size()) return false;
  const settings::Id id = kRows[row].id;
  return settings::save(id, settings::on(id) ? 0 : 1, data_dir, lines);
}

}  // namespace sdlfe::settings_list
