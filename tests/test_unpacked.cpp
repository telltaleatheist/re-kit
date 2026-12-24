// BT-238: the file endings a game names for the search, and an archive's entry unpacked once: kept from the look (or the
// search) to the install (rekit/sources.h, Found::unpacked), gone on every way out, a crash's at the next start.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../src/sdl/setup_ops.h"
#include "check.h"
#include "rekit/archive.h"
#include "rekit/search.h"
#include "rekit/sdl/pickers.h"
#include "rekit/sdl/setup_screen.h"
#include "rekit/sdl/setup_serve.h"
#include "rekit/sdl/update.h"
#include "rekit/sources.h"
#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"
#endif

namespace fs = std::filesystem;
using rekit::Found;
using rekit::sdl::Game;
using rekit::sdl::SetupOptions;
using rekit::sdl::SetupResult;

namespace {

fs::path fresh(const std::string& name) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / "unpacked" / name;
  fs::remove_all(d);
  fs::create_directories(d);
  return d;
}
void put(const fs::path& p, const std::string& bytes) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << bytes;
}
std::string read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
int copies(const fs::path& dir) {
  int n = 0;
  for (const auto& e : fs::directory_iterator(dir)) n += e.path().filename().string().rfind("rekit-dump-", 0) == 0;
  return n;
}

struct ProcessEnv {
  std::string name, was;
  bool had = false;
  static void raw(const std::string& n, const char* v) {
#if defined(_WIN32)
    _putenv_s(n.c_str(), v ? v : "");
#else
    if (v) setenv(n.c_str(), v, 1);
    else unsetenv(n.c_str());
#endif
  }
  ProcessEnv(const char* n, const std::string& v) : name(n) {
    if (const char* w = std::getenv(n)) was = w, had = true;
    raw(name, v.c_str());
  }
  ~ProcessEnv() { raw(name, had ? was.c_str() : nullptr); }
};
struct Env {
  std::vector<std::string> names;
  void set(const char* name, const std::string& value) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, value.c_str(), true);
    names.push_back(name);
  }
  ~Env() {
    for (const std::string& n : names) SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), n.c_str());
  }
};

// A file whose bytes begin "DEMO" is the game. `unpacks` counts the files made in `temp`.
rekit::SourceRules rules(const fs::path& temp, int* unpacks) {
  rekit::SourceRules r;
  r.reader_extensions = {".dump"};
  r.readers.push_back([](const std::string& path, const rekit::SourceRules&, Found* f, std::string*) {
    if (read(path).rfind("DEMO", 0) != 0) return false;
    return f->kind = Found::kDisc, f->game = "demo", f->version = "2", f->rank = 3, true;
  });
  r.temp_dir = temp.string(), r.temp_margin = 0;
  r.temp_random = [unpacks] { return static_cast<uint64_t>(++*unpacks); };
  return r;
}

std::vector<std::string> names(const std::vector<std::string>& paths) {
  std::vector<std::string> out;
  for (const std::string& p : paths) out.push_back(fs::path(p).filename().string());
  return out;
}

}  // namespace

TEST(search_a_game_names_the_endings_its_files_have) {
  const fs::path home = fresh("home"), dl = home / "Downloads";
  for (const char* n : {"cart.3ds", "Sub/Other.3DS", "a.cia", "notes.txt", "someone.zip", "known.zip", "x.iso", "x3ds"}) put(dl / n, "DEMO");
  using Names = std::vector<std::string>;
  rekit::SearchHints h;
  // A game that names none (every BattleTech game): images and known files, as ever.
  EXPECT(names(rekit::download_candidates(h, home.string())) == (Names{"x.iso"}));
  h.known_files = {{"known.zip", 0}};
  EXPECT(names(rekit::download_candidates(h, home.string())) == (Names{"known.zip"}));
  // Named ones after those (the known come first, BT-251), in any case, with the dot or without.
  h.endings = {".3DS", "cia"};
  EXPECT(names(rekit::download_candidates(h, home.string())) == (Names{"known.zip", "a.cia", "cart.3ds", "Other.3DS"}));
  // The setup's own search looks there for a game that names an ending and nothing else, and takes the file.
  ProcessEnv t("RE_KIT_TEST", "1"), at("REKIT_SEARCH_HOME", home.string());
  int unpacks = 0;
  Game g;
  g.id = "demo", g.rules = rules(home, &unpacks), g.rules.reader_extensions = {".3ds"};
  EXPECT(!rekit::sdl::detail::looks_in_downloads(g) && rekit::sdl::detail::search_copy(g, "").empty());
  g.hints.endings = {".3ds"};
  EXPECT(rekit::sdl::detail::looks_in_downloads(g));
  EXPECT(fs::path(rekit::sdl::detail::search_copy(g, "")).filename() == "cart.3ds" && unpacks == 0);
}

