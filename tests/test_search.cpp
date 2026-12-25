// The install search (rekit/search.h) on Linux and the Mac: Wine and bottle
// prefixes under a made-up home, the home folder's own, the program's folder.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(__linux__)
#include <fcntl.h>
#include <sys/stat.h>
#endif

#include "check.h"
#include "rekit/search.h"
#include "rekit/archive.h"
#include "rekit/places.h"
#include "rekit/sdl/setup_screen.h"
#include "../src/search_stop.h"
#include "../src/sdl/setup_ops.h"
#include <fstream>
#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"
#endif

namespace fs = std::filesystem;

TEST(search_reads_installer_values) {
#if defined(_WIN32)
  EXPECT(rekit::install_of_program_value("\"C:\\Games\\MW3\\Mech3.exe\"") == "C:\\Games\\MW3");
#endif
  EXPECT(rekit::install_of_program_value(" /opt/mw3/ ") == " /opt/mw3");
  EXPECT(rekit::install_of_program_value("/opt/mw3/MECH3.EXE") == "/opt/mw3");
}

#if !defined(_WIN32)
TEST(search_finds_prefixes_bottles_and_the_program_folder) {
  const std::string home = std::string(REKIT_TEST_TMP) + "/home";
  fs::create_directories(home + "/.wine/drive_c/Program Files (x86)/Pub/Game");
  fs::create_directories(home + "/.wine/drive_c/Games/Game");
  fs::create_directories(home + "/.wine/drive_c/Program Files/Games/Game");  // a hand-picked name: drive_c only
  fs::create_directories(home + "/Library/Application Support/CrossOver/Bottles/b1/drive_c/Pub/Game");
  const char* old_home = std::getenv("HOME");
  const std::string saved = old_home ? old_home : "";
  const char* old_wp = std::getenv("WINEPREFIX");
  const std::string saved_wp = old_wp ? old_wp : "";
  setenv("HOME", home.c_str(), 1);
  unsetenv("WINEPREFIX");
  rekit::SearchHints h;
  h.installer_folders = {"Pub/Game"};
  h.other_folders = {"Games/Game"};
  h.drop_in = false;
  const std::vector<std::string> c = rekit::install_candidates(h, "/apps/Game.app/Contents/Resources/");
  if (old_home) setenv("HOME", saved.c_str(), 1);
  if (old_wp) setenv("WINEPREFIX", saved_wp.c_str(), 1);
  const std::vector<std::string> want = {home + "/.wine/drive_c/Program Files (x86)/Pub/Game",
                                         home + "/.wine/drive_c/Games/Game",
                                         home + "/Library/Application Support/CrossOver/Bottles/b1/drive_c/Pub/Game",
                                         home + "/Games/Game",
                                         "/apps/Game.app/Contents/Resources",
                                         "/apps/Game.app/Contents",
                                         "/apps"};
  EXPECT(c == want);
  for (const std::string& s : c) std::printf("  %s\n", s.c_str());
}
#endif

#if !defined(_WIN32)
TEST(search_finds_a_game_folder_dropped_beside_the_program_or_its_appimage) {
  const std::string root = std::string(REKIT_TEST_TMP) + "/drop";
  fs::create_directories(root + "/bin");
  fs::create_directories(root + "/My Old MW3 Copy");
  fs::create_directories(root + "/.hidden");
  fs::create_directories(root + "/images/Game Files");
  const char* old_image = std::getenv("APPIMAGE");
  const std::string saved = old_image ? old_image : "";
  setenv("APPIMAGE", (root + "/images/Game.AppImage").c_str(), 1);
  rekit::SearchHints h;  // no folders named: only the program's places
  const std::vector<std::string> c = rekit::install_candidates(h, root + "/bin/");
  if (old_image) setenv("APPIMAGE", saved.c_str(), 1);
  else unsetenv("APPIMAGE");
  auto has = [&](const std::string& d) { return std::find(c.begin(), c.end(), d) != c.end(); };
  for (const std::string& s : c) std::printf("  %s\n", s.c_str());
  EXPECT(has(root + "/bin") && has(root) && has(root + "/My Old MW3 Copy") && has(root + "/images") &&
         has(root + "/images/Game Files"));
  EXPECT(!has(root + "/.hidden"));
  h.drop_in = false;
  const std::vector<std::string> d = rekit::install_candidates(h, root + "/bin/");
  EXPECT(std::find(d.begin(), d.end(), root + "/My Old MW3 Copy") == d.end());
}
#endif

