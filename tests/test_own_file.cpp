// A single game file read where the player keeps it (rekit/own_file.h, Game::file_in_place; BT-197): remembered, missed
// and found again, by the served setup and by the setup screen. The drives are stand-ins (REKIT_PLACES); the game and
// its dumps are made up.
#include <SDL3/SDL.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

#include "../src/sdl/setup_ops.h"
#include "check.h"
#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"
#endif
#include "rekit/own_file.h"
#include "rekit/sdl/pickers.h"
#include "rekit/sdl/setup_original.h"
#include "rekit/sdl/setup_screen.h"
#include "rekit/sdl/setup_serve.h"
#include "rekit/status.h"

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using rekit::OwnFile;
using rekit::OwnFileLook;
using rekit::sdl::Game;
using rekit::sdl::SetupOptions;
using rekit::sdl::SetupResult;

namespace {

void put(const fs::path& p, const std::string& bytes, std::chrono::hours ago = 1h) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary | std::ios::trunc) << bytes;
  fs::last_write_time(p, fs::file_time_type::clock::now() - ago);
}
std::string read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// A made-up dump: "DUMP", its region, then 300 KB; `seed` makes another of the same size.
std::string dump(char region = 'E', int seed = 0) {
  std::string s = std::string("DUMP") + region;
  for (int i = 0; i < 300000; ++i) s += static_cast<char>('a' + (i * 7 + i / 251 + seed) % 26);
  return s;
}

struct Env {
  std::vector<std::pair<std::string, std::string>> was;
  std::vector<std::string> unset, sdl;
  static void raw(const std::string& n, const char* v) {
#if defined(_WIN32)
    _putenv_s(n.c_str(), v ? v : "");
#else
    if (v) setenv(n.c_str(), v, 1);
    else unsetenv(n.c_str());
#endif
  }
  void set(const char* n, const std::string& v) {
    if (const char* w = std::getenv(n)) was.push_back({n, w});
    else unset.push_back(n);
    raw(n, v.c_str());
  }
  void set_sdl(const char* n, const std::string& v) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), n, v.c_str(), true);
    sdl.push_back(n);
  }
  ~Env() {
    for (const auto& [n, v] : was) raw(n, v.c_str());
    for (const std::string& n : unset) raw(n, nullptr);
    for (const std::string& n : sdl) SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), n.c_str());
  }
};

// A player's computer: a user folder, a folder of their own, and drives.
struct World {
  fs::path root, user, mine, drives;
  Env env;
  int installs = 0;
  explicit World(const std::string& name) : root(fs::path(REKIT_TEST_TMP) / "own-file" / name) {
    root.make_preferred();
    std::error_code ec;
    fs::remove_all(root, ec);
    user = root / "user", mine = root / "mine", drives = root / "places" / "drives";
    fs::create_directories(user), fs::create_directories(mine), fs::create_directories(drives);
    env.set("REKIT_PLACES", (root / "places").string());
  }
  OwnFile now(OwnFileLook look = OwnFileLook::kStart) const { return rekit::own_file(user.string(), look); }
  bool keep(const fs::path& p) const {
    std::string why;
    const bool ok = rekit::remember_own_file(user.string(), p.string(), &why);
    if (!ok) std::printf("  not remembered: %s\n", why.c_str());
    return ok;
  }
  // A dump is found by the module reader's way; its install copies it (or unpacks the archive's) to game.dump.
  Game game(bool in_place = true) {
    Game g;
    g.id = "dumped", g.title = "Dumped Game", g.folder_key = "dumped", g.folder_name = "Dumped Game", g.find_show = "your dump (.dump, .zip)";
    g.rules.readers.push_back([](const std::string& path, const rekit::SourceRules&, rekit::Found* f, std::string*) {
      const std::string b = read(path);
      if (b.rfind("DUMP", 0) != 0) return false;
      f->kind = rekit::Found::kDisc, f->game = "dumped", f->version = b.substr(4, 1), f->rank = b[4] == 'E' ? 4 : 3, f->path = path, f->on_disk = true;
      return true;
    });
    g.rules.reader_extensions = {".dump"};
    g.search = [] { return std::string(); };
    g.file_in_place = in_place;
    g.install = [this](const rekit::Found& f, const std::string& out, const std::string&, const rekit::sdl::ProgressFn&) {
      ++installs;
      rekit::sdl::InstallResult r;
      std::error_code ec;
      fs::path from = f.path;
      if (fs::is_directory(from, ec)) from /= f.steps.at(0).entry;
      put(fs::path(out) / "game.dump", f.on_disk ? read(from) : "unpacked");
      r.ok = true, r.summary = "Dumped Game is installed.";
      return r;
    };
    return g;
  }
  SetupOptions options() const {
    SetupOptions o;
    o.user_folder = user.string(), o.default_out = (user / "install").string(), o.hidden = true;
    o.program_dir = (root / "program").string();
    return o;
  }
  bool copied() const { return fs::exists(user / "install"); }

