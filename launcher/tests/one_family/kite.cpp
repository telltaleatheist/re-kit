// The made-up family's one game, as the launcher meets it: its --status and --setup lines (rekit/status.h). It lives in
// the test's folder, with beside it: "ready" once its game files are in, "vulkan" when it says it needs Vulkan, and what
// it was asked in "asked".
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  const fs::path here = fs::path(argv[0]).parent_path();
  std::string all;
  for (int i = 1; i < argc; ++i) all += (i > 1 ? " " : "") + std::string(argv[i]);
  std::ofstream(here / "asked", std::ios::app) << (all.empty() ? "PLAY" : all) << "\n";
  const bool ready = fs::exists(here / "ready"), vulkan = fs::exists(here / "vulkan");
  if (all.rfind("--status", 0) == 0)
    std::printf("{\"kit\": 1, \"game\": \"kite\", \"version\": \"0.2.0\", \"files\": {\"state\": \"%s\", \"where\": \"/user/kite\"}, "
                "\"first_run\": {\"pending\": []}, \"needs\": [%s], \"setup\": 1}\n", ready ? "ready" : "missing", vulkan ? "\"vulkan\"" : "");
  else if (all.rfind("--setup --describe", 0) == 0)
    std::puts("{\"done\": true, \"ok\": true, \"title\": \"Kite\", \"pick_words\": \"a download\", \"find_sub\": \"A download (.zip)\", "
              "\"find_words\": \"Show us your own copy.\"}");
  else if (all.rfind("--setup --search", 0) == 0)
    std::puts("{\"done\": true, \"ok\": true, \"path\": \"/copy/K.zip\"}");
  else if (all.rfind("--setup --look", 0) == 0)
    std::puts("{\"done\": true, \"ok\": true, \"words\": \"A download of Kite.\", \"into\": \"/user/kite\"}");
  else if (all.rfind("--setup --install", 0) == 0) {
    std::ofstream(here / "ready") << "x";
    std::puts("{\"done\": true, \"ok\": true, \"where\": \"/user/kite\", \"summary\": \"Kite is set up.\"}");
  }
  return 0;
}