namespace {
void touch(const std::string& p, uint64_t size = 0, const std::string& bytes = "x") {
  fs::create_directories(fs::path(p).parent_path());
  std::ofstream(fs::path(p), std::ios::binary) << bytes;
  if (size) fs::resize_file(fs::path(p), size);
}
// BT-93
bool has(const std::vector<std::string>& c, const std::string& p) {
  const auto slashes = [](std::string s) { return std::replace(s.begin(), s.end(), '\\', '/'), s; };
  return std::any_of(c.begin(), c.end(), [&](const std::string& e) { return slashes(e) == slashes(p); });
}
}  // namespace

TEST(search_downloads_name_files_by_name_or_size_without_opening_any) {
  const std::string home = std::string(REKIT_TEST_TMP) + "/dl-home-\xC3\xA9";  // a home folder outside ASCII
  fs::remove_all(fs::path(home));
  touch(home + "/Downloads/Mechcom_gold.nrg", 1000);                     // a known name
  touch(home + "/Downloads/MECHCOM_GOLD.NRG.bak", 1000);                 // not an image's extension
  touch(home + "/Downloads/other.nrg", 999);                             // unrelated: skipped, never read
  touch(home + "/Downloads/huge-unrelated.zip", 3ull << 30);             // a 3 GB sparse file: skipped on name and size
  touch(home + "/Desktop/some.iso", 1234);                               // a known size
  touch(home + "/Documents/Jeux \xC3\xA9/game.zip", 77);                // one folder down, a known name, a non-ASCII folder
  touch(home + "/Documents/a/b/deep.nrg", 1234);                         // two folders down: not looked in
  touch(home + "/Downloads/.hidden/Mechcom_gold.nrg", 1000);             // a hidden folder
  touch(home + "/Downloads/disc.cue", 0, "FILE \"disc.bin\" BINARY");
  touch(home + "/Downloads/disc.bin", 5000);                             // its .bin, beside it
  touch(home + "/Desktop/lonely.cue");                                   // no .bin beside it
  touch(home + "/Documents/lonely.bin", 5000);
  touch(home + "/Documents/free.bin", 4242);                             // a .bin with no cue, a known size
  rekit::SearchHints h;
  h.known_files = {{"mechcom_gold.nrg", 0}, {"game.zip", 0}, {"", 1234}, {"disc.bin", 0}, {"", 4242}};
  const std::vector<std::string> c = rekit::download_candidates(h, home);
  for (const std::string& s : c) std::printf("  %s\n", s.c_str());
#if defined(__APPLE__)
  const bool beyond = false;  // the Mac: Downloads alone (BT-103)
#else
  const bool beyond = true;
#endif
  EXPECT(has(c, home + "/Downloads/Mechcom_gold.nrg"));
  EXPECT(has(c, home + "/Desktop/some.iso") == beyond);
  EXPECT(has(c, home + "/Documents/Jeux \xC3\xA9/game.zip") == beyond);
  EXPECT(has(c, home + "/Downloads/disc.cue") && !has(c, home + "/Downloads/disc.bin"));
  EXPECT(has(c, home + "/Documents/free.bin") == beyond);
  EXPECT(!has(c, home + "/Downloads/other.nrg") && !has(c, home + "/Downloads/huge-unrelated.zip"));
  EXPECT(!has(c, home + "/Downloads/MECHCOM_GOLD.NRG.bak") && !has(c, home + "/Documents/a/b/deep.nrg"));
  EXPECT(!has(c, home + "/Downloads/.hidden/Mechcom_gold.nrg"));
  EXPECT(!has(c, home + "/Desktop/lonely.cue") && !has(c, home + "/Documents/lonely.bin"));
  EXPECT(c.size() == (beyond ? 5u : 2u));
  // No names or sizes known: the disc images only (cheap to read), never an archive.
  rekit::SearchHints none;
  const std::vector<std::string> d = rekit::download_candidates(none, home);
  EXPECT(has(d, home + "/Downloads/other.nrg") && has(d, home + "/Desktop/some.iso") == beyond && !has(d, home + "/Documents/Jeux \xC3\xA9/game.zip") &&
         !has(d, home + "/Downloads/huge-unrelated.zip"));
  EXPECT(rekit::download_candidates(h, home + "/nowhere").empty());
#if !defined(_WIN32)
  // A named file nobody can read is still named: the directory's entry alone decided.
  fs::permissions(fs::path(home + "/Downloads/Mechcom_gold.nrg"), fs::perms::none);
  EXPECT(has(rekit::download_candidates(h, home), home + "/Downloads/Mechcom_gold.nrg"));
  fs::permissions(fs::path(home + "/Downloads/Mechcom_gold.nrg"), fs::perms::owner_all);
  // A link is passed over.
  fs::create_symlink(fs::path(home + "/Downloads/Mechcom_gold.nrg"), fs::path(home + "/Downloads/link.nrg"));
  h.known_files.push_back({"link.nrg", 0});
  EXPECT(!has(rekit::download_candidates(h, home), home + "/Downloads/link.nrg"));
#endif
}