  struct Served {
    SetupResult r;
    rekit::SetupMessage last;
  };
  // As a launcher asks: the last line, read back.
  Served ask(const Game& g, const std::vector<std::string>& args) const {
    Served s;
    const SetupOptions o = options();
    const std::string file = (root / "out.txt").string();
    std::fflush(stdout);
#if defined(_WIN32)
    const int keep = _dup(_fileno(stdout));
    std::FILE* f = std::fopen(file.c_str(), "wb");
    _dup2(_fileno(f), _fileno(stdout));
#else
    const int keep = dup(fileno(stdout));
    std::FILE* f = std::fopen(file.c_str(), "wb");
    dup2(fileno(f), fileno(stdout));
#endif
    s.r = rekit::sdl::serve_setup(g, o, args);
    std::fflush(stdout);
#if defined(_WIN32)
    _dup2(keep, _fileno(stdout)), _close(keep);
#else
    dup2(keep, fileno(stdout)), close(keep);
#endif
    std::fclose(f);
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);)
      if (rekit::SetupMessage m; rekit::parse_setup_message(line, &m) && m.done) s.last = m;
    return s;
  }

  // The setup screen, hidden: `nav` a step at a time once nothing is at work, the file window answered with `pick`.
  std::vector<std::string> log;
  SetupResult screen(const Game& g0, const std::string& nav, const fs::path& pick = {}, const std::string& shot = "") {
    Game g = g0;
    g.file_list.on = true;  // REKIT_SETUP_NAV one at a time
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    Env e;
    e.set_sdl("REKIT_SETUP_FRAMES", "400");
    e.set_sdl("REKIT_SETUP_PICKER", pick.empty() ? "cancel" : "path:" + pick.string());
    if (!nav.empty()) e.set_sdl("REKIT_SETUP_NAV", nav);
    if (!shot.empty()) e.set_sdl("REKIT_SETUP_SHOT", shot);
    log.clear();
    SetupOptions o = options();
    o.log = [this](const std::string& l) { log.push_back(l); };
    const SetupResult r = rekit::sdl::run_setup(g, rekit::sdl::Theme{}, o);
    if (const char* v = SDL_getenv("REKIT_SETUP_TEST_LOG"); v && *v)
      for (const std::string& l : log) std::printf("    | %s\n", l.c_str());
    return r;
  }
  bool said(const std::string& part) const {
    for (const std::string& l : log)
      if (has(l, part)) return true;
    return false;
  }
};

}  // namespace