TEST(sources_what_a_crash_left_unpacked_is_cleared_and_nothing_else) {
  const fs::path tmp = fresh("crash");
  const std::string hex = "0123456789abcdef";
  put(tmp / ("rekit-dump-" + hex + ".dump"), "left");
  const std::vector<std::string> others = {"rekit-dump-notes.txt", "rekit-dump-" + hex, "rekit-dump-" + hex + "0.dump", "my-rekit-dump-" + hex + ".dump"};
  for (const std::string& n : others) put(tmp / n, "a player's");
  fs::create_directories(tmp / ("rekit-dump-" + hex + ".folder"));
#if !defined(_WIN32)
  put(tmp / "own.dump", "a player's");
  fs::create_symlink(tmp / "own.dump", tmp / "rekit-dump-1111111111111111.dump");
#endif
  EXPECT(rekit::clear_unpacked(tmp.string()) == 1 && !fs::exists(tmp / ("rekit-dump-" + hex + ".dump")));
  EXPECT(rekit::clear_unpacked(tmp.string()) == 0 && rekit::clear_unpacked((tmp / "nowhere").string()) == 0);
  for (const std::string& n : others) EXPECT(read(tmp / n) == "a player's");
  EXPECT(fs::is_directory(tmp / ("rekit-dump-" + hex + ".folder")));
#if !defined(_WIN32)
  EXPECT(fs::is_symlink(tmp / "rekit-dump-1111111111111111.dump") && read(tmp / "own.dump") == "a player's");
#endif
}

// A game's own start, with no setup in it: what a crash left in the system's temporary folder.
TEST(update_the_check_at_a_games_start_clears_what_a_crash_left_unpacked) {
  const fs::path tmp = fresh("start"), left = tmp / "rekit-dump-0123456789abcdef.dump";
  put(left, "left");
#if defined(_WIN32)
  ProcessEnv t("RE_KIT_TEST", "1"), a("TMP", tmp.string());
#else
  ProcessEnv t("RE_KIT_TEST", "1"), a("TMPDIR", tmp.string());
#endif
  rekit::sdl::UpdateSource src;
  src.recipe.repo = "demo", src.catalogs = {"file:///nowhere/none.json"}, src.keys = {"none"}, src.target = tmp.string(), src.marker = "none";
  { const rekit::sdl::StartUpdateCheck check(src, (tmp / "user").string()); }
  EXPECT(!fs::exists(left));
}

