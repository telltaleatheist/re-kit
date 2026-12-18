// own_home.h (BT-119): a test's own user folders, and the watch on the real ones.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"
#include "own_home.h"
#include "rekit/family_folder.h"
#include "rekit/family_root.h"

const char* rekit_test_tmp();

namespace {
namespace fs = std::filesystem;
std::string env_or(const char* n) {
  const char* s = std::getenv(n);
  return s ? s : "<unset>";
}
}  // namespace

TEST(own_home_user_folders_inside_the_test_and_put_back) {
  const fs::path home = fs::path(rekit_test_tmp()) / "own_home_put_back";
  std::vector<std::string> before;
  for (const rekit_test::Var& v : rekit_test::user_vars()) before.push_back(env_or(v.name));
  {
    rekit_test::UserFolders u(home);
    std::printf("  user folders: ok %d (%s); data %s\n", u.ok(), u.why().c_str(), rekit::user_data_base().c_str());
    EXPECT(u.ok());
    EXPECT(rekit_test::inside(rekit::user_data_base(), home) && rekit_test::inside(rekit::family_settings_root(), home) &&
           rekit_test::inside(rekit::default_family_root(false), home));
    for (const rekit_test::Var& v : rekit_test::user_vars()) EXPECT(fs::path(env_or(v.name)) == (*v.under ? home / v.under : home));
    EXPECT(u.env().size() == rekit_test::user_vars().size());
  }
  size_t k = 0;
  for (const rekit_test::Var& v : rekit_test::user_vars()) EXPECT(env_or(v.name) == before[k++]);
}

TEST(own_home_refuses_when_a_folder_is_not_the_tests) {
  const fs::path home = fs::path(rekit_test_tmp()) / "own_home_refuses", elsewhere = fs::path(rekit_test_tmp()) / "elsewhere";
  rekit_test::UserFolders u(home);
  EXPECT(u.ok() && rekit_test::outside(home).empty());
  // The system's user-data variable pointed outside the test's folder: refused, saying which.
#if defined(_WIN32)
  const char* var = "APPDATA";
#else
  const char* var = "HOME";
#endif
  rekit_test::put_env(var, elsewhere.string());
  const std::string why = rekit_test::outside(home);
  std::printf("  %s elsewhere: %s\n", var, why.c_str());
  EXPECT(why.find("is not inside " + home.string()) != std::string::npos);
  EXPECT(!rekit_test::inside(home.string(), home) && !rekit_test::inside("", home) &&
         !rekit_test::inside((home.string() + "-next"), home) && rekit_test::inside((home / "a").string(), home));
}

TEST(own_home_watch_sees_a_file_changed_inside_a_folder) {
  const fs::path d = fs::path(rekit_test_tmp()) / "own_home_watch" / "MechWarrior 3";
  std::error_code ec;
  fs::create_directories(d / "pilots", ec);
  std::ofstream(d / "settings.reg") << "the player's";
  std::ofstream(d / "pilots" / "Kai.mw3") << "a pilot";
  const rekit_test::RealPlace was = rekit_test::look(d, true);
  EXPECT(rekit_test::touched(was).empty());
  std::ofstream(d / "settings.reg") << "a test's stand-in, longer";  // the folder's own time stays: only its files say
  std::ofstream(d / "pilots" / "Jose.mw3") << "a stand-in";
  fs::remove(d / "pilots" / "Kai.mw3", ec);
  std::string all;
  for (const std::string& t : rekit_test::touched(was)) all += t + "\n";
  std::printf("%s", all.c_str());
  EXPECT(all.find("settings.reg was changed") != std::string::npos);
  EXPECT(all.find("Jose.mw3 was made") != std::string::npos);
  EXPECT(all.find("Kai.mw3 was removed") != std::string::npos);
  // A shallow look sees none of it.
  const rekit_test::RealPlace top = rekit_test::look(d);
  std::ofstream(d / "settings.reg") << "again, a different length";
  EXPECT(rekit_test::touched(top).empty());
}