// Downloads holding thousands of files (BT-251): the game's is found though it comes last, in the folder and one down,
// the known ones first (name and size, then one of them); a folder that stops answering is left after its time.
TEST(search_downloads_finds_the_game_among_thousands_of_files) {
  const std::string home = std::string(REKIT_TEST_TMP) + "/crowded-home", down = home + "/Downloads";
  fs::remove_all(fs::path(home));
  for (int i = 0; i < 5000; ++i) {
    const char* const ending[] = {".zip", ".iso", ".txt", ".jpg", ".pdf"};
    touch(down + "/a file " + std::to_string(i) + ending[i % 5], 10);
  }
  for (int i = 0; i < 1000; ++i) touch(down + "/crowded/a file " + std::to_string(i) + ".zip", 10);
  touch(down + "/crowded/zz game.zip", 500);
  touch(down + "/x renamed.zip", 777);  // the known size alone
  touch(down + "/b.3ds", 5);            // the game's ending alone
  touch(down + "/zz game.zip", 777);    // name and size
  rekit::SearchHints h;
  h.known_files = {{"zz game.zip", 777}};
  h.endings = {".3ds"};
  const auto clock = [] { return std::chrono::steady_clock::now(); };
  const auto ms = [&](std::chrono::steady_clock::time_point t) { return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(clock() - t).count()); };
  auto t = clock();
  const std::vector<std::string> c = rekit::download_candidates(h, home);
  std::printf("  6,000 files looked at in %d ms\n", ms(t));
  std::vector<std::string> names;
  for (const std::string& p : c) names.push_back(fs::path(p).lexically_relative(down).generic_string());
  for (const std::string& n : names) std::printf("  %s\n", n.c_str());
  EXPECT(names == std::vector<std::string>({"zz game.zip", "x renamed.zip", "crowded/zz game.zip", "b.3ds"}));
#if !defined(_WIN32)
  // The folder one down stops answering: what Downloads itself gave is kept, and the search goes on.
  const char* kit = std::getenv("RE_KIT_TEST");
  const std::string kept = kit ? kit : "";
  setenv("RE_KIT_TEST", "1", 1);
  setenv("REKIT_SEARCH_STALL", (down + "/crowded").c_str(), 1);
  h.place_ms = 1500;
  t = clock();
  const std::vector<std::string> slow = rekit::download_candidates(h, home);
  const int took = ms(t);
  unsetenv("REKIT_SEARCH_STALL");
  if (kit) setenv("RE_KIT_TEST", kept.c_str(), 1);
  else unsetenv("RE_KIT_TEST");
  std::printf("  with a folder that doesn't answer: %d ms, %zu found\n", took, slow.size());
  EXPECT(slow.size() == 3 && took >= 1400 && took < 10000);
#endif
  fs::remove_all(fs::path(home));
}

// A program in a folder of many folders (a crowded Downloads): the game's own names first, then by name.
TEST(search_drop_in_takes_the_games_own_names_first) {
  const std::string place = std::string(REKIT_TEST_TMP) + "/crowded-place";
  fs::remove_all(fs::path(place));
  for (int i = 0; i < 300; ++i) fs::create_directories(place + "/a folder " + std::to_string(1000 + i));
  fs::create_directories(place + "/program"), fs::create_directories(place + "/zz Game");
  rekit::SearchHints h;
  h.other_folders = {"Games/zz Game"};
  const std::vector<std::string> c = rekit::install_candidates(h, place + "/program");
  const auto at = [&](const std::string& n) { return std::find_if(c.begin(), c.end(), [&](const std::string& p) { return fs::path(p) == fs::path(place + "/" + n); }) - c.begin(); };
  const auto end = static_cast<std::ptrdiff_t>(c.size());
  EXPECT(at("zz Game") < at("a folder 1000") && at("a folder 1000") < at("a folder 1150") && at("a folder 1150") < end);
  EXPECT(at("a folder 1299") == end);  // two hundred of them
  fs::remove_all(fs::path(place));
}

