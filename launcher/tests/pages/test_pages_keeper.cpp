// The keeper of the launcher's pages: which are shown, and what becomes of a package that doesn't come up
// (docs/plan-launcher-pages.md, 3.3 to 3.5).
#include <filesystem>

#include "check.h"
#include "pages/keeper.h"
#include "pages_support.h"
#include "rekit/files.h"

using namespace pages_support;
using rekit::pages::Keeper;

TEST(launcher_pages_keeper_shows_the_newest_from_the_next_start) {
  Place p("pages_newest");
  EXPECT(start(p) == "own13" && !fs::exists(p.setup.dir));  // nothing kept, nothing made
  Keeper open(p.setup);
  EXPECT(said(open.order()) == "own13");
  open.up(0);
  const std::string z = zip(page_json(14, "3.0.0"));
  const auto e = entry(14, "3.0.0", z);
  EXPECT(open.state().number == 13 && open.state().waiting == 0 && open.said() == "pages 13");
  EXPECT(open.wanted({e}) && open.wanted({e})->number == 14);
  EXPECT(open.take(e, z).empty() && !open.wanted({e}));
  EXPECT(open.state().number == 13 && open.state().waiting == 14 && open.said() == "pages 13; 14 waiting");
  EXPECT(said(open.order()) == "own13");  // a window opened again: the same pages
  {
    Keeper next(p.setup);
    const auto order = next.order();
    EXPECT(said(order) == "14 own13" && fs::path(order[0].at) == fs::path(p.file(14)) && order[0].sha256 == e.sha256 && order[1].at == p.setup.own);
    EXPECT(next.state().number == 0 && !next.wanted({e}));
    next.up(0);
    EXPECT(next.state().number == 14 && next.state().waiting == 0 && next.said() == "pages 14");
  }
  EXPECT(p.put(15).empty() && start(p) == "15 14 own13" && p.put(16).empty() && start(p) == "16 15 14 own13");
  EXPECT(start(p) == "16 15 own13" && p.files() == "15 16");       // at most: the best, the last that came up, the one before it
  EXPECT(p.put(17).empty() && p.put(18).empty() && p.files() == "15 16 18");  // 17 never came up, and 18 is better
}

TEST(launcher_pages_keeper_takes_no_older_one_and_none_for_another_launcher) {
  Place p("pages_older");
  const auto get = [&](std::vector<std::pair<int, std::string>> list) {
    std::vector<rekit::LauncherPages> entries;
    for (const auto& [n, l] : list) entries.push_back(entry(n, l, "x"));
    const auto w = Keeper(p.setup).wanted(entries);
    return w ? w->number : 0;
  };
  EXPECT(get({}) == 0 && get({{13, "3.0.0"}, {12, "3.0.0"}}) == 0 && get({{14, "3.0.0"}}) == 14);
  EXPECT(get({{15, "3.1.0"}, {14, "3.0.0"}}) == 14 && get({{14, "3.0.0"}, {16, "3.0"}, {15, "3.0.0"}}) == 16);
  EXPECT(p.put(15).empty() && get({{14, "3.0.0"}}) == 0 && !p.put(13).empty() && !p.put(16, "3.1.0").empty());

  // The launcher's update. Its own pages name 3.1.0: 16 names 3.0.0, so it isn't for this one though its number is higher.
  p.app("3.1.0", 14, "3.1.0");
  EXPECT(start(p) == "own14" && p.files().empty());
  EXPECT(get({{16, "3.0.0"}}) == 0 && !p.put(16).empty() && get({{16, "3.0.0"}, {15, "3.1.0"}}) == 15);
  EXPECT(p.put(15, "3.1.0").empty() && start(p) == "15 own14");
  // An update whose own pages still name the older launcher keeps a newer package.
  p.app("3.1.1", 14, "3.1.0");
  EXPECT(start(p) == "15 own14");
  p.app("3.1.2", 15, "3.1.0");  // the very same number: the app's own
  EXPECT(start(p) == "own15");
}

