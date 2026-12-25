// Small updates (small_update.h, sdl_update.h): a made-up launcher's folder, its Chromium three small files.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "file_url.h"
#include "frontend/sdl/sdl_update.h"
#include "frontend/sdl/small_update.h"
#include "rekit/catalog.h"
#include "rekit/hash.h"
#include "upgrades/update/games.h"
#include "zip_maker.h"

namespace fs = std::filesystem;

namespace {
namespace u = upgrades::update;
namespace su = sdlfe::small_update;
using Files = std::vector<std::pair<std::string, std::string>>;

std::string read(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
void write(const fs::path& p, const std::string& text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary | std::ios::trunc) << text;
}
std::string u8(const fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}
std::string sum(const std::string& t) { return rekit::sha256_hex(reinterpret_cast<const uint8_t*>(t.data()), t.size()); }
void set(const char* name, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  value.empty() ? unsetenv(name) : setenv(name, value.c_str(), 1);
#endif
}

#if defined(_WIN32)
const std::string kProgram = "meadow.exe";
#else
const std::string kProgram = "meadow";
#endif
const std::string kFolder = "chromium-1.2.3/", kWhole = "Meadow-Launcher-v9.0.0-windows.zip", kSmall = "Meadow-Launcher-v9.0.0-windows.update";

// A copy, the next version's two packages and what the signed catalog says of them. `n`: its Chromium's own number, as a
// launcher asks once for each list.
struct World {
  fs::path root, here, pkg, dir, data;
  Files chromium, fresh;
  std::string list, whole_zip, small_zip;
  u::Release r;
  std::vector<std::string> urls;

  explicit World(const std::string& n) : root(fs::path(REKIT_TEST_TMP) / ("small-" + n)), here(root / fs::u8path("h\xC3\xA9re")), pkg(root / "pkg"), dir(root / "tmp"), data(root / "data") {
    sdlfe::stop_asking(false);  // an App that ended in an earlier test set it
    fs::remove_all(root);
    chromium = {{kFolder + "libcef.dll", "chromium " + n + std::string(200000, 'c')}, {kFolder + "locales/en-US.pak", "words"}, {kFolder + "resources.pak", "more"}};
    for (const auto& [p, t] : chromium) list += sum(t) + "  " + p + "\n", write(here / fs::u8path(p), t);
    write(here / kProgram, "old launcher"), write(here / "SDL3.dll", "old sdl"), write(here / fs::u8path(kFolder + "launcher-window.dll"), "old window");
    write(here / fs::u8path(kFolder + su::kList), list);
    fresh = {{kProgram, "new launcher"}, {"SDL3.dll", "new sdl"}, {kFolder + "launcher-window.dll", "new window"}, {kFolder + su::kList, list}};
    pack();
    fs::create_directories(dir), fs::create_directories(data);
    set("MEADOW_UPDATE_API", "file:///nowhere"), set("MEADOW_UPDATE_PORTABLE", u8(here));
  }
  ~World() {
    set("MEADOW_UPDATE_API", ""), set("MEADOW_UPDATE_PORTABLE", "");
  }
  void pack() {
    std::vector<zip_maker::File> few, all;
    for (const auto& [p, t] : fresh) few.push_back({"Meadow/" + p, t}), all.push_back({"Meadow/" + p, t});
    for (const auto& [p, t] : chromium) all.push_back({"Meadow/" + p, t});
    whole_zip = zip_maker::zip(all), small_zip = zip_maker::zip(few);
    write(pkg / kWhole, whole_zip), write(pkg / kSmall, small_zip);
    std::vector<std::pair<std::string, std::string>> lines;
    for (const Files* f : {&fresh, &chromium})
      for (const auto& [p, t] : *f) lines.emplace_back(p, sum(t) + "  " + p + "\n");
    std::sort(lines.begin(), lines.end());
    std::string tree;
    for (const auto& [p, l] : lines) tree += l;
    r = {};
    r.tag = "v9.0.0", r.next = "v9.0.0 x";
    rekit::ReleaseFile w{kWhole, file_url(pkg / kWhole), whole_zip.size(), sum(whole_zip)}, s{kSmall, file_url(pkg / kSmall), small_zip.size(), sum(small_zip)};
    w.small_file = {kSmall, sum(list), sum(tree)};
    r.assets = {w, s};
  }
  sdlfe::Downloaded get(const sdlfe::DownloadFn& f = nullptr) { return sdlfe::download_update(r, dir.string(), f, data.string()); }
  bool as_it_was() const { return read(here / kProgram) == "old launcher" && read(here / "SDL3.dll") == "old sdl" && read(here / fs::u8path(kFolder + "launcher-window.dll")) == "old window"; }
  bool nothing_left() const { return fs::is_empty(dir) && !fs::exists(data / "launcher-download"); }
};
}  // namespace