TEST(search_disc_drives_stand_in_folders) {
  const std::string root = std::string(REKIT_TEST_TMP) + "/drives";
  fs::remove_all(fs::path(root));
  fs::create_directories(root + "/CDROM1");
  touch(root + "/not-a-drive.txt");
  const char* old = std::getenv("REKIT_DISC_DRIVES");
  const std::string saved = old ? old : "";
#if defined(_WIN32)
  _putenv_s("REKIT_DISC_DRIVES", root.c_str());
#else
  setenv("REKIT_DISC_DRIVES", root.c_str(), 1);
#endif
  const std::vector<std::string> d = rekit::disc_drive_candidates();
#if defined(_WIN32)
  _putenv_s("REKIT_DISC_DRIVES", saved.c_str());
#else
  if (old) setenv("REKIT_DISC_DRIVES", saved.c_str(), 1);
  else unsetenv("REKIT_DISC_DRIVES");
#endif
  EXPECT(d.size() == 1 && has(d, root + "/CDROM1"));
}

// BT-279: the drives are asked for the game's files by name, never walked, and one that doesn't answer is left behind.
namespace {
struct EnvIs {
  std::string name, before;
  bool had = false;
  static void set(const std::string& n, const std::string& v, bool on) {
#if defined(_WIN32)
    _putenv_s(n.c_str(), on ? v.c_str() : "");
#else
    on ? setenv(n.c_str(), v.c_str(), 1) : unsetenv(n.c_str());
#endif
  }
  EnvIs(const std::string& n, const std::string& v) : name(n) {
    if (const char* was = std::getenv(n.c_str())) before = was, had = true;
    set(n, v, true);
  }
  ~EnvIs() { set(name, before, had); }
};
void put_text(const fs::path& p, const std::string& text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << text;
}
rekit::SourceRules drive_rules() {
  rekit::SourceRules r;
  const auto judge = [](const std::vector<uint8_t>& b) {
    rekit::Identity id;
    if (std::string(b.begin(), b.end()) == "the game") id.game = "demo", id.rank = 1;
    else id.why = "another game's";
    return id;
  };
  r.clues.push_back({rekit::Clue::kInstall, "DEMO.EXE", 1u << 20, judge});
  r.clues.push_back({rekit::Clue::kDisc, "Setup/Data1.hdr", 1u << 20, judge});
  return r;
}
double seconds_of(const std::function<void()>& f) {
  const auto t = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}
std::string plain(const std::string& p) { return fs::path(p).generic_string(); }
}  // namespace

TEST(search_drives_finds_the_game_at_the_top_and_one_folder_down) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "drives-find";
  fs::remove_all(root);
  const EnvIs env("REKIT_DISC_DRIVES", root.string());
  const rekit::SourceRules r = drive_rules();
  put_text(root / "a" / "Games" / "Deeper" / "setup" / "data1.hdr", "the game");  // two down: picked by hand
  put_text(root / "b" / "Other" / "setup" / "data1.hdr", "not it");
  EXPECT(rekit::find_on_drives(r, "demo").empty());
  put_text(root / "b" / "My disc" / "SETUP" / "DATA1.HDR", "the game");
  EXPECT(plain(rekit::find_on_drives(r, "demo")) == plain((root / "b" / "My disc").string()));
  EXPECT(rekit::find_on_drives(r, "other").empty());
  put_text(root / "a" / "Installed" / "demo.exe", "the game");
  EXPECT(plain(rekit::find_on_drives(r, "demo")) == plain((root / "a" / "Installed").string()));
  put_text(root / "c" / "setup" / "data1.hdr", "the game");  // a drive's top before any folder
  EXPECT(plain(rekit::find_on_drives(r, "demo")) == plain((root / "c").string()));
#if defined(__linux__)
  // Two folders of the same letters: the one that has it.
  for (const char* empty : {"Setup", "setup", "SETUp", "SETup", "SEtup", "setUP", "seTUP", "sETUP"}) fs::create_directories(root / "d" / empty);
  put_text(root / "d" / "SETUP" / "DATA1.HDR", "the game");
  EXPECT(rekit::find_source((root / "d").string(), r).kind == rekit::Found::kDisc);
#endif
}

TEST(search_drives_does_not_walk_a_huge_drive) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "drives-huge";
  fs::remove_all(root);
  for (int d = 0; d < 40; ++d)
    for (int s = 0; s < 10; ++s) {
      const fs::path at = root / "big" / ("folder " + std::to_string(d)) / ("in " + std::to_string(s));
      fs::create_directories(at);
      for (int f = 0; f < 25; ++f) std::ofstream(at / ("file" + std::to_string(f))) << 'x';
    }
  // At its top a file with the clue's name that is another game's: that has to be read, the rest not.
  put_text(root / "big" / "setup" / "data1.hdr", "not it");
  put_text(root / "disc" / "setup" / "data1.hdr", "the game");
  const EnvIs env("REKIT_DISC_DRIVES", root.string());
