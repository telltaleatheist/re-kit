// The web-page window's tests (docs/launcher-window.md). REKIT_TEST=a,b runs only the tests whose names contain any of
// them (MW3_TEST too, the test ledger's name). Each runs in a process of its own: Chromium starts once in a program's life.
// Everything is hidden and silent, without the graphics card, and written under the build folder.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <thread>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include "window/cef/trap_mac.h"
#endif

#include "check.h"
#include "window_support.h"

using namespace window_test;

namespace check {
std::vector<Test>& registry() {
  static std::vector<Test> tests;
  return tests;
}
int failures = 0;
}  // namespace check

const char* rekit_test_tmp() {
  static const std::string dir = [] {
    const auto d = std::filesystem::path(REKIT_TEST_TMP_ROOT) / "test-tmp" / ("window-" + std::to_string(getpid()));
    std::filesystem::create_directories(d);
    return d.generic_string();
  }();
  return dir.c_str();
}

int main(int argc, char** argv) {
  int code = 0;
  if (stand_in(argc, argv, &code)) return code;
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  set_env("SDL_AUDIO_DRIVER", "dummy");
  if (const char* one = std::getenv("REKIT_WINDOW_TEST_ONE")) {
#if defined(__APPLE__)
    exit_on_trap("a test");
#endif
    const std::filesystem::path home = std::filesystem::path(rekit_test_tmp()) / "home";
    std::filesystem::create_directories(home / "tmp");
    for (const char* v : {"HOME", "USERPROFILE", "APPDATA", "LOCALAPPDATA", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_DATA_HOME", "CFFIXED_USER_HOME"}) set_env(v, home.string());
    for (const char* v : {"TMPDIR", "TEMP", "TMP"}) set_env(v, (home / "tmp").string());
    std::thread([] {  // whatever hangs, it ends
      std::this_thread::sleep_for(std::chrono::seconds(90));
      std::printf("  FAILED: still not done after 90 s\n");
      std::_Exit(101);
    }).detach();
    for (const check::Test& t : check::registry()) {
      if (std::strcmp(t.name, one)) continue;
      try { t.fn(); } catch (const std::exception& e) { std::printf("  FAILED %s threw: %s\n", one, e.what()), ++check::failures; }
    }
    std::error_code ec;
    std::filesystem::remove_all(rekit_test_tmp(), ec);
    std::fflush(stdout);
    return std::min(check::failures, 100);
  }
  const char* only = std::getenv("REKIT_TEST");
  if (!only || !*only) only = std::getenv("MW3_TEST");
  const std::string list = only ? only : "";
  int ran = 0, failed = 0;
  for (const check::Test& t : check::registry()) {
    bool wanted = list.empty();
    for (size_t at = 0; at < list.size();) {
      const size_t end = std::min(list.find(',', at), list.size());
      const std::string part = list.substr(at, end - at);
      wanted = wanted || (!part.empty() && std::strstr(t.name, part.c_str()));
      at = end + 1;
    }
    if (!wanted) continue;
    set_env("REKIT_WINDOW_TEST_ONE", t.name);
    const int bad = run_program(self());
    if (bad > 100 || bad < 0) std::printf("  FAILED %s: its process ended with %d\n", t.name, bad);
    std::printf("%s %s\n", bad ? "FAIL" : "ok  ", t.name);
    ++ran, failed += bad != 0;
  }
  std::printf("%d tests, %d failed\n", ran, failed);
  return failed ? 1 : 0;
}