TEST(small_update_takes_the_small_package) {
  World w("good");
  EXPECT(sdlfe::self_size(w.r) == w.small_zip.size());
  uint64_t most = 0;
  const sdlfe::Downloaded d = w.get([&](double, uint64_t got, bool) { return most = std::max(most, got), true; });
  EXPECT(d.ok && read(fs::path(d.path)) == w.small_zip && most == w.small_zip.size() && w.as_it_was() && !fs::exists(w.dir / su::kJoined));
  EXPECT(d.words.find("oin") == std::string::npos && d.words.find("mall") == std::string::npos);
  const auto was = fs::last_write_time(w.here / fs::u8path(w.chromium[0].first));
  const sdlfe::Installed in = sdlfe::install_portable(d.path, u8(w.here));
  EXPECT(in.ok);
  for (const Files* f : {&w.fresh, &w.chromium})
    for (const auto& [p, t] : *f) EXPECT(read(w.here / fs::u8path(p)) == t);
  EXPECT(fs::last_write_time(w.here / fs::u8path(w.chromium[0].first)) == was);  // never touched
}

TEST(small_update_or_the_whole_one_in_the_same_try) {
  struct Case {
    const char* name;
    std::function<void(World&)> wrong;
    bool looks_fit;  // seen only once the files are read
  };
  const fs::path cef = fs::u8path(kFolder + "libcef.dll");
  const std::vector<Case> cases = {
      {"one byte of Chromium", [&](World& w) { std::string t = w.chromium[0].second; t[1000] ^= 1; write(w.here / cef, t); }, true},
      {"a file of it gone", [&](World& w) { fs::remove(w.here / cef); }, true},
      {"a file of the player's in its folder", [&](World& w) { write(w.here / fs::u8path(kFolder + "mine/notes.txt"), "mine"); }, true},
      {"another list", [&](World& w) { write(w.here / fs::u8path(kFolder + su::kList), w.list + "\n"); }, false},
      {"another kind of computer's", [&](World& w) { w.r.assets[0].small_file.keeps = sum("the other Mac's"); }, false},
      {"no list", [&](World& w) { fs::remove(w.here / fs::u8path(kFolder + su::kList)); }, false},
      {"the small file damaged", [&](World& w) { std::string t = w.small_zip; t[60] ^= 1; write(w.pkg / kSmall, t); }, true},
      {"the small file not there", [&](World& w) { fs::remove(w.pkg / kSmall); }, true},
      {"a small file that makes something else", [&](World& w) {
         const std::string t = zip_maker::zip({{"Meadow/" + kProgram, "another launcher"}});  // its own sum right
         write(w.pkg / kSmall, t), w.r.assets[1].size = t.size(), w.r.assets[1].sha256 = sum(t);
       }, true},
      {"a small file no one can unpack", [&](World& w) { const std::string t = "not a zip"; write(w.pkg / kSmall, t), w.r.assets[1].size = t.size(), w.r.assets[1].sha256 = sum(t); }, true},
  };
  int n = 0;
  for (const Case& c : cases) {
    std::printf("  %s\n", c.name);
    World w("wrong" + std::to_string(++n));
    c.wrong(w);
    EXPECT(sdlfe::self_size(w.r) == (c.looks_fit ? w.r.assets[1].size : w.whole_zip.size()));
    const sdlfe::Downloaded d = w.get();
    EXPECT(d.ok && read(fs::path(d.path)) == w.whole_zip && !fs::exists(w.dir / su::kJoined));
    EXPECT(w.as_it_was() && sdlfe::self_size(w.r) == w.whole_zip.size());
    EXPECT(d.words.find("oin") == std::string::npos && d.words.find("mall") == std::string::npos);
    EXPECT(sdlfe::install_portable(d.path, u8(w.here)).ok && read(w.here / kProgram) == "new launcher" && read(w.here / cef) == w.chromium[0].second);
  }
  EXPECT(read(fs::path(REKIT_TEST_TMP) / "small-wrong3" / fs::u8path("h\xC3\xA9re") / fs::u8path(kFolder + "mine/notes.txt")) == "mine");
}