#if defined(__linux__)
  // Read, a folder older in access than in change gets a new access time (relatime).
  const fs::path deep = root / "big" / "folder 7" / "in 3", near = root / "big" / "folder 7";
  const auto age = [](const fs::path& p) {
    const timespec t[2] = {{1000000000, 0}, {1100000000, 0}};
    utimensat(AT_FDCWD, p.c_str(), t, 0);
  };
  const auto read_at = [](const fs::path& p) {
    struct stat st{};
    stat(p.c_str(), &st);
    return st.st_atim.tv_sec;
  };
  age(deep), age(near);
#endif
  std::string at;
  const double took = seconds_of([&] { at = rekit::find_on_drives(drive_rules(), "demo"); });
  EXPECT(plain(at) == plain((root / "disc").string()));
  EXPECT(took < 5);
#if defined(__linux__)
  EXPECT(read_at(near) != 1000000000);  // access times are kept here, and one level down was looked at
  EXPECT(read_at(deep) == 1000000000);
#endif
  fs::remove_all(root);
}

// The setup window's search, let go of (BT-281): it ends soon, on a drive that doesn't answer and before a next look.
TEST(search_ends_when_it_is_let_go_of) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "drives-let-go";
  fs::remove_all(root);
  put_text(root / "dead" / "x.txt", "x");
  put_text(root / "disc" / "DEMO.EXE", "the game");
  const EnvIs env("RE_KIT_TEST", "1");
  const EnvIs stall("REKIT_SEARCH_STALL", (root / "dead").string());
  const auto stop = std::make_shared<std::atomic<bool>>(false);
  std::string at = "x";
  bool cancelled = false, before = false;
  const double took = seconds_of([&] {
    std::thread t([&] {
      rekit::detail::search_stop() = stop;
      before = rekit::find_source((root / "disc").string(), drive_rules()).kind != rekit::Found::kNothing;
      at = rekit::find_in_places({(root / "dead").string(), (root / "disc").string()}, drive_rules(), "demo", 20000);
      cancelled = rekit::find_source((root / "disc").string(), drive_rules()).cancelled;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    *stop = true;
    t.join();
  });
  std::printf("  before %d, found \"%s\", cancelled %d, %.2f s\n", before, at.c_str(), cancelled, took);
  EXPECT(before && at.empty() && cancelled && took < 5);
  EXPECT(rekit::find_source((root / "disc").string(), drive_rules()).kind != rekit::Found::kNothing);  // only that search
}

TEST(search_leaves_a_drive_and_a_folder_that_never_answer) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "drives-dead";
  fs::remove_all(root);
  fs::create_directories(root / "a dead one");
  put_text(root / "disc" / "setup" / "data1.hdr", "the game");
  const EnvIs env("REKIT_DISC_DRIVES", root.string()), test("RE_KIT_TEST", "1");
  std::string at;
  {
    const EnvIs stall("REKIT_SEARCH_STALL", (root / "a dead one").string());
    const double took = seconds_of([&] { at = rekit::find_on_drives(drive_rules(), "demo", 300); });
    EXPECT(plain(at) == plain((root / "disc").string()) && took >= 0.3 && took < 10);
  }
  // Where it may be installed: the ones beside a dead one aren't waited for.
  const fs::path dead = root / "nas";
  for (int i = 0; i < 60; ++i) fs::create_directories(dead / std::to_string(100 + i));
  put_text(root / "disk" / "Demo" / "DEMO.EXE", "the game");
  std::vector<std::string> places;
  for (int i = 0; i < 60; ++i) places.push_back((dead / std::to_string(100 + i)).string());
  places.push_back((root / "disk" / "Demo").string());
  const EnvIs stall("REKIT_SEARCH_STALL", dead.string());
#if defined(_WIN32)
  // One drive letter: all of it is passed over with the dead one.
  EXPECT(seconds_of([&] { at = rekit::find_in_places(places, drive_rules(), "demo", 300); }) < 10 && at.empty());
  places.erase(places.begin(), places.end() - 1);
  EXPECT(rekit::find_in_places(places, drive_rules(), "demo", 300) == places.back());
#else
  const double took = seconds_of([&] { at = rekit::find_in_places(places, drive_rules(), "demo", 300); });
  EXPECT(at == places.back() && took >= 0.3 && took < 10);
#endif
  // Even the list of them.
  EXPECT(seconds_of([&] {
           rekit::SearchHints h;
           h.place_ms = 50;
           EXPECT(rekit::install_candidates_in_time(h, dead.string()).empty());
         }) < 10);
  EXPECT(rekit::find_in_places({(root / "none").string()}, drive_rules(), "demo", 300).empty());
}

