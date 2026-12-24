// The settings and their switches, without a window, a catalog or a family (docs/plan-launcher-core.md, step 3).
#include <filesystem>
#include <fstream>
#include <iterator>

#include "check.h"
#include "core/setting_rows.h"

using namespace sdlfe::core;
namespace st = sdlfe::settings;
namespace fs = std::filesystem;

TEST(launcher_core_setting_rows_flip_and_save) {
  const fs::path base = fs::path(REKIT_TEST_TMP) / "core_settings";
  fs::remove_all(base);
  const std::string dir = (base / "data").string(), moved = (base / "moved").string();
  fs::create_directories(dir), fs::create_directories(moved);
  const auto text_in = [](const std::string& d) {
    std::ifstream f(fs::path(d) / st::kFileName, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  };
  st::reset();
  EXPECT(setting_rows(true).size() == 3 && setting_rows(true)[2].id == st::kSendUpdateCounts);
  EXPECT(setting_rows(false).size() == 2 && setting_rows(false)[1].id == st::kAutoUpdateGames);
  std::vector<std::string> lines;
  EXPECT(!flip_setting(2, false, dir, &lines) && st::on(st::kSendUpdateCounts) && lines.empty());  // no such row: nothing to send to
  std::ofstream(fs::path(dir) / st::kFileName) << "{\"_mine\": [1, 2.50, \"a\\tb\"], \"window_width\": 1000}";
  st::load("", dir);
  EXPECT(flip_setting(2, true, dir, &lines) && !st::on(st::kSendUpdateCounts) && lines.size() == 1);
  const std::string kept = text_in(dir);
  EXPECT(kept.find("\"_mine\": [1, 2.50, \"a\\tb\"]") != std::string::npos && kept.find("\"window_width\": 1000") != std::string::npos);
  // The data folder moved while the launcher is open: the next one goes to the new folder.
  fs::copy_file(fs::path(dir) / st::kFileName, fs::path(moved) / st::kFileName);
  EXPECT(flip_setting(0, true, moved, &lines) && !st::on(st::kAutoUpdateLauncher) && text_in(dir) == kept);
  st::load("", moved);  // the next start
  EXPECT(!st::on(st::kAutoUpdateLauncher) && st::on(st::kAutoUpdateGames) && !st::on(st::kSendUpdateCounts) && st::whole(st::kWindowWidth) == 1000);
  EXPECT(flip_setting(0, true, moved, &lines) && st::on(st::kAutoUpdateLauncher));
  EXPECT(st::shipped_text("kites.invalid").find("kites.invalid") != std::string::npos);
  st::reset();
}