// A small Setup that was started and isn't in (it refused, or was stopped): the whole one, for that release and that copy.
TEST(small_update_started_before_is_the_whole_one) {
  int n = 0;
  for (const char* what : {"this release, this copy", "another release", "another copy"}) {
    std::printf("  %s\n", what), ++n;
    World w("before" + std::to_string(n));
    fs::create_directories(w.data);
    write(w.data / sdlfe::kSmallStarted, std::string(n == 2 ? "v8.0.0" : "v9.0.0") + "\n" + (n == 3 ? "/elsewhere" : u8(w.here)) + "\n");
    const std::string& want = n == 1 ? w.whole_zip : w.small_zip;
    EXPECT(sdlfe::self_size(w.r, w.data.string()) == want.size());
    const sdlfe::Downloaded d = w.get();
    EXPECT(d.ok && read(fs::path(d.path)) == want && w.as_it_was());
  }
}

TEST(small_update_stopped_at_every_point) {
  int asks = 0;
  for (int stop_at = 1;; ++stop_at) {  // each time the launcher asks whether to go on, once "no"
    World w("stop" + std::to_string(stop_at));
    asks = 0;
    const sdlfe::Downloaded d = w.get([&](double, uint64_t, bool) { return ++asks != stop_at; });
    EXPECT(w.as_it_was() && !fs::exists(w.dir / su::kJoined));
    if (asks < stop_at) {
      EXPECT(d.ok && stop_at > 5);  // the list's files, the bytes, the check, the join
      break;
    }
    EXPECT(!d.ok && d.cancelled && fs::is_empty(w.dir));
    EXPECT(sdlfe::self_size(w.r) == w.small_zip.size());  // nothing wrong with it: small again
    const sdlfe::Downloaded again = w.get();
    EXPECT(again.ok && read(fs::path(again.path)) == w.small_zip);
    if (stop_at > 200) break;
  }
  World taken("taken");
  sdlfe::note_next(taken.r.next);
  int k = 0;
  const sdlfe::Downloaded d = taken.get([&](double, uint64_t, bool) { return ++k == 2 ? (sdlfe::note_next(""), true) : true; });
  EXPECT(!d.ok && !d.cancelled && d.words.find("taken back") != std::string::npos && taken.nothing_left() && taken.as_it_was());
  sdlfe::note_next(taken.r.next);
}

#if !defined(_WIN32) && !defined(__APPLE__)
namespace {
// An ELF head whose section table ends at 200, then a squashfs' superblock; `run` first of what is in it.
std::string appimage(const std::string& head, const std::string& run, const std::string& rest) {
  std::string s("\177ELF\2\1", 6);
  s.resize(200, '\0');
  s[0x28] = 72, s[0x3a] = 64, s[0x3c] = 2;
  return s + "hsqs" + head + std::string(92 - head.size(), '.') + run + rest;
}
}  // namespace

