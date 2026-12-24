// The kit's tests. REKIT_TEST=a,b runs only the tests whose names contain any of them; MW3_TEST likewise and MW3_SKIP
// leaves such tests out (mw3-re's tools/test_ledger.py sets those two: it runs only what has not passed on this code).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <algorithm>
#include <filesystem>
#include <string>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include "check.h"
#include "own_home.h"
#include "rekit/family_folder.h"
#include "rekit/family_root.h"

namespace check {
std::vector<Test>& registry() {
  static std::vector<Test> tests;
  return tests;
}
int failures = 0;
bool guarded(const std::function<void()>& fn, std::string* what) {
  try {
    fn();
    return true;
  } catch (const std::exception& e) {
    *what = e.what();
  } catch (...) {
    *what = "an exception that is not a std::exception";
  }
  ++failures;
  return false;
}
}  // namespace check

const char* rekit_test_tmp() {
  static const std::string* dir = new std::string([] {
    namespace fs = std::filesystem;
#if defined(_WIN32)
    const long me = static_cast<long>(_getpid());
#else
    const long me = static_cast<long>(getpid());
#endif
    const fs::path d = fs::path(REKIT_TEST_TMP_ROOT) / "test-tmp" / std::to_string(me);
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d, ec);
    return d.generic_string();
  }());
  static const bool cleanup = (std::atexit([] {
    std::error_code ec;
    std::filesystem::remove_all(*dir, ec);
  }), true);
  (void)cleanup;
  return dir->c_str();
}

namespace {
namespace fs = std::filesystem;

// Every test in a home of its own (2026-11-28: a test made the real %LOCALAPPDATA%\Programs\BattleTech on Windows,
// where HOME moves nothing). Each variable the kit reads for a user's or the machine's folders points inside the
// tests' folder; a test that sets one restores it. The real family folders and record are noted first, and a test that
// made or changed one fails, naming it (own_home.h, shared with the games' tests since BT-119).
std::vector<rekit_test::RealPlace> own_home() {
  std::vector<rekit_test::RealPlace> real = rekit_test::watch();
  rekit_test::point(fs::path(rekit_test_tmp()) / "home", rekit_test::binary_vars());
  return real;
}
}  // namespace

int main(int argc, char** argv) {
  // A stand-in Windows Setup for the update helper's failure path (test_update_sdl.cpp): this program, copied, ends with
  // the code asked for and does nothing else.
  if (const char* code = std::getenv("REKIT_STAND_IN_SETUP_EXIT"); code && *code) return std::atoi(code);
  // No arguments but the stand-in's: a test's name given as one used to run the whole suite.
  if (argc > 1) {
    std::fprintf(stderr, "%s: unknown argument %s; nothing run. REKIT_TEST=name picks the tests\n", argv[0], argv[1]);
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::vector<rekit_test::RealPlace> real = own_home();
  // Silent: no test, and no program a test starts, plays through the speakers (a driver already asked for stays).
#if defined(_WIN32)
  if (!std::getenv("SDL_AUDIO_DRIVER")) _putenv_s("SDL_AUDIO_DRIVER", "dummy");
#else
  setenv("SDL_AUDIO_DRIVER", "dummy", 0);
#endif
  // Copied: a test that starts this program again sets them, and Windows then frees what getenv gave.
  const auto env = [](const char* n) { const char* v = std::getenv(n); return std::string(v ? v : ""); };
  const std::string only = env("REKIT_TEST").empty() ? env("MW3_TEST") : env("REKIT_TEST"), skip = env("MW3_SKIP");
  auto listed = [](const std::string& list, const char* name) {
    for (size_t at = 0; at <= list.size();) {
      const size_t end = std::min(list.find(',', at), list.size());
      const std::string part = list.substr(at, end - at);
      if (!part.empty() && std::strstr(name, part.c_str())) return true;
      at = end + 1;
    }
    return false;
  };
  auto wanted = [&](const char* name) {
    if (!skip.empty() && listed(skip, name)) return false;
    return only.empty() || listed(only, name);
  };
  int ran = 0;
  for (const check::Test& t : check::registry()) {
    if (!wanted(t.name)) continue;
    const int before = check::failures;
    if (std::string what; !check::guarded(t.fn, &what)) std::printf("  FAILED %s threw: %s\n", t.name, what.c_str());
    ++ran;
    for (const std::string& what : rekit_test::changed(real)) {
      std::printf("  FAILED %s touched a real folder: %s\n", t.name, what.c_str());
      ++check::failures;
    }
    std::printf("%s %s\n", check::failures == before ? "ok  " : "FAIL", t.name);
  }
  std::printf("%d tests, %d failed checks\n", ran, check::failures);
  return check::failures ? 1 : 0;
}
