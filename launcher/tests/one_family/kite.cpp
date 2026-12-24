// The made-up family's one game, as the launcher meets it: its --status and --setup lines (rekit/status.h). It lives in
// the test's folder, with beside it: "ready" once its game files are in, "vulkan" when it says it needs Vulkan, "slow"
// when its install goes on until it is told to cancel, "one-file" when it takes one file, read
// where it is, and no folder, "left" when its install leaves something out, and what it was asked in "asked".
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
  const fs::path here = fs::path(argv[0]).parent_path();
  std::string all;
  for (int i = 1; i < argc; ++i) all += (i > 1 ? " " : "") + std::string(argv[i]);
  std::ofstream(here / "asked", std::ios::app) << (all.empty() ? "PLAY" : all) << "\n";
  const bool ready = fs::exists(here / "ready"), vulkan = fs::exists(here / "vulkan"), one_file = fs::exists(here / "one-file");
  if (all.rfind("--status", 0) == 0)
    std::printf("{\"kit\": 1, \"game\": \"kite\", \"version\": \"0.2.0\", \"files\": {\"state\": \"%s\", \"where\": \"%s\"}, "
                "\"first_run\": {\"pending\": []}, \"needs\": [%s], \"setup\": 1}\n", ready ? "ready" : "missing",
                one_file ? "/Volumes/Archive/Handheld/Cartridge-dumps/Europe-and-Australia/Checked/Kite-Chronicles-A-Wind-Between-Towers(Europe)(En,Fr,De,Es).kite" : "/user/kite", vulkan ? "\"vulkan\"" : "");
  else if (all.rfind("--setup --describe", 0) == 0 && one_file)
    std::puts("{\"done\": true, \"ok\": true, \"title\": \"Kite\", \"pick_words\": \"your own dump (.kite)\", \"find_sub\": \"Your own dump (.kite)\", "
              "\"find_words\": \"The Kite Chronicles: A Wind Between Towers needs your own copy of the game. Pick your own dump of the cartridge or of "
              "the bought download (.kite, .kit, .kci, .kxt) or an archive holding one of them (.zip, .7z). A plain game file is used where it is and never changed, so keep it there; one inside a download is "
              "unpacked into your user folder.\", \"folders\": false}");
  else if (all.rfind("--setup --describe", 0) == 0)
    std::puts("{\"done\": true, \"ok\": true, \"title\": \"Kite\", \"pick_words\": \"a download\", \"find_sub\": \"A download (.zip)\", "
              "\"find_words\": \"Show us your own copy.\"}");
  else if (all.rfind("--setup --search", 0) == 0)
    std::puts("{\"done\": true, \"ok\": true, \"path\": \"/copy/K.zip\"}");
  else if (all.rfind("--setup --look", 0) == 0)
    std::puts("{\"done\": true, \"ok\": true, \"words\": \"A download of Kite.\", \"into\": \"/user/kite\"}");
  else if (all.rfind("--setup --install", 0) == 0) {
    if (const size_t at = all.find("--folder "); at != std::string::npos && fs::exists(here / "slow")) {  // the kit's marks, then half in
      const fs::path into = all.substr(at + 9);
      std::ofstream(into / "rebuild-games.txt") << "# x\n", std::ofstream(into / "rebuild-game-folder.txt") << "game=kite\n";
      std::ofstream(here / "copying") << "x";
      std::puts("{\"stage\": \"Copying\", \"fraction\": 0.5, \"message\": \"half\"}"), std::fflush(stdout);
      std::string word;
      std::getline(std::cin, word);  // "cancel", or the launcher gone
      std::puts("{\"done\": true, \"ok\": false, \"cancelled\": true, \"summary\": \"Stopped. Nothing was changed.\"}");
      return 0;
    }
    std::ofstream(here / "ready") << "x";
    std::puts(fs::exists(here / "left") ? "{\"done\": true, \"ok\": true, \"where\": \"/user/kite\", \"summary\": \"Kite is set up. Track 3 is an MP3 file.\", "
                                            "\"warnings\": [\"Track 3 is an MP3 file.\"]}"
                                          : "{\"done\": true, \"ok\": true, \"where\": \"/user/kite\", \"summary\": \"Kite is set up.\"}");
  }
  return 0;
}