TEST(launcher_pages_keeper_believes_only_what_is_signed_and_whole) {
  Place p("pages_signed");
  const std::string z = zip(page_json(14, "3.0.0"));
  const auto e = entry(14, "3.0.0", z);
  Keeper k(p.setup);
  EXPECT(!k.take(e, z + "x").empty() && !k.take(e, "").empty());
  auto wrong = e;
  wrong.sha256 = std::string(64, '0');
  EXPECT(!k.take(wrong, z).empty());
  EXPECT(k.take(entry(14, "3.0.0", z, 2), z) == "its signature is not good" && p.files().empty() && k.wanted({e}));
  // The entry says one thing, the package another, or a package that isn't one: given up on, as it won't get better.
  const auto bad = [&](int n, const std::string& bytes, const char* words) {
    const auto b = entry(n, "3.0.0", bytes);
    const std::string why = k.take(b, bytes);
    if (why.find(words) == std::string::npos) return std::printf("  \"%s\"\n", why.c_str()), false;
    return !k.wanted({b}) && k.state().passed.back().number == n;
  };
  EXPECT(bad(15, zip(page_json(16, "3.0.0")), "not what the list says") && bad(16, zip(page_json(16, "2.9.0")), "not what the list says"));
  EXPECT(bad(17, zip(page_json(17, "3.0.0", "kites")), "not what the list says") && bad(18, zip(page_json(18, "3.0.0", "zephyr", 2)), "interface 2"));
  EXPECT(bad(19, zip(page_json(19, "3.0.0"), {{"a.exe", ""}}), "a type"));
  EXPECT(p.files().empty() && k.said().find("passed over 19: not a good package: a type") != std::string::npos);

  EXPECT(k.take(e, z).empty() && start(p) == "14 own13");
  p.setup.keys = {test_keys::public_key(2)};  // the key since revoked
  EXPECT(start(p) == "own13" && p.files().empty());
  p.setup.keys = {test_keys::public_key(2), test_keys::public_key(1)};
  // Changed, cut short, without its signature, under another's number: thrown away, and fetched again.
  for (int i = 0; i < 4; ++i) {
    EXPECT(p.put(14).empty() && p.files() == "14");
    if (i == 0) write(p.file(14), read(p.file(14)) + " ");
    if (i == 1) write(p.file(14), z.substr(0, 40));
    if (i == 2) fs::remove(p.file(14, ".zip.sig"));
    if (i == 3) fs::rename(p.file(14), p.file(20)), fs::rename(p.file(14, ".zip.sig"), p.file(20, ".zip.sig"));
    Keeper next(p.setup);
    EXPECT(said(next.order()) == "own13" && p.files().empty() && next.wanted({e}));
  }
}

TEST(launcher_pages_keeper_gives_up_on_pages_that_do_not_come_up) {
  Place p("pages_give_up");
  EXPECT(p.put(14).empty() && start(p) == "14 own13" && p.put(15).empty());
  const auto e15 = entry(15, "3.0.0", zip(page_json(15, "3.0.0")));
  {
    Keeper k(p.setup);
    EXPECT(said(k.order()) == "15 14 own13" && read(p.setup.dir + "/trying/note") == "15 3.0.0\n");
    k.passed(0, "error", "a script's error: x is not a function\nat main.js:3");
    EXPECT(read(p.setup.dir + "/trying/note") == "14 3.0.0\n");
    k.up(1);
    EXPECT(!fs::exists(p.setup.dir + "/trying/note") && !k.wanted({e15}));
    EXPECT(k.said() == "pages 14; passed over 15: a script's error: x is not a function at main.js:3");
    EXPECT(said(k.order()) == "14 own13");  // a window opened again
    k.up(0);
  }
  EXPECT(start(p) == "14 own13" && p.files() == "14");
  // Late: once more at the next start, then no more.
  EXPECT(p.put(16).empty());
  for (const char* want : {"16 14 own13", "16 14 own13", "14 own13"}) {
    Keeper k(p.setup);
    const auto order = k.order();
    EXPECT(said(order) == want);
    if (order[0].number == 16) k.passed(0, "late", "not up after 20 seconds");
    k.up(order[0].number == 16 ? 1 : 0);
    EXPECT(k.state().number == 14);
  }
  // Late once, then up: forgotten.
  EXPECT(p.put(17).empty());
  { Keeper k(p.setup); k.order(), k.passed(0, "late", ""), k.up(1); }
  EXPECT(start(p) == "17 14 own13");
  { Keeper k(p.setup); k.order(), k.passed(0, "late", ""), k.up(1); }
  EXPECT(start(p) == "17 14 own13" && Keeper(p.setup).state().passed.empty());

  // Up, and later its process ended again and again: the one before it.
  {
    Keeper k(p.setup);
    EXPECT(said(k.order()) == "17 14 own13");
    k.up(0), k.passed(0, "ended", "its process ended"), k.up(1);
    EXPECT(k.state().number == 14);
  }
  EXPECT(start(p) == "14 own13");
  // All of them, the app's own too: those are never given up on.
  { Keeper k(p.setup); k.order(), k.passed(0, "error", "e"), k.passed(1, "error", "e"); EXPECT(said(k.order()) == "own13"); }
  EXPECT(start(p) == "own13" && p.files().empty() && !p.put(17).empty());
  // The launcher's update tries them itself.
  p.app("3.0.1", 13, "3.0.0");
  EXPECT(p.put(17).empty() && start(p) == "17 own13");
}

