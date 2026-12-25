// How a log line begins (REKIT_LOG, BT-178): with the family's word, never with one family's written out.
#include <filesystem>
#include <fstream>
#include <string>

#include "check.h"

TEST(log_lines_take_the_family_word) {
  EXPECT(std::string(REKIT_LOG) == "test: ");  // the kit's own build: no family
  int files = 0;
  for (const auto& f : std::filesystem::recursive_directory_iterator(LAUNCHER_SOURCE)) {
    const std::string ext = f.path().extension().string();
    if (ext != ".cpp" && ext != ".h" && ext != ".inl" && ext != ".mm" && ext != ".cc") continue;
    ++files;
    std::ifstream in(f.path());
    int n = 0;
    for (std::string line; ++n, std::getline(in, line);) {
      if (const size_t at = line.find_first_not_of(' '); at != std::string::npos && line.compare(at, 2, "//") == 0) continue;
      const bool fixed = line.find("\"mw3: ") != std::string::npos || line.find("\\nmw3: ") != std::string::npos;
      if (fixed) std::printf("  %s:%d: \"mw3: \" where REKIT_LOG belongs\n", f.path().filename().string().c_str(), n);
      EXPECT(!fixed);
    }
  }
  EXPECT(files > 100);
}
