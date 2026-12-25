// The banner items the player put away (core/banner_hidden.h).
#include <filesystem>
#include <fstream>
#include <iterator>

#include "check.h"
#include "core/banner_hidden.h"

namespace fs = std::filesystem;
using sdlfe::core::BannerHidden;

TEST(launcher_core_banner_hidden) {
  const std::string one = std::string(REKIT_TEST_TMP) + "/one", two = std::string(REKIT_TEST_TMP) + "/two";
  fs::create_directories(one), fs::create_directories(two);
  const auto text = [&] {
    std::ifstream f(fs::path(one) / BannerHidden::kFile, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
  };
  BannerHidden a, other;
  EXPECT(!a.has(one, "kites") && a.set(one, "kites", false) && !fs::exists(fs::path(one) / BannerHidden::kFile));  // nothing to write
  EXPECT(a.set(one, "kites", true) && a.has(one, "kites") && !a.has(one, "news") && !a.has(one, BannerHidden::kAll));
  // Another launcher on the same folder: what each writes keeps the other's.
  EXPECT(other.set(one, "news", true) && a.set(one, BannerHidden::kAll, true) && text() == "*\nkites\nnews\n");
  EXPECT(a.has(one, "news") && a.set(one, "kites", false) && !a.has(one, "kites") && text() == "*\nnews\n");
  EXPECT(!a.has(two, "news"));  // the data folder is another now
  std::ofstream(fs::path(two) / BannerHidden::kFile, std::ios::binary) << "news\r\n\r\nkites";
  EXPECT(other.has(two, "news") && other.has(two, "kites") && !other.has(two, ""));
  // A folder that can't be written: said, and nothing changed.
  EXPECT(!a.set("", "news", true) && !a.set(one + "/none", "news", true) && !a.has(one + "/none", "news"));
}