TEST(small_update_joins_an_appimage) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "small-appimage", target = root / "Meadow.AppImage", files = root / "mount", pkg = root / "pkg", dir = root / "tmp";
  int n = 0;
  for (const char* what : {"good", "the old one changed", "a small file that makes something else"}) {
    const bool good = n == 0;
    fs::remove_all(root);
    const std::string run = "chromium" + std::to_string(++n) + std::string(3000000, 'r'), list = sum(run) + "  " + std::to_string(run.size()) + "\n";
    const std::string was = appimage("old", run, "old files"), now = appimage("newer", run, "the new files"), few = now.substr(0, 296) + (n == 3 ? "the odd files" : "the new files");
    write(target, was), write(files / fs::u8path(kFolder + su::kList), list);
    const std::string whole = "Meadow-Launcher-v9.0.0-linux.AppImage", little = "Meadow-Launcher-v9.0.0-linux.update";
    write(pkg / whole, now), write(pkg / little, few), fs::create_directories(dir);
    u::Release r;
    r.tag = "v9.0.0", r.next = "v9.0.0 x";
    r.assets = {{whole, file_url(pkg / whole), now.size(), sum(now)}, {little, file_url(pkg / little), few.size(), sum(few)}};
    r.assets[0].small_file = {little, sum(list), ""};
    std::printf("  %s\n", what);
    if (n == 2) write(target, appimage("old", run.substr(1) + "x", "old files"));
    for (const auto& [k, v] : {std::pair<const char*, std::string>{"MEADOW_UPDATE_API", "file:///nowhere"}, {"MEADOW_UPDATE_TARGET", target.string()}, {"MEADOW_UPDATE_FILES", files.string()}}) set(k, v);
    EXPECT(sdlfe::self_size(r) == few.size());
    uint64_t most = 0;
    const sdlfe::Downloaded d = sdlfe::download_update(r, dir.string(), [&](double, uint64_t got, bool) { return most = std::max(most, got), true; });
    if (!d.ok) std::printf("  %s (%s)\n", d.words.c_str(), d.detail.c_str());
    EXPECT(d.ok && read(d.path) == now && most == (good ? few.size() : now.size()) && fs::exists(dir / su::kJoined) == good);
    const sdlfe::Installed in = sdlfe::install_update(d.path, true);
    EXPECT(in.ok && read(target) == now && fs::is_empty(dir));
  }
  for (const char* k : {"MEADOW_UPDATE_API", "MEADOW_UPDATE_TARGET", "MEADOW_UPDATE_FILES"}) set(k, "");
}
#endif

#if defined(__APPLE__)
namespace {
const std::string kFramework = "Contents/Frameworks/Chromium Embedded Framework.framework";
bool run(const std::string& line) { return std::system((line + " >/dev/null 2>&1").c_str()) == 0; }
std::string q(const fs::path& p) { return "'" + p.string() + "'"; }
void plist(const fs::path& to, const std::string& program) {
  write(to, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict><key>CFBundleExecutable</key><string>" + program +
                "</string><key>CFBundleIdentifier</key><string>works.meadow." + (program == "meadow" ? "app" : "chromium") + "</string><key>CFBundlePackageType</key><string>APPL</string></dict></plist>\n");
}
// An app signed ad hoc, a framework signed before in it.
bool make_app(const fs::path& app, const fs::path& framework, const std::string& list, const std::string& words) {
  write(app / "Contents/Resources/words.txt", words), write(app / "Contents/Resources" / su::kList, list);
  plist(app / "Contents/Info.plist", "meadow"), fs::create_directories(app / "Contents/MacOS"), fs::create_directories(app / "Contents/Frameworks");
  return run("ditto " + q(framework) + " " + q(app / kFramework)) && run("cp /usr/bin/true " + q(app / "Contents/MacOS/meadow")) && run("codesign --force -s - " + q(app)) &&
         run("codesign --verify --deep --strict " + q(app));
}
}  // namespace

