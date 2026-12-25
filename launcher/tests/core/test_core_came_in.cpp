// What was updated by itself since the player last looked (core/came_in.h).
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.h"
#include "core/came_in.h"

using sdlfe::core::CameIn;
namespace fs = std::filesystem;

namespace {
std::string text(const std::string& dir) {
  std::ifstream f(fs::path(dir) / CameIn::kFile, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
}  // namespace

TEST(launcher_core_came_in_is_said_until_it_was_seen) {
  const std::string dir = (fs::path(REKIT_TEST_TMP) / "core_came_in").string();
  fs::remove_all(dir), fs::create_directories(dir);
  CameIn a;
  EXPECT(a.all(dir).empty());
  a.write(dir);
  EXPECT(!fs::exists(fs::path(dir) / CameIn::kFile));
  a.add(dir, "kite", "1.0", "1.1"), a.add(dir, "", "2.7.0", "3.0.0"), a.write(dir);
  a.add(dir, "kite", "1.1", "1.2"), a.write(dir);  // not seen between: from the first
  EXPECT(text(dir) == "\t2.7.0\t3.0.0\nkite\t1.0\t1.2\n");

  CameIn b;  // the next start
  EXPECT(b.all(dir).size() == 2 && b.all(dir).at("kite").from == "1.0");
  a.add(dir, "moth", "0.1", "0.2"), a.write(dir);  // another launcher's, meanwhile
  EXPECT(b.see(dir, "kite") && !b.see(dir, "kite") && !b.see(dir, "lark"));
  b.write(dir);
  EXPECT(text(dir) == "\t2.7.0\t3.0.0\nmoth\t0.1\t0.2\n" && b.all(dir).count("kite") == 1);  // said until this one closes
  b.drop(dir, "kite");
  EXPECT(b.all(dir).count("kite") == 0);

  CameIn c;  // one that came in again since it was seen isn't taken out with it
  c.see(dir, "moth");
  a.add(dir, "moth", "0.2", "0.3"), a.write(dir), c.write(dir);
  EXPECT(text(dir) == "\t2.7.0\t3.0.0\nmoth\t0.1\t0.3\n");
  std::ofstream(fs::path(dir) / CameIn::kFile, std::ios::binary) << "kite\t1\nmoth\t1\t2 <b>\n\n\t\t\nlark\t\t1.0\r\n";
  CameIn d;  // damaged: what reads
  EXPECT(d.all(dir).size() == 1 && d.all(dir).at("lark").to == "1.0");
}