TEST(launcher_pages_keeper_notices_a_launcher_that_ended_while_opening) {
  Place p("pages_trying");
  EXPECT(p.put(14).empty() && start(p) == "14 own13" && p.put(15).empty());
  const std::string note = p.setup.dir + "/trying/note";
  const auto ends = [&] { write(note, "15 3.0.0\n"); };  // as a launcher that was ended leaves it
  { Keeper k(p.setup); k.order(); }  // one that ended in order meanwhile isn't
  EXPECT(!fs::exists(note));
  ends();
  { Keeper k(p.setup); EXPECT(said(k.order()) == "15 14 own13"); }
  ends();
  { Keeper k(p.setup); EXPECT(said(k.order()) == "14 own13" && k.state().passed.size() == 1); k.up(0); }
  for (const char* odd : {"", "\n", "15", "x y", "99999999999999999999 3.0.0\n", "15 9.0.0\n"}) {
    write(note, odd);
    EXPECT(start(p) == "14 own13");
  }

  // Two at once: the note of the one that is open is no sign of an end, and the second takes only what has come up before.
  EXPECT(p.put(16).empty());
  Keeper one(p.setup);
  EXPECT(said(one.order()) == "16 14 own13");
  {
    Keeper two(p.setup);
    EXPECT(said(two.order()) == "14 own13" && read(note) == "16 3.0.0\n");
    two.up(0);
    EXPECT(read(note) == "16 3.0.0\n");
  }
  one.up(0);
  EXPECT(start(p) == "16 14 own13");
}

TEST(launcher_pages_keeper_in_a_folder_that_is_full_or_not_its_own) {
  Place p("pages_folder");
  EXPECT(p.put(14).empty() && start(p) == "14 own13");
  const std::string z = zip(page_json(15, "3.0.0"));
  const auto e = entry(15, "3.0.0", z);
  const uint64_t spare = std::exchange(rekit::space_spare(), uint64_t{1} << 62);
  EXPECT(Keeper(p.setup).take(e, z) == "no room on the disk" && p.files() == "14");
  rekit::space_spare() = spare;
  { Keeper k(p.setup); k.order(), k.up(0); EXPECT(k.wanted({e})); }

  write(p.setup.dir + "/pages.json", "{\"passed\": [{");  // damaged: all count as untried
  EXPECT(start(p) == "14 own13");
  write(p.setup.dir + "/pages.json", "{\"launcher\": \"3.0.0\", \"good\": \"x\", \"late\": 7, \"passed\": [7, {\"number\": -1}, {}]}");
  EXPECT(start(p) == "14 own13");

  // The note can't be written: the app's own.
  fs::remove_all(p.setup.dir + "/trying");
  write(p.setup.dir + "/trying", "a file");
  EXPECT(start(p) == "own13" && p.files() == "14");
  fs::remove(p.setup.dir + "/trying");
  EXPECT(start(p) == "14 own13");
  // No folder at all, and none can be made.
  Place q("pages_nowhere");
  write((q.root / "data" / "pages").string(), "a file");
  EXPECT(start(q) == "own13" && !q.put(14).empty());
  // The folder held by another launcher that is fetching.
  bool busy = false;
  auto other = rekit::FolderLock::take(p.setup.dir, &busy);
  EXPECT(other && Keeper(p.setup).take(e, z) == "another launcher is at it");
  EXPECT(start(p) == "14 own13");
  other.reset();

  // The data folder moved while it is open.
  Keeper k(p.setup);
  k.order(), k.up(0);
  const fs::path there = p.root / "moved" / "pages";
  fs::create_directories(there.parent_path()), fs::rename(p.setup.dir, there);
  k.move_to(there.string());
  EXPECT(k.take(e, z).empty() && said(k.order()) == "14 own13" && k.order()[0].at.rfind(there.string(), 0) == 0);
  p.setup.dir = there.string();
  EXPECT(!fs::exists(p.root / "data" / "pages") && p.files() == "14 15");
}