// Remembered, then moved, renamed, replaced and put back.
TEST(own_file_missed_and_back) {
  World w("missed");
  EXPECT(w.now().state == OwnFile::kNone && rekit::own_file_path(w.user.string()).empty());
  const fs::path at = w.mine / "game.dump";
  put(at, dump());
  EXPECT(w.keep(at));
  OwnFile f = w.now();
  EXPECT(f.state == OwnFile::kReady && f.path == at.string() && f.words.empty() && rekit::own_file_path(w.user.string()) == at.string());
  // Moved away: said, with where it was; put back, ready again by itself.
  fs::rename(at, w.mine / "renamed.dump");
  f = w.now();
  EXPECT(f.state == OwnFile::kGone && has(f.words, at.string()) && has(f.words, "moved, renamed or deleted"));
  EXPECT(w.now(OwnFileLook::kStatus).state == OwnFile::kGone);
  fs::rename(w.mine / "renamed.dump", at);
  EXPECT(w.now().state == OwnFile::kReady);
  // Another dump of the same size under its name; one byte changed in the middle of a sample; another size.
  std::string other = dump('J');
  put(at, other, 2h);
  EXPECT(w.now().state == OwnFile::kReplaced && w.now(OwnFileLook::kStatus).state == OwnFile::kReplaced && has(w.now().words, "changed or replaced"));
  other = dump();
  other[other.size() / 15 * 7 + 100] ^= 1;
  put(at, other, 3h);
  EXPECT(w.now().state == OwnFile::kReplaced);
  put(at, dump() + "x");
  EXPECT(w.now(OwnFileLook::kStatus).state == OwnFile::kReplaced);
  // The same bytes with another time (copied back): the same file.
  put(at, dump(), 4h);
  EXPECT(w.now(OwnFileLook::kStatus).state == OwnFile::kReady && w.now().state == OwnFile::kReady);
  // A folder in its place.
  fs::remove(at), fs::create_directories(at);
  EXPECT(w.now().state == OwnFile::kGone);
  // A small file, one of a sample's size and an empty one.
  for (const size_t n : {size_t{10}, size_t{65536}, size_t{65537}, size_t{131072}, size_t{0}}) {
    const fs::path little = w.mine / ("small" + std::to_string(n));
    put(little, dump().substr(0, n));
    EXPECT(w.keep(little) && w.now().state == OwnFile::kReady);
  }
  // A name in other letters, and (not on Windows) one with a line's end and a backslash.
  const fs::path named = w.mine / fs::u8path("Pok\xC3\xA9mon \xE3\x82\xBC\xE3\x83\xAB.dump");
  std::string narrow;
  try {
    narrow = named.string();
  } catch (...) {
  }
  if (!narrow.empty()) {
    put(named, dump());
    EXPECT(w.keep(narrow) && w.now().state == OwnFile::kReady && w.now().path == narrow);
  }
#if !defined(_WIN32)
  put(w.mine / "a\nb\\n=c.dump", dump());
  EXPECT(w.keep(w.mine / "a\nb\\n=c.dump") && w.now().state == OwnFile::kReady && w.now().path == (w.mine / "a\nb\\n=c.dump").string());
  if (geteuid() != 0) {  // there, but not readable
    fs::permissions(w.mine / "a\nb\\n=c.dump", fs::perms::none);
    f = w.now();
    fs::permissions(w.mine / "a\nb\\n=c.dump", fs::perms::owner_all);
    EXPECT(f.state == OwnFile::kCantRead && has(f.words, "isn't allowed to read it"));
  }
#endif
  std::string why;
  EXPECT(!rekit::remember_own_file(w.user.string(), (w.mine / "none").string(), &why) && !why.empty());
  rekit::forget_own_file(w.user.string());
  EXPECT(w.now().state == OwnFile::kNone && read(narrow.empty() ? w.mine / "small10" : named).size() >= 10);
}

// On a drive: unplugged and back, back under another name or letter, and another drive under its name.
TEST(own_file_on_a_drive) {
  World w("drive");
  const fs::path stick = w.drives / "STICK", at = stick / "games" / "game.dump";
  put(at, dump()), fs::create_directories(w.drives / "BACKUP");
  EXPECT(w.keep(at) && w.now().state == OwnFile::kReady);
  fs::rename(stick, w.root / "pocket");
  OwnFile f = w.now();
  EXPECT(f.state == OwnFile::kDriveAway && has(f.words, "the drive STICK") && has(f.words, at.string()) && f.path == at.string());
  fs::rename(w.root / "pocket", stick);
  f = w.now(OwnFileLook::kStatus);
  EXPECT(f.state == OwnFile::kReady && f.path == at.string());
  // Under another name: found by its place on the drive and its bytes. --status writes nothing down; a start does.
  fs::rename(stick, w.drives / "STICK 1");
  const std::string moved = (w.drives / "STICK 1" / "games" / "game.dump").string();
  f = w.now(OwnFileLook::kStatus);
  EXPECT(f.state == OwnFile::kReady && f.path == moved && rekit::own_file_path(w.user.string()) == at.string());
  EXPECT(w.now().path == moved && rekit::own_file_path(w.user.string()) == moved);
  // Away, and another drive has its old name with a dump of another game in the same place: never taken for it.
  fs::rename(w.drives / "STICK 1", w.root / "pocket");
  put(w.drives / "OTHER" / "games" / "game.dump", dump('J'));
  EXPECT(w.now().state == OwnFile::kDriveAway);
  // The drive is in and the file isn't on it: gone, not away.
  fs::rename(w.root / "pocket", w.drives / "STICK 1");
  fs::rename(moved, w.root / "elsewhere.dump");
  EXPECT(w.now().state == OwnFile::kGone);
}

