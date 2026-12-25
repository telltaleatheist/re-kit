// A game as the launcher meets it, whichever a test wants: what it answers is in a file beside it named for what it is
// asked ("status", "describe", "search", "look", "install", "copies", "add", "first-run", "controls"), and what it was
// asked goes into "asked". While "hold-<that>" is there it waits first; told to cancel, it says it stopped. Started to
// A file "start" beside it (Windows): the program and its arguments there, a line each after NAME=VALUE ones, are started
// in its place. Started to
// play or to be configured, it runs until "stop" is there, or a while.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#endif

#ifndef STAMP
#define STAMP ""
#endif
extern const char kStamp[];
const char kStamp[] = STAMP;

int main(int argc, char** argv) {
  namespace fs = std::filesystem;
#if defined(_WIN32)
  if (std::ifstream start(fs::path(argv[0]).parent_path() / "start"); start) {
    std::vector<std::string> lines;
    for (std::string l; std::getline(start, l);)
      if (lines.empty() && l.find('=') != std::string::npos) _putenv(l.c_str());
      else lines.push_back(l);
    std::vector<const char*> args;
    for (const std::string& l : lines) args.push_back(l.c_str());
    args.push_back(nullptr);
    return _spawnv(_P_DETACH, args[0], args.data()) == -1;
  }
#endif
  const fs::path here = fs::path(argv[0]).parent_path();
  std::string all, verb;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    all += (i > 1 ? " " : "") + a;
    if (verb.empty() && a != "--setup" && a.rfind("--", 0) == 0) verb = a.substr(2);
  }
  std::ofstream(here / "asked", std::ios::app) << (all.empty() ? "PLAY" : all) << "\n";
  std::error_code ec;
  const auto wait_while = [&](const auto& more) {
    for (int i = 0; i < 1500 && more(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  };
  if (!verb.empty() && verb != "configure" && !fs::exists(here / verb, ec)) return 2;  // it doesn't serve that
  if (verb.empty() || verb == "configure") {
    if (argc < 1) std::puts(kStamp);  // kept in the program
    wait_while([&] { return !fs::exists(here / "stop", ec); });
    return 0;
  }
  if (fs::exists(here / ("hold-" + verb), ec)) {
    if (all.rfind("--setup", 0) == 0)
      std::thread([] {
        std::string word;
        while (std::getline(std::cin, word))
          if (word.rfind("cancel", 0) == 0) break;
        std::puts("{\"done\": true, \"ok\": false, \"cancelled\": true, \"summary\": \"Stopped. Nothing was changed.\"}");
        std::fflush(stdout), std::_Exit(0);
      }).detach();
    wait_while([&] { return fs::exists(here / ("hold-" + verb), ec); });
  }
  std::ifstream in(here / verb, std::ios::binary);
  std::cout << std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()) << std::endl;
  std::_Exit(0);
}