TEST(small_update_joins_a_mac_app) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "small-app", target = root / "in use" / "Meadow Works.app", made = root / "made" / "Meadow Works.app", pkg = root / "pkg", dir = root / "tmp";
  const std::string name = "Chromium Embedded Framework", whole = "Meadow-Launcher-v9.0.0-mac-arm64.dmg", little = "Meadow-Launcher-v9.0.0-mac-arm64.update";
  int n = 0;
  for (const char* what : {"good", "one byte of Chromium", "a file of the player's in it", "a small file whose app isn't the signed one"}) {
    std::printf("  %s\n", what), ++n;
    fs::remove_all(root), fs::create_directories(dir), fs::create_directories(pkg);
    const fs::path fw = root / (name + ".framework");
    fs::create_directories(fw / "Resources"), plist(fw / "Resources/Info.plist", name), write(fw / "Resources/n.pak", std::to_string(n));
    EXPECT(run("cp /usr/bin/true " + q(fw / name)) && run("codesign --force -s - " + q(fw)));
    std::string list;
    for (const auto& e : fs::recursive_directory_iterator(fw))
      if (e.is_regular_file()) list += sum(read(e.path())) + "  " + kFramework + "/" + e.path().lexically_relative(fw).string() + "\n";
    EXPECT(make_app(target, fw, list, "old") && make_app(made, fw, list, "new"));
    const std::string tree = su::tree_list(made, {}, true);
    EXPECT(tree.find(" *Contents/MacOS/meadow\n") != std::string::npos);
    if (n == 4) write(made / "Contents/Resources/words.txt", "odd");
    fs::remove_all(made / kFramework);
    EXPECT(run("ditto -c -k --keepParent " + q(made) + " " + q(pkg / little)));
    write(pkg / whole, "a disk image" + std::string(1000000, '.'));
    if (n == 2) write(target / kFramework / "Resources/n.pak", "x");
    if (n == 3) write(target / kFramework / "Resources/mine.txt", "x");
    run("xattr -w com.apple.quarantine '0081;0;x;' " + q(target / kFramework / name));
    const std::string few = read(pkg / little), all = read(pkg / whole);
    u::Release r;
    r.tag = "v9.0.0", r.next = "v9.0.0 x";
    r.assets = {{whole, file_url(pkg / whole), all.size(), sum(all)}, {little, file_url(pkg / little), few.size(), sum(few)}};
    r.assets[0].small_file = {little, sum(list), sum(tree)};
    set("MEADOW_UPDATE_API", "file:///nowhere"), set("MEADOW_UPDATE_TARGET", target.string()), set("MEADOW_MAC_CPU", "arm64");
    const sdlfe::Downloaded d = sdlfe::download_update(r, dir.string(), nullptr);
    if (!d.ok) std::printf("  %s (%s)\n", d.words.c_str(), d.detail.c_str());
    EXPECT(d.ok && fs::exists(dir / su::kJoined) == (n == 1) && read(target / "Contents/Resources/words.txt") == "old");
    if (n == 1) {
      EXPECT(su::tree_list(d.path, {}, true) == tree && run("codesign --verify --deep --strict " + q(d.path)) && !run("xattr -p com.apple.quarantine " + q(fs::path(d.path) / kFramework / name)));
      const sdlfe::Installed in = sdlfe::install_update(d.path, true, (root / "data").string());
      EXPECT(in.ok && su::tree_list(target, {}, true) == tree && run("codesign --verify --deep --strict " + q(target)) && fs::is_empty(dir));
    } else {
      EXPECT(read(d.path) == all);
    }
  }
  for (const char* k : {"MEADOW_UPDATE_API", "MEADOW_UPDATE_TARGET", "MEADOW_MAC_CPU"}) set(k, "");
}
#endif

