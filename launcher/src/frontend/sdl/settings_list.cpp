#include "frontend/sdl/settings_list.h"

#include "frontend/sdl/family.h"
#include "upgrades/update/games.h"

namespace sdlfe::settings_list {

namespace {
bool counted() {
  const upgrades::update::Catalog& c = upgrades::update::active_catalog();
  return !c.counts.empty() || !c.report.empty();
}
}  // namespace

std::vector<Row> rows() { return core::setting_rows(counted()); }

bool flip(size_t row, const std::string& data_dir, std::vector<std::string>* lines) { return core::flip_setting(row, counted(), data_dir, lines); }

}  // namespace sdlfe::settings_list

std::string sdlfe::settings::shipped_text() { return shipped_text(sdlfe::family::get().counts_host); }
