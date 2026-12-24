// The player's own files through every stop of a Mac app's update, of setting the original files up again and of their
// removal (BT-193; DESIGN.md, The player's files). A stop is a throw out of disk_step, called before each change on
// disk: nothing after it runs, as a process stopped there.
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
#if !defined(_WIN32)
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
