// The notes the launcher keeps, without a window or a family (docs/plan-launcher-core.md, step 3).
#include <filesystem>
#include <fstream>
#include <iterator>

#include "check.h"
#include "core/notes.h"

using sdlfe::core::Notes;
namespace fs = std::filesystem;

namespace {
std::string fresh(const char* name) {
  const fs::path dir = fs::path(REKIT_TEST_TMP) / name;
  fs::remove_all(dir), fs::create_directories(dir);
  return dir.string();
}
std::string text_in(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
// "1.2.0:text 1.1.0:text"
std::string said(const Notes::List& notes) {
  std::string out;
  for (const auto& n : notes) out += (out.empty() ? "" : " ") + n.tag + ":" + n.text;
  return out;
}
}  // namespace

TEST(launcher_core_notes_are_kept_for_the_next_start) {
  const std::string dir = fresh("core_notes");
  const fs::path file = fs::path(dir) / "whats-new" / "kite.json";
  {
    Notes notes;
    EXPECT(notes.of(dir, "kite").empty() && !fs::exists(fs::path(dir) / "whats-new"));  // looking makes nothing
    notes.keep(dir, "kite", {}, false);
    EXPECT(!fs::exists(file));
    notes.keep(dir, "kite", {{"v1.1.0", "b \"quoted\"\nline"}, {"v1.0.0", "a"}}, false);
    EXPECT(fs::exists(file) && !fs::exists(file.string() + ".part"));
  }
  Notes notes;  // the next start, offline
  EXPECT(said(notes.of(dir, "kite")) == "v1.1.0:b \"quoted\"\nline v1.0.0:a" && notes.of(dir, "glider").empty());
  notes.keep(dir, "kite", {{"v1.2.0", "c"}}, true);  // the catalog's newest: put into those known
  EXPECT(said(notes.of(dir, "kite")) == "v1.2.0:c v1.1.0:b \"quoted\"\nline v1.0.0:a");
  notes.keep(dir, "kite", {{"v1.2.0", "c"}}, false);  // a whole list in their place
  EXPECT(said(notes.of(dir, "kite")) == "v1.2.0:c");
  std::ofstream(file) << "mine";  // the same notes again: not written again
  notes.keep(dir, "kite", {{"v1.2.0", "c"}}, false);
  EXPECT(text_in(file) == "mine");
  EXPECT(Notes().of(dir, "kite").empty());  // a cache that does not read is none
  Notes unread;
  unread.keep(dir, "kite", {{"v1.3.0", "d"}}, true);
  EXPECT(said(Notes().of(dir, "kite")) == "v1.3.0:d");
}

TEST(launcher_core_notes_merge_with_a_cache_not_read_yet) {
  const std::string dir = fresh("core_notes_merge");
  Notes().keep(dir, "kite", {{"v1.0.0", "a"}}, false);
  Notes notes;
  notes.keep(dir, "kite", {{"v1.1.0", "b"}}, true);
  EXPECT(said(notes.of(dir, "kite")) == "v1.1.0:b v1.0.0:a");
}

TEST(launcher_core_notes_seen_follow_a_moved_folder) {
  const std::string dir = fresh("core_seen"), moved = fresh("core_seen_moved");
  const auto file = [](const std::string& d) { return fs::path(d) / "whats-new" / "seen.txt"; };
  {
    Notes notes;
    EXPECT(notes.seen(dir, "kite").empty());
    notes.mark_seen(dir, "kite", "");  // not installed: nothing to mark
    EXPECT(!fs::exists(file(dir)));
    notes.mark_seen(dir, "kite", "v1.0.0"), notes.mark_seen(dir, "glider", "v0.3.0");
  }
  EXPECT(text_in(file(dir)).find("kite\tv1.0.0") != std::string::npos);
  Notes notes;
  EXPECT(notes.seen(dir, "kite") == "v1.0.0" && notes.seen(dir, "glider") == "v0.3.0");
  // The data folder moved while the launcher is open: both go on in the new one, the old one left as it was.
  const std::string before = text_in(file(dir));
  notes.mark_seen(moved, "kite", "v1.1.0");
  notes.keep(moved, "kite", {{"v1.1.0", "b"}}, false);
  EXPECT(text_in(file(dir)) == before && !fs::exists(fs::path(dir) / "whats-new" / "kite.json"));
  Notes next;
  EXPECT(next.seen(moved, "kite") == "v1.1.0" && next.seen(moved, "glider") == "v0.3.0" && said(next.of(moved, "kite")) == "v1.1.0:b");
}