#if REKIT_HAVE_LIBARCHIVE
TEST(sources_an_unpacked_entry_stays_while_its_find_does) {
  const fs::path tmp = fresh("kept"), zip = fresh("kept-zip") / "game.zip";
  put(zip, write_archive("zip", {{"readme.txt", "hi"}, {"in/no.dump", "not it"}, {"in/game.dump", "DEMO v2"}}));
  int unpacks = 0;
  rekit::SourceRules r = rules(tmp, &unpacks);
  Found f = rekit::find_source(zip.string(), r);
  EXPECT(f.game == "demo" && !f.on_disk && f.unpacked && unpacks == 2 && copies(tmp) == 1);  // the wrong one gone at once
  if (!f.unpacked) return;
  const std::string at = f.unpacked->path();
  EXPECT(read(at) == "DEMO v2");
  EXPECT(rekit::clear_unpacked(tmp.string()) == 0 && read(at) == "DEMO v2");  // held: another program's start leaves it
  {
    const Found second = f;
    f = Found();
    EXPECT(read(at) == "DEMO v2" && second.unpacked);
  }
  EXPECT(copies(tmp) == 0);
  // Stopped part way: nothing left.
  int asked = 0;
  EXPECT(rekit::find_source(zip.string(), r, [&](double, const std::string&) { return ++asked < 3; }).cancelled && copies(tmp) == 0);
  // Room to look but none for a copy beside it: found, not kept.
  const auto used = [&] {
    uint64_t n = 0;
    for (const auto& e : fs::directory_iterator(tmp)) n += e.file_size();
    return n;
  };
  r.temp_space = [&] { return 7 + 6 - used(); };
  const Found tight = rekit::find_source(zip.string(), r);
  EXPECT(tight.game == "demo" && !tight.unpacked && tight.steps.size() == 1 && copies(tmp) == 0);
  // It can't be held (a virus scanner has it open): found all the same, not kept.
  r.temp_space = nullptr, r.temp_hold = [] { return false; };
  const Found loose = rekit::find_source(zip.string(), r);
  EXPECT(loose.game == "demo" && !loose.unpacked && loose.steps.size() == 1 && copies(tmp) == 0);
  r.temp_hold = nullptr;
  // A kept one makes way for the next entry's look.
  put(zip, write_archive("zip", {{"a.dump", "DEMO v2"}, {"b.dump", "DEMO longer"}}));
  r.temp_space = [&] { return 15 - used(); };
  const Found two = rekit::find_source(zip.string(), r);
  EXPECT(two.game == "demo" && two.steps[0].entry == "a.dump" && !two.unpacked && two.refused.empty() && copies(tmp) == 0);
  EXPECT(two.detail.find("not enough free space") == std::string::npos);
#if !defined(_WIN32)
  // A program that ends with a find in its hands: its file stays, and the next start's clearing takes it.
  r.temp_space = nullptr;
  const pid_t child = fork();
  if (child == 0) {
    const Found lost = rekit::find_source(zip.string(), r);
    _exit(lost.unpacked ? 0 : 1);
  }
  int status = -1;
  EXPECT(child > 0 && waitpid(child, &status, 0) == child && status == 0 && copies(tmp) == 1);
  EXPECT(rekit::clear_unpacked(tmp.string()) == 1 && copies(tmp) == 0);
#endif
}

namespace {
struct Setup {
  fs::path root, temp, zip;
  int unpacks = 0, installs = 0, at_confirm = -1, after = -1;
  std::string got;  // what the install read
  std::vector<std::string> log;
  Game g;
  SetupOptions o;
  explicit Setup(const std::string& name) : root(fresh(name)), temp(root / "temp"), zip(root / "home" / "Downloads" / "game.zip") {
    fs::create_directories(temp);
    put(zip, write_archive("zip", {{"game.dump", "DEMO v2"}}));
    put(temp / "rekit-dump-0123456789abcdef.dump", "a crash's");
    g.id = "demo", g.title = "Demo Game", g.folder_key = "demo", g.folder_name = "Demo Game";
    g.rules = rules(temp, &unpacks);
    g.hints.known_files = {{"game.zip", 0}};
    g.install = [this](const Found& f, const std::string& out, const std::string&, const rekit::sdl::ProgressFn& progress) {
      ++installs;
      rekit::sdl::InstallResult r;
      got = f.unpacked ? read(f.unpacked->path()) : "";
      if (fails) return r.summary = "Nothing was installed: the disk is full.", r;
      if (stops) {
        for (int i = 0; i < 500 && progress({"Copying", 0.5, ""}); ++i) SDL_Delay(10);
        return r.cancelled = true, r.summary = "Stopped. Nothing was changed.", r;
      }
      put(fs::path(out) / "game.dump", got);
      return r.ok = true, r.install_dir = out, r;
    };
    o.user_folder = (root / "user").string(), o.default_out = (root / "user" / "install").string(), o.hidden = true;
    o.log = [this](const std::string& l) {
      log.push_back(l);
      if (l.rfind("start: a copy found", 0) == 0 && changes) put(zip, write_archive("zip", {{"game.dump", "DEMO v3, longer"}}));
      if (l.rfind("screen confirm", 0) == 0) at_confirm = copies(temp);
      if (l.rfind("screen files", 0) == 0) after = copies(temp);
    };
  }
  bool fails = false, stops = false, changes = false;
  SetupResult run() {
    ProcessEnv t("RE_KIT_TEST", "1"), at("REKIT_SEARCH_HOME", (root / "home").string());
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    const auto keep = rekit::sdl::unattended();
    rekit::sdl::unattended() = [] { return true; };
    const SetupResult r = rekit::sdl::run_setup(g, rekit::sdl::Theme{}, o);
    rekit::sdl::unattended() = keep;
    std::printf("  %s: exit %d, %d unpacked, %d installs, %d left\n", root.filename().string().c_str(), r.exit, unpacks, installs, copies(temp));
    return r;
  }
};
}  // namespace