// A development build in the player's data folder: new enough for every package, and nothing of the player's is changed.
TEST(launcher_pages_keeper_of_a_development_build) {
  Place p("development");
  EXPECT(p.put(14).empty() && start(p) == "14 own13" && p.put(15).empty());
  {
    Keeper k(p.setup);
    k.order(), k.passed(0, "error", "x");
  }
  const std::string players = p.setup.dir, state = read(players + "/pages.json"), files = p.files();
  EXPECT(state.find("\"number\": 15") != std::string::npos);  // 15 is passed over
  for (const char* version : {"", "2.7.0-dev", "3.0.0-dev-g1a2b3c4-dirty"}) {
    p.app(version, 13, "3.0.0");
    EXPECT(start(p) == "own13" && p.put(16, "9.0.0").empty() && p.put(17, "9.0.0").empty());
    {
      Keeper k(p.setup);
      EXPECT(said(k.order()) == "17 own13");
      k.passed(0, "error", "a script's error at a.js:1: x"), k.up(1);
      EXPECT(k.said() == "pages 13; passed over 17: a script's error at a.js:1: x");
    }
    EXPECT(fs::exists(players + "-development/pages.json") && read(players + "/pages.json") == state && p.files() == files);
    fs::remove_all(players + "-development");
  }
  p.app("3.0.0", 13, "3.0.0");
  EXPECT(start(p) == "14 own13");
}

// A newer one comes in while the window opens the first: that one's file stays, though it hasn't come up yet.
TEST(launcher_pages_keeper_fetches_while_the_window_opens) {
  Place p("opening");
  EXPECT(p.put(14).empty());
  const std::string z = zip(page_json(15, "3.0.0")), newer = zip(page_json(16, "3.0.0"));
  {
    Keeper k(p.setup);
    EXPECT(said(k.order()) == "14 own13" && k.take(entry(15, "3.0.0", z), z).empty() && p.files() == "14 15");
    k.up(0);
    EXPECT(k.take(entry(16, "3.0.0", newer), newer).empty() && p.files() == "14 16");
  }
  EXPECT(start(p) == "16 14 own13" && p.put(17).empty());
  Keeper k(p.setup);
  EXPECT(said(k.order()) == "17 16 14 own13");
  k.up(0);
  const std::string last = zip(page_json(18, "3.0.0"));
  EXPECT(k.take(entry(18, "3.0.0", last), last).empty() && p.files() == "16 17 18");  // it is open: 14 goes
}

// --own-pages: a way past a package that comes up but doesn't work. The next start has it again.
TEST(launcher_pages_keeper_of_a_start_with_its_own_pages) {
  Place p("own_pages");
  EXPECT(p.put(14).empty() && start(p) == "14 own13");
  EXPECT(p.put(12, "3.0.1").size() > 0);
  { Keeper(p.setup).passed(0, "", ""); }
  write(p.setup.dir + "/pages.json", "{\"launcher\": \"3.0.0\", \"good\": 14, \"before\": 0, \"late\": [11], \"passed\": [{\"number\": 12, \"launcher\": \"3.0.0\", \"why\": \"x\"}]}\n");
  write(p.setup.dir + "/trying/note", "14 3.0.0\n"), write(p.setup.dir + "/zephyr-pages-9.zip", "old");
  const auto all = [&] {  // each file with what is in it
    std::map<std::string, std::string> f;
    for (const auto& e : fs::recursive_directory_iterator(p.setup.dir))
      if (e.is_regular_file()) f[e.path().generic_string()] = read(e.path().string());
    return f;
  };
  const auto before = all();
  p.setup.own_only = true;
  EXPECT(start(p) == "own13" && start(p) == "own13");
  {
    Keeper k(p.setup);
    k.order(), k.up(0), k.passed(0, "late", "x");
    EXPECT(k.said() == "pages 13; 14 waiting; passed over 12: x");
    const std::string z = zip(page_json(15, "3.0.0"));
    const auto e = entry(15, "3.0.0", z);
    EXPECT(!k.wanted({e}) && !k.hold(e).empty() && !k.take(e, z).empty());
  }
  EXPECT(before == all());  // nothing tried, given up on, cleared or fetched
  p.setup.own_only = false;
  EXPECT(start(p) == "14 own13" && before != all());
}
