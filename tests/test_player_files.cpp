// The player's own files through every stop of a Mac app's update, of setting the original files up again and of their
// removal (BT-193; DESIGN.md, The player's files). A stop is a throw out of disk_step, called before each change on
// disk: nothing after it runs, as a process stopped there.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "../src/sdl/setup_ops.h"
#include "check.h"
#include "rekit/files.h"
#include "rekit/game_folder.h"
#include "rekit/manifest.h"
#include "rekit/player_files.h"
#include "rekit/program_record.h"
#include "rekit/sdl/setup_serve.h"
#include "rekit/update.h"
#include "update_world.h"
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <unistd.h>
#endif

namespace {
namespace fs = std::filesystem;
using Files = std::map<std::string, std::string>;  // relative path, contents
using update_world::put;
using update_world::read;

void put_all(const fs::path& d, const Files& files) {
  for (const auto& [p, text] : files) put(d / p, text);
}
Files tree(const fs::path& d) {
  Files out;
  std::error_code ec;
  for (auto it = fs::recursive_directory_iterator(d, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
    if (!it->is_directory(ec)) out[it->path().lexically_relative(d).generic_string()] = read(it->path());
  return out;
}
void show(const std::string& what, const fs::path& d) {
  std::printf("  %s:\n", what.c_str());
  for (const auto& [p, text] : tree(d)) std::printf("    %s = %.50s\n", p.c_str(), text.substr(0, text.find('\n')).c_str());
}
bool has_all(const fs::path& d, const Files& want) {
  for (const auto& [p, text] : want)
    if (!fs::is_regular_file(d / p) || read(d / p) != text) return false;
  return true;
}
bool has_none(const fs::path& d, const Files& no, const Files& but = {}) {
  for (const auto& [p, text] : no)
    if (!but.count(p) && fs::exists(d / p)) return false;
  return true;
}
// How many files under `d` hold each text of `want`: every one of the player's, once.
bool each_once(const fs::path& d, const Files& want) {
  std::map<std::string, int> seen;
  for (const auto& [p, text] : tree(d)) ++seen[text];
  for (const auto& [p, text] : want)
    if (seen[text] != 1) return false;
  return true;
}

struct Stopped {};
int steps = 0, stop_at = -1, fail_from = -1, fail_to = -2;
bool no_exchange = false;
bool on_step(const char* what, const std::string&) {
  const int n = steps++;
  if (n == stop_at) throw Stopped{};
  return (n < fail_from || n > fail_to) && !(no_exchange && std::string(what) == "exchange");
}
// `what` run with a stop before change `stop`, or changes `from` to `to` failing; the number of changes it came to.
int run(const std::function<void()>& what, int stop, int from = -1, int to = -2) {
  steps = 0, stop_at = stop, fail_from = from, fail_to = to;
  rekit::disk_step = on_step;
  try {
    what();
  } catch (const Stopped&) {
  }
  rekit::disk_step = nullptr;
  return steps;
}

fs::path base(const char* name) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / "player-files" / name;
  std::error_code ec;
  fs::remove_all(d, ec);
  fs::create_directories(d, ec);
  return d;
}

// --- The Mac app.
const char* const kMarker = "Contents/MacOS/demo";
std::string seal_of(const std::vector<std::string>& names) {
  std::string s = "<plist><dict><key>files2</key><dict>";
  for (const std::string& n : names) s += "<key>" + n + "</key><dict/>";
  return s + "</dict></dict></plist>";
}
const Files kOldApp{{"Contents/MacOS/demo", "old program"}, {"Contents/Info.plist", "old plist"}, {"Contents/Resources/a.txt", "old a"},
                    {"Contents/Resources/only old.txt", "old only"}, {"Contents/_CodeSignature/CodeResources", seal_of({"Resources/a.txt", "Resources/only old.txt"})}};
const Files kNewApp{{"Contents/MacOS/demo", "new program"}, {"Contents/Info.plist", "new plist"}, {"Contents/Resources/a.txt", "new a"},
                    {"Contents/Resources/b/new.txt", "new only"}, {"Contents/_CodeSignature/CodeResources", seal_of({"Resources/a.txt", "Resources/b/new.txt"})}};
const Files kInApp{{"Contents/Resources/my mod.txt", "my mod"}, {"Contents/MacOS/notes.txt", "my notes"}, {"Contents/Mods/one/map.dat", "my map"}};

// --- The original game's files.
const char* const kSetupMark = "demo-install.txt";
const Files kOldGame{{"DEMO.EXE", "exe"}, {"DATA/MAP.DAT", "map 1"}, {"DATA/ONLYOLD.DAT", "only the old one's"}};
const Files kNewGame{{"DEMO.EXE", "exe"}, {"DATA/MAP.DAT", "map 2"}, {"DATA/SUB/NEW.DAT", "only the new one's"}, {"README.TXT", "the new copy's"}};
// A mod's folder, a file in the game's folder, one at the top.
const Files kMods{{"DATA/patch.dll", "my patch"}, {"mods/big/map.dat", "my big map"}, {"scores.txt", "my scores"}};

enum class List { kWhole, kNone };
void old_install(const fs::path& out, List list = List::kWhole, const Files& player = kMods) {
  std::error_code ec;
  fs::remove_all(out.parent_path(), ec);
  put_all(out, kOldGame), put(out / kSetupMark, "made by the setup");
  std::string why;
  if (list == List::kWhole) EXPECT(rekit::write_manifest(out.string(), {}, nullptr, &why));
  put_all(out, player);
}
bool old_whole(const fs::path& out) { return has_all(out, kOldGame) && has_none(out, kNewGame, kOldGame) && fs::exists(out / kSetupMark); }
bool new_whole(const fs::path& out) { return has_all(out, kNewGame) && has_none(out, kOldGame, kNewGame) && fs::exists(out / kSetupMark); }
bool no_fill_names(const fs::path& out) {
  for (const fs::path& n : {out / rekit::kFillStage, out / rekit::kFillOld, out / rekit::kFillMark, fs::path(out.string() + ".new"), fs::path(out.string() + ".old")})
    if (fs::exists(n)) return false;
  return true;
}
bool lists_none_of(const fs::path& out, const Files& player) {
  const std::string list = read(out / rekit::kFilesManifest);
  for (const auto& [p, text] : player)
    if (list.find("  " + p + "\n") != std::string::npos || list.find(" *" + p + "\n") != std::string::npos) return false;
  return list.find("kept files") == std::string::npos && list.find(rekit::kPlayerList) == std::string::npos;
}

// A game whose setup puts its files together and in place as every game's does (stage_folder, put_in_folder), or as the
// older ones did (`beside`: swap_in_folder).
rekit::sdl::Game demo(bool beside) {
  rekit::sdl::Game g;
  g.id = "demo", g.title = "Demo Game", g.folder_key = "demo", g.folder_name = "Demo Game", g.program = "DEMO.EXE";
  g.rules.clues.push_back({rekit::Clue::kInstall, "readme.txt", 1u << 20, [](const std::vector<uint8_t>&) {
                             rekit::Identity id;
                             id.game = "demo", id.version = "2", id.rank = 5;
                             return id;
                           }});
  g.rules.programs = {"demo.exe"};
  g.install = [beside](const rekit::Found& f, const std::string& out, const std::string&, const rekit::sdl::ProgressFn&) {
    rekit::sdl::InstallResult r;
    std::error_code ec;
    const std::string stage = beside ? out + ".new" : rekit::stage_folder(out);
    fs::remove_all(stage, ec);
    const rekit::CopyResult c = rekit::copy_folder(f.path, stage);
    if (!c.ok) return r.summary = c.error, r;
    put(fs::path(stage) / kSetupMark, "made by the setup");
    ec.clear();
    r.ok = beside ? rekit::swap_in_folder(stage, out, kSetupMark, ec) : rekit::put_in_folder(stage, out, kSetupMark, ec);
    r.summary = r.ok ? "Demo Game is installed." : ec.message();
    if (!r.ok) fs::remove_all(stage, ec);
    return r;
  };
  return g;
}
}  // namespace

// A Mac app's own update (swap_in with `kept`): stopped before every change and started again, the app is whole, the
// player's files are in "kept files" and nothing is left beside it; the same where the disk can't exchange (the whole
// folder moves), and with each change failing.
TEST(player_files_in_a_mac_app_stay_through_its_update) {
  const fs::path dir = base("app"), app = dir / "Demo.app", fresh = dir / "dl" / "Demo.app", kept = dir / "kept files" / "Demo app";
  std::error_code ec;
  std::string error;
  bool ok = false;
  put_all(fresh, kNewApp);
  const auto lay = [&] {
    for (const char* n : {"Demo.app", "Demo.app.new", "Demo.app.old", "kept files"}) fs::remove_all(dir / n, ec);
    put_all(app, kOldApp), put_all(app, kInApp);
  };
  const auto update = [&] { ok = rekit::swap_in(fresh.string(), app.string(), kMarker, &error, {}, dir.string()); };
  const auto whole = [&](const fs::path& a) { return (has_all(a, kOldApp) && has_none(a, kNewApp, kOldApp)) || (has_all(a, kNewApp) && has_none(a, kOldApp, kNewApp)); };
  const auto done = [&] {
    return ok && has_all(app, kNewApp) && has_none(app, kOldApp, kNewApp) && has_none(app, kInApp) && has_all(kept, kInApp) && each_once(dir, kInApp) &&
           !fs::exists(dir / "Demo.app.new") && !fs::exists(dir / "Demo.app.old");
  };
  for (const bool moves : {false, true}) {
    no_exchange = moves;
    lay();
    const int all = run(update, -1);
    if (!done()) show(error, dir);
    EXPECT(all > 10 && done());
    int bad = 0;
    for (int k = 0; k < all && bad < 3; ++k) {
      lay();
      run(update, k);
      // Between the two moves the old app is whole at .old, and the next update starts from it.
      const bool now = (whole(app) || (moves && !fs::exists(app) && whole(dir / "Demo.app.old"))) && each_once(dir, kInApp);
      run(update, -1);
      if (!now || !done()) ++bad, show("stopped at " + std::to_string(k) + (now ? "" : ": not whole then"), dir);
    }
    for (const bool alone : {true, false})
      for (int k = 0; k < all && bad < 3; ++k) {
        lay();
        run(update, -1, k, alone ? k : 1 << 30);
        const bool now = whole(app) && each_once(dir, kInApp);
        run(update, -1);
        if (!now || !done()) ++bad, show("failing at " + std::to_string(k), dir);
      }
    EXPECT(bad == 0);
    std::printf("a Mac app's update%s: %d changes\n", moves ? ", whole folders moved" : "", all);
  }
  no_exchange = false;
  // A copy with no "kept" folder told (the launcher's own update) is replaced as before; one that isn't ours stops it.
  lay();
  put(dir / "Demo.app.new" / "theirs.txt", "not ours");
  EXPECT(!rekit::swap_in(fresh.string(), app.string(), kMarker, &error, {}, dir.string()) && has_all(app, kOldApp) && read(dir / "Demo.app.new/theirs.txt") == "not ours");
}

#if defined(__APPLE__)
// The same on UPDATE NOW's own path: a disk image attached, its app put in place, the player's file kept beside the app in
// the game's own folder, else in the user folder, and said in the update log.
TEST(player_files_in_a_mac_app_stay_through_update_now) {
  update_world::Env env;
  env.set("RE_KIT_TEST", nullptr);
  const fs::path dir = base("dmg"), fresh = dir / "image" / "Demo Game" / "Demo.app", image = dir / "Demo.dmg";
  std::error_code ec;
  // Its program under this test's own name: UPDATE NOW takes the app's program to be the one running.
  const auto as_this = [](Files f) {
    f["Contents/MacOS/" + fs::path(rekit::self_path()).filename().string()] = f[kMarker];
    f.erase(kMarker);
    return f;
  };
  const Files old_app = as_this(kOldApp), new_app = as_this(kNewApp);
  put_all(fresh, new_app);
  const std::string make = "/usr/bin/hdiutil create -quiet -ov -fs HFS+ -format UDZO -volname Demo -srcfolder '" + (dir / "image").string() + "' '" + image.string() + "'";
  EXPECT(std::system(make.c_str()) == 0);
  char temp[] = "/tmp/rekit-player-files-XXXXXX";  // a disk image isn't attached on an outside drive, where this build may be
  EXPECT(mkdtemp(temp) != nullptr);
  for (const bool own_folder : {true, false}) {
    update_world::World w(own_folder ? "dmg-own" : "dmg-user", "Demo-{tag}-mac.dmg", read(image));
    const fs::path games = w.root / "games" / "Demo Game", app = games / "Demo.app", user = w.root / "user";
    put_all(app, old_app), put_all(app, kInApp), put(user / "saves" / "one.sav", "progress");
    if (own_folder) put(games / rekit::kGameFolderMark, "game=demo\n");
    w.src.target = app.string(), w.src.temp = temp;
    std::string counts, error, file;
    bool github = false, cancelled = false;
    const rekit::UpdateCheck c = rekit::sdl::check_update(w.src, &counts, nullptr);
    const std::string dl = rekit::sdl::update_dir(w.src.temp, "demo", &error);
    EXPECT(rekit::sdl::download_update(w.src, c, dl, nullptr, &file, &github, &error, &cancelled));
    const rekit::sdl::UpdateInstall r = rekit::sdl::install_update(w.src, rekit::InstallKind::kMacApp, user.string(), file, github, c.tag, counts);
    const fs::path in = own_folder ? games : user;
    if (!r.quit || !has_all(in / "kept files" / "Demo app", kInApp)) show(r.words, w.root);
    EXPECT(r.quit && has_all(app, new_app) && has_none(app, old_app, new_app) && has_none(app, kInApp));
    EXPECT(has_all(in / "kept files" / "Demo app", kInApp) && each_once(w.root, kInApp) && !fs::exists(games / "Demo.app.new"));
    std::string log;
    for (const auto& [p, text] : tree(user))
      if (p.find('/') == std::string::npos) log += text;
    EXPECT(log.find("3 files in the app that are not the game's are kept in") != std::string::npos);
  }
  fs::remove_all(temp, ec);
}

// A launcher's copy asked to uninstall itself (--uninstall): the app goes, what the player put in it is in the game's
// folder's "kept files"; stopped before every change and asked again, and with each change failing.
TEST(player_files_in_a_mac_app_stay_when_it_uninstalls_itself) {
  update_world::Env env;
  env.set("RE_KIT_TEST", nullptr);
  update_world::World w("uninstall-app", "Demo-{tag}-mac.dmg", "unused");
  const fs::path folder = w.root / "games" / "Demo Game", app = folder / "Demo.app", kept = folder / "kept files" / "Demo app";
  Files old_app = kOldApp;
  const std::string program = "Contents/MacOS/" + fs::path(rekit::self_path()).filename().string();
  old_app[program] = old_app[kMarker], old_app.erase(kMarker);
  std::error_code ec;
  const auto lay = [&] {
    fs::remove_all(folder, ec);
    put_all(app, old_app), put_all(app, kInApp), put(folder / rekit::kInstalledMark, "game=demo\n"), put(folder / "notes.txt", "beside it");
  };
  w.src.target = app.string(), w.src.marker = program;
  std::string helper, why;
  bool ok = false;
  const auto uninstall = [&] { ok = rekit::sdl::uninstall_copy(w.src, rekit::InstallKind::kMacApp, (w.root / "user").string(), false, &helper, &why); };
  const auto done = [&] { return ok && !fs::exists(app) && !fs::exists(folder / rekit::kInstalledMark) && has_all(kept, kInApp) && tree(folder).size() == kInApp.size() + 1; };
  lay();
  const int all = run(uninstall, -1);
  if (!done()) show(why, folder);
  EXPECT(all > 10 && done());
  int bad = 0;
  for (const int way : {0, 1, 2})  // stopped; failing alone; with all after it
    for (int k = 0; k < all && bad < 3; ++k) {
      lay();
      if (way == 0) run(uninstall, k);
      else run(uninstall, -1, k, way == 1 ? k : 1 << 30);
      // Not all gone: said, and its record stays, so it can be asked again.
      const bool now = each_once(folder, kInApp) && fs::exists(app) && fs::exists(folder / rekit::kInstalledMark) && (way == 0 || !ok);
      run(uninstall, -1);
      if (!now || !done()) ++bad, show("uninstall, way " + std::to_string(way) + " at " + std::to_string(k), folder);
    }
  EXPECT(bad == 0);
  std::printf("a Mac app uninstalls itself: %d changes\n", all);
}
#endif

// Setting the original files up again (--install, as the launcher asks a game): stopped before every change, then the
// next start's finish_fill and the setup once more, the game's files are the old copy or the new one whole and each of
// the player's is there once, back in its own place; with each change failing too.
TEST(player_files_in_install_stay_when_it_is_set_up_again) {
  const fs::path dir = base("again"), user = dir / "user", out = user / "install", copy = dir / "copy";
  put_all(copy, kNewGame);
  std::error_code ec;
  rekit::sdl::SetupResult r;
  for (const bool beside : {false, true}) {
    const rekit::sdl::Game g = demo(beside);
    rekit::sdl::SetupOptions o;
    o.user_folder = user.string(), o.default_out = out.string();
    const auto setup = [&] { r = rekit::sdl::serve_setup(g, o, {"--install", copy.string()}); };
    const auto done = [&](bool own) {
      return r.exit == rekit::kSetupReady && new_whole(out) && each_once(user, kMods) && (!own || has_all(out, kMods)) && no_fill_names(out) &&
             lists_none_of(out, kMods) && rekit::check_files(out.string(), {}, nullptr).ok();
    };
    old_install(out);
    const int all = run(setup, -1);
    if (!done(true)) show("set up again", user);
    EXPECT(all > 10 && done(true) && !fs::exists(out / "kept files"));
    run(setup, -1);  // and once more: still the player's
    EXPECT(done(true) && !fs::exists(out / "kept files"));
    int bad = 0;
    for (int k = 0; k < all && bad < 3; ++k) {
      old_install(out);
      run(setup, k);
      bool now = each_once(user, kMods);
      if (!beside) rekit::finish_fill(out.string()), now = now && (old_whole(out) || new_whole(out)) && !rekit::filling(out.string());
      else now = now && (old_whole(out) || new_whole(out) || (!fs::exists(out) && old_whole(out.string() + ".old")));
      run(setup, -1);
      if (!now || !done(false)) ++bad, show((beside ? "beside, stopped at " : "stopped at ") + std::to_string(k) + (now ? "" : ": not whole then"), user);
    }
    for (const bool alone : {true, false})
      for (int k = 0; k < all && bad < 3; ++k) {
        old_install(out);
        run(setup, -1, k, alone ? k : 1 << 30);
        const bool now = each_once(user, kMods) && (rekit::filling(out.string()) || old_whole(out) || new_whole(out) || old_whole(out.string() + ".old"));
        rekit::finish_fill(out.string());
        // With every later change failing the undo fails too: the old copy is whole again, beside what of the new went in.
        const bool then = old_whole(out) || new_whole(out) || old_whole(out.string() + ".old") || (!alone && has_all(out, kOldGame));
        run(setup, -1);
        if (!now || !then || !done(false)) ++bad, show("failing at " + std::to_string(k) + (now && then ? "" : ": not whole then"), user);
      }
    EXPECT(bad == 0);
    std::printf("set up again%s: %d changes\n", beside ? ", swapped beside" : "", all);
    // A game file the player's mod changed, and a name the new copy has too: both kept in "kept files", and said.
    old_install(out);
    put(out / "DATA/MAP.DAT", "my map"), put(out / "README.TXT", "my readme");
    run(setup, -1);
    EXPECT(done(true) && read(out / "kept files/DATA/MAP.DAT") == "my map" && read(out / "kept files/README.TXT") == "my readme");
    // No list (a setup from before there was one): what differs from the new copy is kept, nothing lost.
    old_install(out, List::kNone);
    run(setup, -1);
    EXPECT(done(false) && has_all(out / "kept files", kMods) && read(out / "kept files/DATA/ONLYOLD.DAT") == "only the old one's" && !fs::exists(out / "kept files/DEMO.EXE"));
  }
  if (!check::failures) fs::remove_all(dir, ec);
}

// A list CHECK MY FILES made later, of whatever was in install, a mod with it: it still checks, but says of no file that it
// is the game's. The removal is refused, a second setup (stopped before every change) keeps every file that differs from
// the new copy; one with no mark, from before there was one, is told by its time.
TEST(player_files_in_install_stay_where_the_list_was_made_later) {
  const fs::path dir = base("later"), user = dir / "user", out = user / "install", copy = dir / "copy";
  put_all(copy, kNewGame);
  std::error_code ec;
  std::string why;
  int count = 0;
  rekit::sdl::SetupResult r;
  const rekit::sdl::Game g = demo(false);
  rekit::sdl::SetupOptions o;
  o.user_folder = user.string(), o.default_out = out.string();
  const auto setup = [&] { r = rekit::sdl::serve_setup(g, o, {"--install", copy.string()}); };
  for (const bool marked : {true, false}) {
    const auto lay = [&] {
      old_install(out, List::kNone);
      EXPECT(rekit::write_manifest(out.string(), {}, nullptr, &why));
      if (marked) put(out / rekit::kListMadeLater, "made by CHECK MY FILES up to BT-216\n");
      if (!marked) fs::last_write_time(out / kSetupMark, fs::last_write_time(out / rekit::kFilesManifest) - std::chrono::hours(2));
    };
    lay();
    const rekit::FilesCheck c = rekit::check_files(out.string(), {}, nullptr);
    EXPECT(c.ok() && c.checked == 7);  // the game's 4 with the setup's own, and the player's 3
    EXPECT(!rekit::install_files(out.string(), kSetupMark).listed);
    const Files before = tree(user);
    EXPECT(!rekit::remove_install(out.string(), kSetupMark, &count, &why) && why.find("no list") != std::string::npos && tree(user) == before);
    const int all = run(setup, -1);
    const auto done = [&] {
      return r.exit == rekit::kSetupReady && new_whole(out) && each_once(user, kMods) && has_all(out / "kept files", kMods) && no_fill_names(out) &&
             read(out / "kept files/DATA/ONLYOLD.DAT") == "only the old one's" && lists_none_of(out, kMods) && !rekit::list_made_later(out.string(), kSetupMark);
    };
    EXPECT(all > 10 && done());
    int bad = 0;
    for (int k = 0; k < all && bad < 3; ++k) {
      lay();
      run(setup, k), run(setup, -1);
      if (!done()) ++bad, show("a later list, stopped at " + std::to_string(k), user);
    }
    EXPECT(bad == 0);
    std::printf("a list made later%s: %d changes\n", marked ? "" : ", told by its time", all);
  }
  // A setup's own list, written right after its files: trusted, wherever the copy went.
  old_install(out);
  EXPECT(!rekit::list_made_later(out.string(), kSetupMark) && rekit::install_files(out.string(), kSetupMark).listed);
}

// The player's file and folder with names no Windows code page has: back in their places after a second setup and a
// third, never in the game's list, and in "kept files" once the game's files are removed.
TEST(player_files_in_install_stay_whatever_their_names) {
  const fs::path dir = base("names"), user = dir / "user", out = user / "install", copy = dir / "copy";
  const fs::path in = fs::path(u8"DATA") / fs::path(u8"\u5730\u56f3 \u041a\u0430\u0440\u0442\u0430") / fs::path(u8"\u2603 map.dat"), top = fs::path(u8"\u6210\u7ee9.txt");
  put_all(copy, kNewGame);
  std::error_code ec;
  std::string why;
  old_install(out);
  fs::create_directories((out / in).parent_path(), ec);
  std::ofstream(out / in, std::ios::binary) << "a map", std::ofstream(out / top, std::ios::binary) << "scores";
  const rekit::sdl::Game g = demo(false);
  rekit::sdl::SetupOptions o;
  o.user_folder = user.string(), o.default_out = out.string();
  for (int n = 0; n < 2; ++n) {
    const rekit::sdl::SetupResult r = rekit::sdl::serve_setup(g, o, {"--install", copy.string()});
    EXPECT(r.exit == rekit::kSetupReady && new_whole(out) && has_all(out, kMods));
    EXPECT(read(out / in) == "a map" && read(out / top) == "scores" && no_fill_names(out));
    std::vector<rekit::ManifestEntry> l;
    EXPECT(rekit::parse_manifest(read(out / rekit::kFilesManifest), &l) && l.size() == kNewGame.size() + 1);
  }
  EXPECT(rekit::install_files(out.string(), kSetupMark).others.size() == kMods.size() + 2);
  int count = 0;
  EXPECT(rekit::remove_install(out.string(), kSetupMark, &count, &why) && !fs::exists(out) && count == static_cast<int>(kMods.size()) + 2);
  EXPECT(read(user / "kept files" / "install" / in) == "a map" && read(user / "kept files" / "install" / top) == "scores");
}

#if defined(_WIN32)
namespace {
std::string rights(const fs::path& p) {  // the discretionary list, inherited marks and all
  PSECURITY_DESCRIPTOR sd = nullptr;
  LPSTR text = nullptr;
  std::string out;
  if (GetNamedSecurityInfoW(p.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr, nullptr, &sd) == ERROR_SUCCESS &&
      ConvertSecurityDescriptorToStringSecurityDescriptorA(sd, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &text, nullptr))
    out = text, LocalFree(text);
  if (sd) LocalFree(sd);
  return out;
}
bool users_modify(const fs::path& p) {  // the right every account gets from an all-users Setup's install
  const std::string r = rights(p);
  for (size_t at = 0; (at = r.find('(', at)) != std::string::npos; ++at) {
    const std::string ace = r.substr(at, r.find(')', at) - at);
    if (ace.rfind("(A;", 0) == 0 && ace.find("ID") != std::string::npos && ace.find("0x1301bf") != std::string::npos && ace.size() > 3 && ace.substr(ace.size() - 3) == ";BU") return true;
  }
  return false;
}
}  // namespace

// Windows: a file of the game's or the player's held open by another program during a second setup, in the two ways one
// can be (it can't move; it can, but goes only once closed). Nothing of the player's is lost, and with it closed the
// next setup leaves all as it should be.
TEST(player_files_in_install_stay_with_a_file_held_open) {
  const fs::path dir = base("held"), user = dir / "user", out = user / "install", copy = dir / "copy";
  put_all(copy, kNewGame);
  const rekit::sdl::Game g = demo(false);
  rekit::sdl::SetupOptions o;
  o.user_folder = user.string(), o.default_out = out.string();
  for (const char* file : {"DATA/MAP.DAT", "DATA/ONLYOLD.DAT", "DEMO.EXE", "DATA/patch.dll", "mods/big/map.dat"})
    for (const DWORD share : {DWORD(FILE_SHARE_READ), DWORD(FILE_SHARE_READ | FILE_SHARE_DELETE)}) {
      old_install(out);
      const HANDLE h = CreateFileW((out / file).c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
      EXPECT(h != INVALID_HANDLE_VALUE);
      const rekit::sdl::SetupResult r = rekit::sdl::serve_setup(g, o, {"--install", copy.string()});
      const bool ready = r.exit == rekit::kSetupReady;
      const bool now = each_once(user, kMods) && (ready ? new_whole(out) : old_whole(out) && has_all(out, kMods));
      if (!now) show(std::string(file) + (share & FILE_SHARE_DELETE ? ", can move: " : ", can't move: ") + r.error, user);
      EXPECT(now);
      std::printf("held open, %s, %s: %s\n", file, share & FILE_SHARE_DELETE ? "can move" : "can't move", ready ? "set up" : r.error.c_str());
      CloseHandle(h);
      const rekit::sdl::SetupResult again = rekit::sdl::serve_setup(g, o, {"--install", copy.string()});
      const bool after = again.exit == rekit::kSetupReady && new_whole(out) && has_all(out, kMods) && each_once(user, kMods) && no_fill_names(out) && lists_none_of(out, kMods);
      if (!after) show("after it was closed: " + again.error, user);
      EXPECT(after);
    }
}

// Windows: an all-users Setup's install, whose rights let every account change what is in it: the folder keeps them
// through a second setup, and the new copy's files, the player's given back and "kept files" have them too.
TEST(player_files_in_install_keep_an_all_users_folders_rights) {
  const fs::path dir = base("rights"), user = dir / "user", out = user / "install", copy = dir / "copy";
  put_all(copy, kNewGame);
  std::error_code ec;
  fs::create_directories(out, ec);
  PSECURITY_DESCRIPTOR sd = nullptr;
  EXPECT(ConvertStringSecurityDescriptorToSecurityDescriptorA("D:(A;OICI;0x1301bf;;;BU)(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FA;;;OW)", SDDL_REVISION_1, &sd, nullptr));
  PACL acl = nullptr;
  BOOL present = FALSE, by_default = FALSE;
  EXPECT(GetSecurityDescriptorDacl(sd, &present, &acl, &by_default) && present);
  std::wstring at = out.wstring();
  EXPECT(SetNamedSecurityInfoW(at.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr) == ERROR_SUCCESS);
  LocalFree(sd);
  const std::string before = rights(out);
  put_all(out, kOldGame), put(out / kSetupMark, "made by the setup");
  std::string why;
  EXPECT(rekit::write_manifest(out.string(), {}, nullptr, &why));
  put_all(out, kMods), put(out / "DATA/MAP.DAT", "my changed map");
  const rekit::sdl::Game g = demo(false);
  rekit::sdl::SetupOptions o;
  o.user_folder = user.string(), o.default_out = out.string();
  EXPECT(rekit::sdl::serve_setup(g, o, {"--install", copy.string()}).exit == rekit::kSetupReady && new_whole(out) && has_all(out, kMods));
  EXPECT(read(out / "kept files/DATA/MAP.DAT") == "my changed map");
  EXPECT(!before.empty() && rights(out) == before);
  for (const char* p : {"DATA", "DATA/MAP.DAT", "DATA/SUB/NEW.DAT", "README.TXT", "DATA/patch.dll", "mods/big", "kept files", "kept files/DATA/MAP.DAT", "rebuild-files.sha256", "demo-install.txt"}) {
    const bool has = users_modify(out / p);
    if (!has) std::printf("  %s: %s\n", p, rights(out / p).c_str());
    EXPECT(has);
  }
}
#endif

// The original files removed at the player's word (remove_install): stopped before every change and finished at the next
// start, only the game's go, and the player's are in "kept files" beside it; one with no list stays whole.
TEST(player_files_in_install_stay_when_it_is_removed) {
  const fs::path dir = base("removed"), user = dir / "user", out = user / "install", kept = user / "kept files" / "install";
  std::string why;
  int count = 0;
  bool ok = false;
  const auto remove = [&] { ok = rekit::remove_install(out.string(), kSetupMark, &count, &why); };
  const auto next_start = [&] { rekit::finish_install_removals(user.string(), kSetupMark); };
  const auto done = [&] { return !fs::exists(out) && has_all(kept, kMods) && tree(user).size() == kMods.size(); };
  old_install(out);
  const rekit::InstallFiles f = rekit::install_files(out.string(), kSetupMark);
  EXPECT(f.listed && f.others.size() == 3 && f.others[2] == "scores.txt");
  const int all = run(remove, -1);
  EXPECT(ok && count == 3 && all > 10 && done());
  int bad = 0;
  for (int k = 0; k < all && bad < 3; ++k) {
    old_install(out);
    run(remove, k);
    bool now = each_once(user, kMods) && (!fs::exists(out) || (old_whole(out) && has_all(out, kMods)));
    if (fs::exists(out)) now = now && k == 0, run(remove, -1);
    const int more = run(next_start, -1);
    if (!now || !done()) ++bad, show("removed, stopped at " + std::to_string(k), user);
    for (int m = 0; k && m < more && bad < 3; ++m) {
      old_install(out), run(remove, k), run(next_start, m), run(next_start, -1);
      if (!done()) ++bad, show("removed, stopped at " + std::to_string(k) + ", the next start at " + std::to_string(m), user);
    }
  }
  for (const bool alone : {true, false})
    for (int k = 0; k < all && bad < 3; ++k) {
      old_install(out);
      run(remove, -1, k, alone ? k : 1 << 30);
      const bool now = each_once(user, kMods) && (ok ? !fs::exists(out) : old_whole(out) && has_all(out, kMods));
      if (!ok) run(remove, -1);
      run(next_start, -1);
      if (!now || !done()) ++bad, show("removed, failing at " + std::to_string(k), user);
    }
  EXPECT(bad == 0);
  std::printf("install removed: %d changes\n", all);
  // A game file changed since is the player's too.
  old_install(out);
  put(out / "DATA/MAP.DAT", "my map");
  run(remove, -1);
  EXPECT(ok && count == 4 && read(kept / "DATA/MAP.DAT") == "my map" && !fs::exists(kept / "DEMO.EXE"));
  // No list: nothing says what is the game's, so nothing goes.
  old_install(out, List::kNone);
  const Files before = tree(user);
  run(remove, -1);
  EXPECT(!ok && tree(user) == before && why.find("no list") != std::string::npos && !rekit::install_files(out.string(), kSetupMark).listed);
}