#if defined(__linux__)
TEST(search_leaves_a_mnt_that_never_answers) {
  const EnvIs drives("REKIT_DISC_DRIVES", ""), test("RE_KIT_TEST", "1"), stall("REKIT_SEARCH_STALL", "/mnt");
  unsetenv("REKIT_DISC_DRIVES");
  EXPECT(seconds_of([] {
           for (const std::string& d : rekit::disc_drive_candidates(300)) EXPECT(d.rfind("/mnt/", 0) != 0);
         }) < 10);
}
#endif

// The rules handed over may hold what is gone when a drive answers at last: its judge isn't asked then.
TEST(search_asks_no_judge_after_it_is_over) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "drives-late";
  fs::remove_all(root);
  // The late one reads its file through a judge that holds it up: a second drive's judge waits for the first's.
  put_text(root / "a" / "setup" / "data1.hdr", "the game");
  put_text(root / "b" / "setup" / "data1.hdr", "the game");
  const EnvIs env("REKIT_DISC_DRIVES", root.string());
  auto asked = std::make_shared<std::atomic<int>>(0);
  rekit::SourceRules r;
  r.clues.push_back({rekit::Clue::kDisc, "setup/data1.hdr", 1u << 20, [asked](const std::vector<uint8_t>&) {
    ++*asked;
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    rekit::Identity id;
    id.game = "other", id.rank = 1;
    return id;
  }});
  EXPECT(rekit::find_on_drives(r, "demo", 200).empty());
  const int then = *asked;
  std::this_thread::sleep_for(std::chrono::milliseconds(1000));
  EXPECT(then == 1 && *asked == 1);
}

TEST(search_knows_a_disc_by_its_mount) {
  const std::string m =
      "36 35 11:0 / /mnt/My\\040disc ro - iso9660 /dev/sr0 ro\n37 35 7:1 / /media/me/DVD ro - udf /dev/loop1 ro\n"
      "38 35 0:50 / /mnt/image ro - fuse.fuseiso fuseiso ro\n39 35 8:1 / /mnt/disk rw - ext4 /dev/sda1 rw\n"
      "40 35 0:51 / /mnt/nas rw - nfs4 server:/x rw\n";
  EXPECT(rekit::disc_mounted(m, "/mnt/My disc") && rekit::disc_mounted(m, "/media/me/DVD") && rekit::disc_mounted(m, "/mnt/image"));
  EXPECT(!rekit::disc_mounted(m, "/mnt/disk") && !rekit::disc_mounted(m, "/mnt/nas") && !rekit::disc_mounted(m, "/mnt"));
}

#if !defined(_WIN32) && !defined(__APPLE__) && REKIT_HAVE_LIBARCHIVE
TEST(search_copy_offers_a_disc_image_from_downloads_and_else_nothing) {
  const std::string home = std::string(REKIT_TEST_TMP) + "/copy-home";
  fs::remove_all(fs::path(home));
  fs::create_directories(home);
  rekit::sdl::Game g;
  g.id = "demo", g.title = "Demo Game";
  g.rules.clues.push_back({rekit::Clue::kDisc, "setup.hdr", 1u << 20, [](const std::vector<uint8_t>& b) {
                             rekit::Identity id;
                             if (b.size() >= 4 && std::string(b.begin(), b.begin() + 4) == "DHDR") id.game = "demo", id.rank = 5;
                             else id.why = "not the demo's";
                             return id;
                           }});
  g.hints.known_files = {{"demo.iso", 0}, {"stranger.iso", 0}};
  g.hints.scan_drives = false;
  const char* old = std::getenv("HOME");
  const std::string saved = old ? old : "";
  const char* oldwp = std::getenv("WINEPREFIX");
  unsetenv("WINEPREFIX");
  setenv("HOME", home.c_str(), 1);
  // Nothing there: empty (the setup offers Choose).
  const std::string none = rekit::sdl::detail::search_copy(g, "");
  // An image of another game with a known name, then the right one one folder down.
  touch(home + "/Downloads/stranger.iso", 0, write_archive("iso9660", {{"OTHER.TXT", "x"}}));
  const std::string wrong = rekit::sdl::detail::search_copy(g, "");
  touch(home + "/Downloads/Games/demo.iso", 0, write_archive("iso9660", {{"SETUP.HDR", "DHDR1"}}));
  const std::string right = rekit::sdl::detail::search_copy(g, "");
  // On a USB drive: only for a game with the kit's own file list on (BT-191).
  fs::remove_all(fs::path(home) / "Downloads");
  const std::string usb = std::string(REKIT_TEST_TMP) + "/copy-usb", places = std::getenv("REKIT_PLACES");
  touch(usb + "/drives/STICK/demo.iso", 0, write_archive("iso9660", {{"SETUP.HDR", "DHDR1"}}));
  setenv("REKIT_PLACES", usb.c_str(), 1);
  const std::string not_on = rekit::sdl::detail::search_copy(g, "");
  g.file_list.on = true;
  const std::string on_usb = rekit::sdl::detail::search_copy(g, "");
  g.hints.scan_downloads = false;
  const std::string off = rekit::sdl::detail::search_copy(g, "");
  setenv("REKIT_PLACES", places.c_str(), 1);
  if (old) setenv("HOME", saved.c_str(), 1);
  if (oldwp) setenv("WINEPREFIX", oldwp, 1);
  EXPECT(none.empty() && wrong.empty());
  EXPECT(right == home + "/Downloads/Games/demo.iso");
  EXPECT(off.empty() && not_on.empty() && on_usb == usb + "/drives/STICK/demo.iso");
}
#endif

