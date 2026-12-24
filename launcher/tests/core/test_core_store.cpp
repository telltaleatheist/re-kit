// A page's own store, without a page (docs/plan-launcher-core.md, step 3; plan-launcher-pages.md, 2.8).
#include <filesystem>
#include <fstream>
#include <iterator>

#include "check.h"
#include "core/store.h"

using sdlfe::core::Store;
using Result = sdlfe::core::Store::Result;
namespace fs = std::filesystem;

namespace {
std::string fresh(const char* name) {
  const fs::path dir = fs::path(REKIT_TEST_TMP) / name;
  fs::remove_all(dir), fs::create_directories(dir);
  return dir.string();
}
std::string text_in(const std::string& dir, const std::string& name = Store::kFile) {
  std::ifstream f(fs::path(dir) / name, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
}  // namespace

TEST(launcher_core_store_keeps_a_pages_values) {
  const std::string dir = fresh("core_store"), moved = fresh("core_store_moved");
  {
    Store store;
    EXPECT(store.all(dir) == "{}" && !fs::exists(fs::path(dir) / Store::kFile));
    EXPECT(store.set(dir, "picked", "\"kite\"") == Result::kDone);
    EXPECT(store.set(dir, "zoom", " 1.50 ") == Result::kDone);
    EXPECT(store.set(dir, "open", "{\"news\": [true, null, -2e3], \"said\": \"a \\\"b\\\"\\n\\u00e9\"}") == Result::kDone);
    EXPECT(store.set(dir, "picked", "\"glider\"") == Result::kDone);  // in its place
    EXPECT(store.set(dir, "zoom", "null") == Result::kDone && store.set(dir, "never", "null") == Result::kDone);
    EXPECT(store.set("", "picked", "1") == Result::kNotSaved);
    for (const char* bad : {"", "kite", "1-2", "01", "1.", "[1", "\"a\" 2", "{\"a\": 1e}"}) EXPECT(store.set(dir, "picked", bad) == Result::kNotJson);
  }
  const std::string want = "{\"picked\": \"glider\", \"open\": {\"news\": [true, null, -2e3], \"said\": \"a \\\"b\\\"\\n\xc3\xa9\"}}";
  Store store;  // the next start
  EXPECT(store.all(dir) == want && text_in(dir) == want);
  // The data folder moved while the launcher is open: every value goes on in the new one.
  EXPECT(store.set(moved, "zoom", "2") == Result::kDone && text_in(dir) == want);
  EXPECT(Store().all(moved) == want.substr(0, want.size() - 1) + ", \"zoom\": 2}");
}

TEST(launcher_core_store_is_full_at_64_kb) {
  const std::string dir = fresh("core_store_full");
  Store store;
  const std::string around = "{\"a\": \"\"}";
  EXPECT(store.set(dir, "a", "\"" + std::string(Store::kLongest - around.size() + 1, 'x') + "\"") == Result::kFull);
  EXPECT(store.all(dir) == "{}" && !fs::exists(fs::path(dir) / Store::kFile));
  EXPECT(store.set(dir, "a", "\"" + std::string(Store::kLongest - around.size(), 'x') + "\"") == Result::kDone);
  EXPECT(store.set(dir, "b", "1") == Result::kFull && Store().all(dir).size() == Store::kLongest);  // and the next start reads it
  EXPECT(store.set(dir, "a", "null") == Result::kDone && store.all(dir) == "{}" && text_in(dir) == "{}");
  // A value nested deeper than the next start could read is refused, not kept and lost.
  Store deep;
  int depth = 0;
  while (depth < 100 && deep.set(dir, "deep", std::string(depth + 1, '[') + std::string(depth + 1, ']')) == Result::kDone) ++depth;
  EXPECT(depth > 10 && depth < 100 && Store().all(dir) == deep.all(dir) && deep.all(dir).size() > 20);
}

TEST(launcher_core_store_sets_a_broken_file_aside) {
  for (const char* bad : {"{\"picked\": ", "[1, 2]", "", "{\"zoom\": 1-2}"}) {
    const std::string dir = fresh("core_store_broken"), aside = std::string(Store::kFile) + ".bad";
    std::ofstream(fs::path(dir) / Store::kFile, std::ios::binary) << bad;
    Store store;
    EXPECT(store.all(dir) == "{}" && text_in(dir) == bad);  // looking changes nothing
    EXPECT(store.set(dir, "picked", "\"kite\"") == Result::kDone);
    EXPECT(text_in(dir) == "{\"picked\": \"kite\"}" && fs::exists(fs::path(dir) / aside) && text_in(dir, aside) == bad);
  }
}