// --status: the contract's files.in_place, missing with a note that says where it was, and an older game's answer.
TEST(own_file_in_the_status) {
  rekit::Status s, back;
  s.game = "dumped";
  rekit::own_file_status({}, &s);
  EXPECT(s.state == rekit::Status::kMissing && s.notes.empty() && !has(rekit::status_json(s), "in_place"));
  OwnFile f;
  f.state = OwnFile::kReady, f.path = "/mine/game.dump";
  rekit::own_file_status(f, &s);
  const std::string json = rekit::status_json(s);
  std::printf("  %s\n", json.c_str());
  EXPECT(has(json, "\"files\": {\"state\": \"ready\", \"where\": \"/mine/game.dump\", \"in_place\": true}"));
  EXPECT(rekit::parse_status(json, &back) && back.in_place && back.where == f.path && back.state == rekit::Status::kReady);
  s.notes = {"No music."}, s.notes_once = 1;
  f.state = OwnFile::kGone, f.words = "It was at /mine/game.dump.";
  rekit::own_file_status(f, &s);
  EXPECT(rekit::parse_status(rekit::status_json(s), &back) && !back.in_place && back.where.empty() && back.state == rekit::Status::kMissing);
  EXPECT(back.notes.size() == 2 && back.notes.back() == f.words && back.notes_once == 1);
  EXPECT(rekit::parse_status("{\"kit\": 1, \"files\": {\"state\": \"ready\", \"where\": \"/x\"}}", &back) && !back.in_place);
}

// The launcher's way, from nothing to ready on a file that stays where it is.
TEST(own_file_served_from_nothing_to_ready) {
  World w("served");
  const Game g = w.game();
  const fs::path at = w.mine / "game.dump";
  put(at, dump()), put(w.mine / "japan.dump", dump('J'));  // another beside it: the picked one is taken
  World::Served s = w.ask(g, {"--look", at.string()});
  EXPECT(s.last.ok && s.last.in_place && s.last.where == at.string() && s.last.into.empty() && s.r.install_dir == at.string());
  EXPECT(has(s.last.words, "read where it is") && has(s.last.words, "Keep it there") && !has(s.last.words, "deleted"));
  EXPECT(w.now().state == OwnFile::kReady && w.now().path == at.string());  // in use from the look on
  rekit::forget_own_file(w.user.string());
  s = w.ask(g, {"--install", at.string()});
  std::printf("  %s\n", s.last.summary.c_str());
  EXPECT(s.last.ok && s.last.where == at.string() && s.r.install_dir == at.string() && w.installs == 0 && !w.copied());
  EXPECT(has(s.last.summary, "read where it is") && !has(s.last.summary, "deleted") && w.now().state == OwnFile::kReady);
  EXPECT(has(w.ask(g, {"--describe"}).last.find_words, "keep it there") && !has(w.ask(g, {"--describe"}).last.find_words, "is copied"));
  // Moved away and back: the search gives it again only while it is there.
  EXPECT(w.ask(g, {"--search"}).last.path == at.string());
  fs::rename(at, w.mine / "x");
  EXPECT(w.ask(g, {"--search"}).last.path.empty());
  fs::rename(w.mine / "x", at);
  // A second setup with another file: the first is left alone.
  s = w.ask(g, {"--install", (w.mine / "japan.dump").string()});
  EXPECT(s.last.ok && w.now().path == (w.mine / "japan.dump").string() && read(at) == dump());
  // A folder holding one: that file.
  put(w.root / "folder" / "sub" / "one.dump", dump());
  s = w.ask(g, {"--look", (w.root / "folder").string()});
  EXPECT(s.last.in_place && s.last.where == (w.root / "folder" / "sub" / "one.dump").string());
  // A folder picked to copy into: copied, and no file remembered.
  s = w.ask(g, {"--install", at.string(), "--folder", (w.root / "Dumped Game").string()});
  EXPECT(s.last.ok && w.installs == 1 && s.last.where == (w.root / "Dumped Game" / "install").string());
  EXPECT(w.now().state == OwnFile::kNone && read(at) == dump() && read(w.mine / "japan.dump") == dump('J'));
  // The game's own rule says no: copied.
  Game no = g;
  no.in_place = [](const rekit::Found&) { return std::string(); };
  EXPECT(!w.ask(no, {"--look", at.string()}).last.in_place);
}