TEST(setup_screen_unpacks_an_archive_once_and_leaves_nothing) {
  {
    Setup s("installs");  // found by the search, looked at, installed: one file for all three
    Env env;
    env.set("REKIT_SETUP_FRAMES", "50");
    EXPECT(s.run().exit == rekit::kSetupReady && s.unpacks == 1 && s.installs == 1 && s.got == "DEMO v2" && copies(s.temp) == 0);
  }
  {
    Setup s("picked");  // a pick of the player's: looked at once
    Env env;
    env.set("REKIT_SETUP_FRAMES", "50"), env.set("REKIT_SETUP_GO", "1");
    s.o.look_first = s.zip.string();
    EXPECT(s.run().exit == rekit::kSetupReady && s.unpacks == 1 && s.got == "DEMO v2" && s.at_confirm == 1 && copies(s.temp) == 0);
  }
  {
    Setup s("changed");  // the archive written again after the search: looked at anew
    s.changes = true;
    Env env;
    env.set("REKIT_SETUP_FRAMES", "50");
    EXPECT(s.run().exit == rekit::kSetupReady && s.unpacks == 2 && s.got == "DEMO v3, longer" && copies(s.temp) == 0);
  }
  {
    Setup s("fails");
    s.fails = true;
    Env env;
    env.set("REKIT_SETUP_FRAMES", "3");
    EXPECT(s.run().exit == rekit::kSetupCancelled && s.unpacks == 1 && s.installs == 1 && s.after == 0 && copies(s.temp) == 0);
  }
  {
    Setup s("stopped");
    s.stops = true;
    Env env;
    env.set("REKIT_SETUP_FRAMES", "3"), env.set("REKIT_SETUP_NAV_INSTALL", "back");
    EXPECT(s.run().exit == rekit::kSetupCancelled && s.installs == 1 && s.after == 0 && copies(s.temp) == 0);
  }
  {
    Setup s("closed");  // the window closed on the find
    Env env;
    env.set("REKIT_SETUP_FRAMES", "3");
    s.o.look_first = s.zip.string();
    EXPECT(s.run().exit == rekit::kSetupCancelled && s.installs == 0 && s.at_confirm == 1 && copies(s.temp) == 0);
  }
  {
    Setup s("back");  // BACK on the find
    s.g.file_list.on = true;
    Env env;
    env.set("REKIT_SETUP_FRAMES", "3"), env.set("REKIT_SETUP_NAV", "back");
    s.o.look_first = s.zip.string();
    EXPECT(s.run().exit == rekit::kSetupCancelled && s.at_confirm == 1 && s.after == 0 && copies(s.temp) == 0);
  }
}

TEST(setup_serve_install_unpacks_an_archive_once_and_leaves_nothing) {
  Setup s("served");
  EXPECT(rekit::sdl::serve_setup(s.g, s.o, {"--install", s.zip.string()}).exit == rekit::kSetupReady);
  EXPECT(s.unpacks == 1 && s.got == "DEMO v2" && copies(s.temp) == 0);
  Setup l("served-look");
  EXPECT(rekit::sdl::serve_setup(l.g, l.o, {"--look", l.zip.string()}).exit == rekit::kSetupReady);
  EXPECT(l.unpacks == 1 && copies(l.temp) == 0);
}
#endif