TEST(small_update_clears_an_earlier_chromium_of_a_portable_copy) {
  const fs::path root = fs::path(REKIT_TEST_TMP) / "small-clear", outside = fs::path(REKIT_TEST_TMP) / "small-outside";
  fs::remove_all(root), fs::remove_all(outside);
  const auto chromium = [&](const std::string& name) {
    std::string list;
    for (const char* f : {"libcef.dll", "locales/en-US.pak"}) write(root / fs::u8path(name) / f, name + f), list += sum(name + f) + "  " + name + "/" + f + "\n";
    write(root / name / su::kList, list), write(root / name / "launcher-window.dll", "window"), write(root / name / "launcher-window.dll.update-old", "window");
  };
  for (const char* n : {"chromium-1.0.0", "chromium-1.0.1", "chromium-2.0.0", "chromium-mine"}) chromium(n);
  write(root / "chromium-1.0.1" / "notes.txt", "mine");
  write(root / "chromium-0.9.0" / "libcef.dll", "no list");
  std::error_code ec;
  chromium("chromium-0.8.0");
  fs::rename(root / "chromium-0.8.0", outside);
  fs::create_directory_symlink(outside, root / "chromium-0.8.0", ec);  // Windows may refuse it
  su::clear_other_chromium(root, "chromium-3.0.0");
  EXPECT(fs::exists(root / "chromium-1.0.0" / "libcef.dll"));  // one's own isn't there: nothing
  su::clear_other_chromium(root, "chromium-2.0.0");
  EXPECT(!fs::exists(root / "chromium-1.0.0"));
  EXPECT(read(root / "chromium-1.0.1" / "notes.txt") == "mine" && !fs::exists(root / "chromium-1.0.1" / "libcef.dll"));
  for (const char* n : {"chromium-2.0.0", "chromium-mine", "chromium-0.9.0"}) EXPECT(fs::exists(root / n / "libcef.dll"));
  EXPECT(fs::exists(outside / "libcef.dll"));
}

TEST(small_update_in_the_catalog) {
  const std::string a(64, 'a'), b(64, 'B');
  const auto read_one = [&](const std::string& said) {
    rekit::Catalog c;
    std::string why;
    std::vector<std::string> ignored;
    const std::string file = "{\"name\": \"x-windows.zip\", \"size\": 5, \"sha256\": \"" + a + "\"" + said + "}";
    EXPECT(rekit::read_catalog("{\"catalog\": 1, \"revision\": 1, \"families\": [], \"games\": [], \"launcher\": {\"next\": {\"tag\": \"v9.0.0\", \"files\": [" + file + "]}}}", &c, &why, &ignored));
    EXPECT(c.launcher_next.release.files.size() == 1);
    return c.launcher_next.release.files.empty() ? rekit::SmallFile{"?"} : c.launcher_next.release.files[0].small_file;
  };
  const rekit::SmallFile s = read_one(", \"small\": {\"name\": \"x.update\", \"keeps\": \"" + b + "\", \"whole\": \"" + a + "\"}");
  EXPECT(s.name == "x.update" && s.keeps == std::string(64, 'b') && s.whole == a);
  EXPECT(read_one(", \"small\": {\"name\": \"x.update\", \"keeps\": \"" + b + "\"}").name == "x.update");
  for (const std::string& bad : {std::string(), std::string(", \"small\": 1"), ", \"small\": {\"name\": \"../x\", \"keeps\": \"" + a + "\"}", std::string(", \"small\": {\"name\": \"x\", \"keeps\": \"12\"}"),
                                 ", \"small\": {\"name\": \"x\", \"keeps\": \"" + a + "\", \"whole\": \"zz\"}"})
    EXPECT(read_one(bad).name.empty());
}