// Where the kit or the launcher deletes, a file is copied: a download's folder, the user folder, the program's.
TEST(own_file_never_in_place_where_files_are_cleared) {
  World w("cleared");
  const Game g = w.game();
  for (const fs::path& p : {w.root / "kit-download", w.root / "launcher-download", w.user / "roms", w.user / "install", w.root / "program"}) put(p / "game.dump", dump());
  put(w.root / "kit-download" / rekit::sdl::kOriginalMark, "x"), put(w.root / "launcher-download" / "rebuild-original-download.txt", "x");
  for (const fs::path& p : {w.root / "kit-download", w.root / "launcher-download", w.user / "roms", w.user / "install", w.root / "program"}) {
    const World::Served s = w.ask(g, {"--look", (p / "game.dump").string()});
    if (s.last.in_place) std::printf("  in place in %s\n", p.string().c_str());
    EXPECT(s.last.ok && !s.last.in_place && !s.last.into.empty());
  }
  EXPECT(w.now().state == OwnFile::kNone);
  rekit::Found f;
  f.kind = rekit::Found::kDisc, f.on_disk = true, f.path = (w.mine / "game.dump").string();
  put(f.path, dump());
  EXPECT(rekit::sdl::detail::in_place_dir(g, f, "", w.options()) == f.path);
  EXPECT(rekit::sdl::detail::in_place_dir(g, f, "", w.options(), true).empty());  // a download's
  for (std::string SetupOptions::*needed : {&SetupOptions::program_dir, &SetupOptions::user_folder}) {  // unknown: it can't tell, so it copies
    SetupOptions o = w.options();
    (o.*needed).clear();
    EXPECT(rekit::sdl::detail::in_place_dir(g, f, "", o).empty());
  }
  put(w.mine / "disc.cue", "FILE");
  f.path = (w.mine / "disc.cue").string();  // its tracks are other files
  EXPECT(rekit::sdl::detail::in_place_dir(g, f, "", w.options()).empty());
}

// A game that doesn't ask for it: copied, nothing remembered, today's words.
TEST(own_file_only_for_a_game_that_asks) {
  World w("not-asked");
  const Game g = w.game(false);
  put(w.mine / "game.dump", dump());
  const World::Served l = w.ask(g, {"--look", (w.mine / "game.dump").string()}), i = w.ask(g, {"--install", (w.mine / "game.dump").string()});
  EXPECT(l.last.ok && !l.last.in_place && l.last.into == (w.user / "install").string() && !has(l.last.words, "where it is"));
  EXPECT(i.last.ok && w.installs == 1 && i.last.where == l.last.into && i.last.summary == "Dumped Game is installed.");
  EXPECT(!fs::exists(w.user / rekit::kOwnFileName) && has(w.ask(g, {"--describe"}).last.find_words, "is copied into your user folder"));
}

// The dump picked is the one used, copied or read in place, with a better one beside it and one that isn't the game's
// (BT-208); a picked folder still gives its best.
TEST(setup_uses_the_dump_picked_not_its_folders_best) {
  World w("picked");
  put(w.mine / "a best.dump", dump()), put(w.mine / "japan.dump", dump('J')), put(w.mine / "photos.dump", "JUNK");
  const std::string japan = (w.mine / "japan.dump").string();
  for (const bool in_place : {false, true}) {
    const Game g = w.game(in_place);
    const auto used = [&] { return read(in_place ? fs::path(w.now().path) : w.user / "install" / "game.dump"); };
    World::Served s = w.ask(g, {"--install", japan});
    EXPECT(s.last.ok && s.last.path == japan && used() == dump('J'));
    s = w.ask(g, {"--install", w.mine.string()});
    EXPECT(s.last.ok && used() == dump());
    s = w.ask(g, {"--install", (w.mine / "photos.dump").string()});
    EXPECT(!s.last.ok && has(s.last.summary, "No copy of Dumped Game was found in photos.dump") && used() == dump());
    rekit::forget_own_file(w.user.string());
    const SetupResult r = w.screen(g, "next,press,next,next,press", w.mine / "japan.dump");
    EXPECT(r.exit == rekit::kSetupReady && used() == dump('J'));
  }
}