#if defined(__APPLE__)
// BT-103 (2026-12-17: at most one "is this okay" question): the Mac's search reads ~/Downloads and no other
// folder macOS protects, and none at all for a game that downloads its own files: a known download in each of a
// stand-in home's Downloads, Desktop, Documents and iCloud Drive, a game folder in a Whisky and a CrossOver bottle.
TEST(search_on_the_mac_reads_downloads_and_no_other_protected_folder) {
  const std::string home = std::string(REKIT_TEST_TMP) + "/mac-home";
  fs::remove_all(fs::path(home));
  for (const char* in : {"/Downloads/", "/Desktop/", "/Documents/", "/Library/Mobile Documents/"}) touch(home + in + "Mechcom_gold.nrg", 1000);
  fs::create_directories(home + "/Library/Containers/com.isaacmarovitz.Whisky/Bottles/b1/drive_c/Mechcom");
  fs::create_directories(home + "/Library/Application Support/CrossOver/Bottles/b2/drive_c/Mechcom");
  rekit::SearchHints h;
  h.known_files = {{"mechcom_gold.nrg", 0}};
  h.other_folders = {"Mechcom"};
  h.drop_in = false;
  const char* old = std::getenv("HOME");
  const std::string saved = old ? old : "";
  unsetenv("REKIT_DISC_DRIVES");
  setenv("HOME", home.c_str(), 1);
  const std::vector<std::string> found = rekit::download_candidates(h);
  const std::vector<std::string> drives = rekit::disc_drive_candidates();
  const std::vector<std::string> installs = rekit::install_candidates(h, "");
  rekit::SearchHints own = h;
  own.mac_downloads = false;  // a game that downloads its own files
  const std::vector<std::string> none = rekit::download_candidates(own);
  if (old) setenv("HOME", saved.c_str(), 1);
  EXPECT(found == std::vector<std::string>{home + "/Downloads/Mechcom_gold.nrg"});
  EXPECT(drives.empty() && none.empty());
  EXPECT(has(installs, home + "/Library/Application Support/CrossOver/Bottles/b2/drive_c/Mechcom"));
  EXPECT(std::none_of(installs.begin(), installs.end(), [](const std::string& p) { return p.find("/Library/Containers/") != std::string::npos; }));
}
#endif

// REKIT_SEARCH_HOME stands in for the home only in a check (RE_KIT_TEST), so a find run never reads a real Downloads.
TEST(search_home_stand_in_only_in_a_check) {
  const std::string stand = std::string(REKIT_TEST_TMP) + "/stand-in-home";
  const std::string other = std::string(REKIT_TEST_TMP) + "/other-home";
  fs::remove_all(fs::path(stand));
  fs::remove_all(fs::path(other));
  touch(stand + "/Downloads/Game_1989.zip", 4321);
  fs::create_directories(other + "/Downloads");
  rekit::SearchHints h;
  h.known_files = {{"game_1989.zip", 0}};
  const char* t = std::getenv("RE_KIT_TEST");
  const std::string saved_t = t ? t : "";
  const char* o = std::getenv("HOME");
  const std::string saved_o = o ? o : "";
#if defined(_WIN32)
  _putenv_s("REKIT_SEARCH_HOME", stand.c_str());
  _putenv_s("RE_KIT_TEST", "1");
  const std::vector<std::string> used = rekit::download_candidates(h);
  _putenv_s("RE_KIT_TEST", saved_t.c_str());
  _putenv_s("REKIT_SEARCH_HOME", "");
  EXPECT(has(used, stand + "/Downloads/Game_1989.zip") || has(used, stand + "/Downloads\\Game_1989.zip") ||
         has(used, (fs::path(stand) / "Downloads" / "Game_1989.zip").string()));
#else
  setenv("REKIT_SEARCH_HOME", stand.c_str(), 1);
  setenv("HOME", other.c_str(), 1);
  setenv("RE_KIT_TEST", "1", 1);
  const std::vector<std::string> used = rekit::download_candidates(h);
  unsetenv("RE_KIT_TEST");
  const std::vector<std::string> ignored = rekit::download_candidates(h);
  unsetenv("REKIT_SEARCH_HOME");
  if (t) setenv("RE_KIT_TEST", saved_t.c_str(), 1);
  if (o) setenv("HOME", saved_o.c_str(), 1);
  EXPECT(used == std::vector<std::string>{stand + "/Downloads/Game_1989.zip"});
  EXPECT(ignored.empty());
#endif
}

