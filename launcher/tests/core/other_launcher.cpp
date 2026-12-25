// Another launcher for the locks' tests, in a process of its own: other <data folder> <what> [<more>]. It does what it is
// told, says so in <data folder>/said-<what>, and ends when <data folder>/end-<what> is there; with "die" in that file, by
// the system's own kill, nothing of its own put away.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include "core/locks.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <csignal>
#include <spawn.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;
using sdlfe::core::LockGot;
using sdlfe::core::Locks;

namespace {
void die() {
#if defined(_WIN32)
  TerminateProcess(GetCurrentProcess(), 9);
#else
  ::kill(::getpid(), SIGKILL);
#endif
  for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
}

// A program of ours started as the launcher starts a game: on Windows what can be passed on is.
bool child(const char* self, const std::string& dir) {
#if defined(_WIN32)
  std::string line = "\"" + std::string(self) + "\" \"" + dir + "\" child";
  STARTUPINFOA in{};
  in.cb = sizeof in;
  PROCESS_INFORMATION out{};
  if (!CreateProcessA(self, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &in, &out)) return false;
  CloseHandle(out.hThread), CloseHandle(out.hProcess);
  return true;
#else
  std::string a = self, d = dir, c = "child";
  char* args[] = {a.data(), d.data(), c.data(), nullptr};
  pid_t pid = 0;
  return posix_spawn(&pid, self, nullptr, nullptr, args, environ) == 0;
#endif
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::string dir = argv[1], what = argv[2], more = argc > 3 ? argv[3] : "";
  const auto say = [&](const std::string& s) {
    const fs::path to = fs::path(dir) / ("said-" + what), part = to.string() + ".part";
    std::ofstream(part, std::ios::binary) << s;
    std::error_code ec;
    fs::rename(part, to, ec);
  };
  const auto until_told = [&] {
    std::error_code ec;
    for (int k = 0; k < 6000 && !fs::exists(fs::path(dir) / ("end-" + what), ec); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::string how;
    std::ifstream(fs::path(dir) / ("end-" + what)) >> how;
    if (how == "die") die();
  };
  if (what == "child") return say("runs"), until_told(), 0;
  Locks locks;
  if (!locks.open(dir)) return say("moving"), 1;
  LockGot got;
  if (what == "change") got = locks.change(more, Locks::kInstalled);
  if (what == "play") got = locks.play(more);
  if (what == "download") got = locks.download(more);
  if (what == "settings") {  // it has the settings, and does not let go of them
    locks.save([&] { say("ok"), until_told(); });
    return 0;
  }
  if (what == "adds") {  // a number in a file, read and written again
    say("ok");
    for (int k = 0; k < 200; ++k)
      locks.save([&] {
        int n = 0;
        std::ifstream(fs::path(dir) / "number") >> n;
        std::ofstream(fs::path(dir) / "number") << n + 1;
      });
    return 0;
  }
  if (what == "everything") got = locks.everything();
  if (what.rfind("window", 0) == 0) got.refused = !locks.only_window(0);
  if (what == "starts") got = locks.change(more, Locks::kInstalled), child(argv[0], dir);
  say(got.refused ? "refused" : "ok");
  until_told();
  return 0;
}