#if REKIT_HAVE_LIBARCHIVE
// One inside a .zip can't be read in place: unpacked as ever, and said.
TEST(own_file_in_an_archive_is_unpacked) {
  World w("archive");
  const Game g = w.game();
  put(w.mine / "game.zip", write_archive("zip", {{"game.dump", dump()}}));
  const World::Served l = w.ask(g, {"--look", (w.mine / "game.zip").string()}), i = w.ask(g, {"--install", (w.mine / "game.zip").string()});
  std::printf("  %s\n", l.last.words.c_str());
  EXPECT(l.last.ok && !l.last.in_place && l.last.into == (w.user / "install").string() && has(l.last.words, "inside an archive, so it is unpacked"));
  EXPECT(i.last.ok && w.installs == 1 && read(w.user / "install" / "game.dump") == "unpacked" && w.now().state == OwnFile::kNone);
  const SetupResult r = w.screen(g, "next,press,next,next,press", w.mine / "game.zip");
  EXPECT(r.exit == rekit::kSetupReady && r.install_dir == (w.user / "install").string() && w.installs == 2);
}
#endif

// The setup screen, from nothing to ready on a file that stays; COPY IT INSTEAD; and the file away at a later start.
TEST(own_file_setup_screen_from_nothing_to_ready) {
  World w("screen");
  const Game g = w.game();
  const fs::path stick = w.drives / "STICK", at = stick / "game.dump";
  put(at, dump());
  SetupResult r = w.screen(g, "next,press,next,next,press", at);
  EXPECT(r.exit == rekit::kSetupReady && r.install_dir == at.string() && w.installs == 0 && !w.copied() && w.now().path == at.string());
  EXPECT(w.said("PICK A FILE") && w.said("COPY IT INSTEAD") && w.said("game files read where they are, " + at.string()));
  // The drive away: the window opens on GAME FILES and says so, nothing taken by itself.
  fs::rename(stick, w.root / "pocket");
  r = w.screen(g, "");
  EXPECT(r.exit == rekit::kSetupCancelled && w.said("notice Your game file is on the drive STICK") && !w.said("window small") && w.now().state == OwnFile::kDriveAway);
  // Back under another name: a setup opened again takes it with no question.
  fs::rename(w.root / "pocket", w.drives / "STICK 1");
  r = w.screen(g, "");
  EXPECT(r.exit == rekit::kSetupReady && r.install_dir == (w.drives / "STICK 1" / "game.dump").string() && !w.said("notice"));
  // COPY IT INSTEAD: the file copied, and none remembered; the player's own stays.
  r = w.screen(g, "back", {});
  const fs::path plain = w.mine / "game.dump";
  put(plain, dump('J'));
  rekit::forget_own_file(w.user.string());
  r = w.screen(g, "next,press,next,next,next,press,next,next,press", plain);
  EXPECT(r.exit == rekit::kSetupReady && r.install_dir == (w.user / "install").string() && w.installs == 1);
  EXPECT(w.said("CHANGE FOLDER") && w.now().state == OwnFile::kNone && read(plain) == dump('J'));
}

// The pictures for a review (REKIT_OWN_FILE_SHOTS=<folder>).
TEST(own_file_review_shots) {
  const char* to = std::getenv("REKIT_OWN_FILE_SHOTS");
  if (!to || !*to) return;
  World w("shots");
  const Game g = w.game();
  const fs::path stick = w.drives / "STICK", at = stick / "Games" / "Dumped Game (USA).dump";
  put(at, dump()), put(w.mine / "game.zip", "x");
  w.screen(g, "next,press", at, std::string(to) + "/confirm.bmp");
  EXPECT(w.keep(at));
  fs::rename(stick, w.root / "pocket");
  w.screen(g, "", {}, std::string(to) + "/away.bmp");
#if REKIT_HAVE_LIBARCHIVE
  rekit::forget_own_file(w.user.string());
  put(w.mine / "game.zip", write_archive("zip", {{"game.dump", dump()}}));
  w.screen(g, "next,press", w.mine / "game.zip", std::string(to) + "/archive.bmp");
#endif
}