// The search looks in Downloads only when it could find something there (BT-103: on the Mac a look asks the player).
TEST(search_looks_in_downloads_only_with_a_clue_or_known_files) {
  rekit::sdl::Game g;
  g.id = "demo";
  EXPECT(!rekit::sdl::detail::looks_in_downloads(g));  // no disc clue, no known files
  g.hints.known_files = {{"demo.zip", 0}};
  EXPECT(rekit::sdl::detail::looks_in_downloads(g) == rekit::archives_supported());
  g.hints.known_files.clear();
  g.rules.clues.push_back({rekit::Clue::kDisc, "setup.hdr", 1u << 20, [](const std::vector<uint8_t>&) { return rekit::Identity{}; }});
  EXPECT(rekit::sdl::detail::looks_in_downloads(g));
  g.hints.scan_downloads = false;
  EXPECT(!rekit::sdl::detail::looks_in_downloads(g));
}

// find_download: the first download place the caller's check takes; nothing looked at without scan_downloads or when
// every known file is an archive this build can't read; a place the check throws on is skipped (BT-103).
TEST(search_find_download_takes_the_first_place_the_check_takes) {
  const std::string stand = std::string(REKIT_TEST_TMP) + "/find-download-home";
  fs::remove_all(fs::path(stand));
  touch(stand + "/Downloads/a_game.zip", 100);
  touch(stand + "/Downloads/b_game.zip", 100);
  rekit::SearchHints h;
  h.known_files = {{"a_game.zip", 0}, {"b_game.zip", 0}};
  const char* t = std::getenv("RE_KIT_TEST");
  const std::string saved_t = t ? t : "";
#if defined(_WIN32)
  _putenv_s("REKIT_SEARCH_HOME", stand.c_str());
  _putenv_s("RE_KIT_TEST", "1");
#else
  setenv("REKIT_SEARCH_HOME", stand.c_str(), 1);
  setenv("RE_KIT_TEST", "1", 1);
#endif
  std::vector<std::string> asked;
  const auto name = [](const std::string& p) { return fs::path(p).filename().string(); };
  const std::string b = rekit::find_download(h, [&](const std::string& p) {
    asked.push_back(name(p));
    return name(p) == "b_game.zip";
  });
  std::vector<std::string> after_throw;
  const std::string past = rekit::find_download(h, [&](const std::string& p) {
    after_throw.push_back(name(p));
    if (name(p) == "a_game.zip") throw std::runtime_error("unreadable");
    return true;
  });
  rekit::SearchHints off = h;
  off.scan_downloads = false;
  bool off_asked = false;
  const std::string none = rekit::find_download(off, [&](const std::string&) { return off_asked = true; });
#if defined(_WIN32)
  _putenv_s("RE_KIT_TEST", saved_t.c_str());
  _putenv_s("REKIT_SEARCH_HOME", "");
#else
  unsetenv("REKIT_SEARCH_HOME");
  if (t) setenv("RE_KIT_TEST", saved_t.c_str(), 1);
  else unsetenv("RE_KIT_TEST");
#endif
  if (rekit::archives_supported()) {
    EXPECT(name(b) == "b_game.zip");
    EXPECT(asked == (std::vector<std::string>{"a_game.zip", "b_game.zip"}));
    EXPECT(name(past) == "b_game.zip");
    EXPECT(after_throw == (std::vector<std::string>{"a_game.zip", "b_game.zip"}));
  } else {
    EXPECT(b.empty() && asked.empty());  // only archives known, none readable: Downloads not listed
    EXPECT(past.empty() && after_throw.empty());
  }
  EXPECT(none.empty() && !off_asked);
}
