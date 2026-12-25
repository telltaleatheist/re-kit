// A launcher of a family with one game, on the setup kit's contract (CMakeLists.txt here): its own names, folders and
// words, and none of BattleTech's, whose launcher this module was (BT-177). Every start is hidden and silent, in the
// test's own folders.
#include <SDL3/SDL.h>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "own_home.h"

namespace fs = std::filesystem;

namespace {

std::string read(const fs::path& p) {  // Windows' line ends as the others'
  std::ifstream in(p, std::ios::binary);
  std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
  return s;
}
bool has(const std::string& t, const std::string& w) { return t.find(w) != std::string::npos; }
int count(const std::string& t, const std::string& w) {
  int n = 0;
  for (size_t at = t.find(w); at != std::string::npos; at = t.find(w, at + w.size())) ++n;
  return n;
}

using Vars = std::vector<std::pair<std::string, std::string>>;

// One test's folder: a home, where the launcher keeps its own (pref/), its games (games/), and the game beside them.
struct World {
  fs::path root;
  std::optional<rekit_test::UserFolders> home;
  rekit_test::RealPlace real = rekit_test::look(fs::path(rekit_test::real_user_data_base()) / "Zephyr Works");
  int starts = 0;

  explicit World(const char* name) : root(fs::path(REKIT_TEST_TMP) / name) {
    for (const char* d : {"home", "pref", "games", "kite"}) fs::create_directories(root / d);
    home.emplace(root / "home");
    EXPECT(home->ok());
    fs::copy_file(KITE, game(), fs::copy_options::overwrite_existing);
  }
  ~World() { EXPECT(rekit_test::touched(real).empty()); }
  fs::path game() const { return root / "kite" / fs::path(KITE).filename(); }
  fs::path own() const { return root / "pref" / "Zephyr Works" / "Launcher"; }
  void link() {  // the player's own copy of the game, as LINK A COPY leaves it
    fs::create_directories(own());
    std::ofstream(own() / "zephyr.cfg") << "link_kite=" << game().string() << "\n";
  }
  void put(const char* mark) { std::ofstream(root / "kite" / mark) << "x"; }
  std::string asked() const { return read(root / "kite" / "asked"); }

  struct Ran {
    int code = -1;
    std::string log, state;
  };
  Vars vars(const Vars& more, const fs::path& state, bool placed) const {
    Vars all{{"SDL_VIDEO_DRIVER", "dummy"}, {"SDL_AUDIO_DRIVER", "dummy"}, {"ZEPHYR_COUNTS_TO", "http://127.0.0.1:9"},
              {"ZEPHYR_REPORT_TO", "http://127.0.0.1:9"}, {"ZEPHYR_GAMES_DIR", (root / "games").string()},
              {"ZEPHYR_LAUNCHER_STATE", state.string()}, {"ZEPHYR_LAUNCHER_FRAMES", "60"}};
    if (placed) all.push_back({"ZEPHYR_PREF_ROOT", (root / "pref").string()});
    all.insert(all.end(), more.begin(), more.end());
    return all;
  }
  Ran start(const Vars& more, const std::vector<std::string>& args = {}, bool placed = true, const char* program = ZEPHYR) {
    const std::string n = std::to_string(++starts);
    const fs::path log = root / ("log" + n), state = root / ("state" + n);
    SDL_Environment* env = SDL_CreateEnvironment(true);
    for (const auto& [k, v] : vars(more, state, placed)) SDL_SetEnvironmentVariable(env, k.c_str(), v.c_str(), true);
    std::vector<const char*> argv{program, "--hidden"};
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    Ran r;
    SDL_IOStream* io = SDL_IOFromFile(log.string().c_str(), "wb");
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, io);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    if (SDL_Process* p = SDL_CreateProcessWithProperties(props)) {
      bool ended = false;
      for (int ms = 0; ms < 60000 && !(ended = SDL_WaitProcess(p, false, &r.code)); ms += 20) SDL_Delay(20);
      if (!ended) SDL_KillProcess(p, true), r.code = -1000;
      SDL_DestroyProcess(p);
    } else {
      std::printf("  %s did not start: %s\n", program, SDL_GetError());
    }
    SDL_DestroyProperties(props), SDL_CloseIO(io), SDL_DestroyEnvironment(env);
    r.log = read(log), r.state = read(state);
#if defined(_WIN32)
    if (r.log.empty()) r.log = read(own() / "zephyr.log");  // no console: all it says goes there
#endif
    EXPECT(!has(r.log, "AddressSanitizer"));
    if (has(r.log, "AddressSanitizer")) std::printf("%s\n", r.log.c_str());
    return r;
  }
#if defined(_WIN32)
  // As a double click does it: no output of any kind to inherit.
  int double_click(const Vars& more) {
    const Vars all = vars(more, root / "state", true);
    for (const auto& [k, v] : all) SetEnvironmentVariableA(k.c_str(), v.c_str());
    SHELLEXECUTEINFOA x{};
    x.cbSize = sizeof x, x.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI, x.lpFile = ZEPHYR, x.lpParameters = "--hidden", x.nShow = SW_HIDE;
    DWORD code = 1000;
    if (ShellExecuteExA(&x) && x.hProcess) {
      if (WaitForSingleObject(x.hProcess, 60000) != WAIT_OBJECT_0) TerminateProcess(x.hProcess, 1000), WaitForSingleObject(x.hProcess, 5000);
      GetExitCodeProcess(x.hProcess, &code), CloseHandle(x.hProcess);
    }
    for (const auto& [k, v] : all) SetEnvironmentVariableA(k.c_str(), nullptr);
    return static_cast<int>(code);
  }
#else
  int double_click(const Vars& more) { return start(more).code; }
#endif
};

// `text` without the paths to this checkout, whose folders may be named anything: each path and the folders over it, as
// the launcher cuts a long path in its middle.
std::string without_ours(std::string text) {
  for (const std::string& path : {std::string(REKIT_TEST_TMP_ROOT), std::string(ASSETS)})
    for (std::string ours = path; ours.find_last_of("/\\") != std::string::npos && ours.find_last_of("/\\") > 2; ours.resize(ours.find_last_of("/\\")))
      for (size_t at = text.find(ours); at != std::string::npos; at = text.find(ours, at)) text.replace(at, ours.size(), "@");
  return text;
}

// BattleTech's words in `text`, each once: "" none.
std::string foreign(std::string text) {
  std::string t = without_ours(std::move(text)), out;
  std::transform(t.begin(), t.end(), t.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const char* w : {"battletech", "microprose", "mechwarrior", "mech", "mw3", "mw1", "pirate", "inception", "revenge", "pilot", "remake"})
    if (has(t, w)) {
      const size_t found = t.find(w), from = found > 40 ? found - 40 : 0;
      out += std::string(out.empty() ? "" : " | ") + w + ": ..." + t.substr(from, 100) + "...";
    }
  std::replace(out.begin(), out.end(), '\n', ' ');
  return out;
}

std::string slashed(const fs::path& p) {  // in a file:// address
  const std::string s = p.generic_string();
  return s.empty() || s[0] == '/' ? s : "/" + s;
}

// A release of the game whose files aren't what it says; where the launcher asks for it.
std::string damaged_release(const World& w) {
  std::string assets;
  for (const char* n : {"win64.zip", "mac.dmg", "x86_64.AppImage"}) {
    const fs::path file = w.root / (std::string("Kite-kite-v0.3.0-") + n);
    std::ofstream(file) << "damaged";
    assets += "{\"name\": \"" + file.filename().string() + "\", \"size\": 7, \"browser_download_url\": \"file://" + slashed(file) + "\"}, ";
    std::ofstream(w.root / "SHA256SUMS", std::ios::app) << std::string(64, 'a') << "  " << file.filename().string() << "\n";
  }
  fs::create_directories(w.root / "api");
  std::ofstream(w.root / "api" / "kite.json") << "[{\"tag_name\": \"kite-v0.3.0\", \"draft\": false, \"prerelease\": false, \"body\": \"x\", \"assets\": [" << assets
                                             << "{\"name\": \"SHA256SUMS\", \"size\": 10, \"browser_download_url\": \"file://" << slashed(w.root / "SHA256SUMS") << "\"}]}]";
  return "file://" + slashed(w.root / "api") + "/{repo}.json";
}

}  // namespace

// Every screen, option and answer it has: what it says, its log, and what it makes on the disk.
TEST(one_family_launcher_has_its_own_names_folders_and_words) {
  World w("words");
  const auto clean = [&](const char* what, const World::Ran& r) {
    const std::string said = foreign(r.log + "\n" + r.state);
    const bool ok = r.code == 0 && said.empty() && !r.state.empty() && !has(r.log, "no window");
    if (!ok) std::printf("  %s: exit %d, %zu bytes of state; %s\n%s\n", what, r.code, r.state.size(), said.c_str(), r.log.c_str());
    EXPECT(ok);
  };
  const World::Ran first = w.start({});
  clean("a first start", first);
  EXPECT(has(first.log, "Zephyr launcher 0.1.0") && has(first.log, "entry KITE: Not installed") && !has(first.log, "entry KITE: Ready"));
  EXPECT(has(first.log, "f=zephyr&"));
  std::string made;
  for (const auto& e : fs::directory_iterator(w.root / "pref")) made += e.path().filename().string() + "|";
  for (const auto& e : fs::directory_iterator(w.root / "pref" / "Zephyr Works")) made += e.path().filename().string() + "|";
  if (made != "Zephyr Works|Launcher|") std::printf("  a first start made %s\n", made.c_str());
  EXPECT(made == "Zephyr Works|Launcher|" && fs::exists(w.own() / "zephyr.log"));

  w.link(), w.put("ready");
  clean("its game linked", w.start({}));
  clean("its page", w.start({{"ZEPHYR_LAUNCHER_PRESS", "KITE SETTINGS"}}));
  clean("--launcher-play", w.start({}, {"--launcher-play"}));
  for (const char* o : {"--launcher-pm", "--launcher-mw1"}) {  // the older games' checks: nothing to press, then they quit
    const World::Ran r = w.start({}, {o});
    EXPECT(r.code == 0 && foreign(r.log).empty() && !has(w.asked(), "PLAY"));
  }
  for (const char* g : {"pm", "mw1"}) clean(g, w.start({{"ZEPHYR_LAUNCHER_FILES", g}}));
  std::string all;
  for (const char* s : {"main", "setup", "pick", "files", "notes", "disc", "data", "found", "place", "nomusic", "update", "updatebox", "settings", "copies",
                        "work", "needs", "game:kite", "game:kite:uninstall", "game:kite:notes", "place:kite"}) {
    const World::Ran r = w.start({}, {"--launcher-shot", (w.root / "shot.bmp").string(), "--launcher-screen", s});
    clean(s, r), all += r.state;
  }
  EXPECT(has(all, "Your saves, settings and mods stay."));
  EXPECT(has(all, "Your saves, settings and mods stay in your user folder."));
  EXPECT(has(all, "INSTALLING KITE") && has(all, "An installed copy of Kite version 1.2."));
  // Whatever the starts wrote: names and settings files.
  std::string files;
  for (const auto& e : fs::recursive_directory_iterator(w.root)) files += fs::relative(e.path(), w.root).generic_string() + "\n";
  if (const std::string said = foreign(files); !said.empty()) std::printf("  on the disk: %s\n", said.c_str());
  EXPECT(foreign(files).empty() && foreign(read(w.own() / "zephyr.cfg")).empty());
}

// The one game is a kit game like any other: found, set up and played on the launcher's screens.
TEST(one_family_launcher_sets_its_game_up_and_plays_it) {
  World w("play");
  w.link();
  const World::Ran r = w.start({{"ZEPHYR_LAUNCHER_PRESS", "KITE"}, {"ZEPHYR_LAUNCHER_PRESS_THEN", "FIND THE GAME"}, {"ZEPHYR_LAUNCHER_GO", "1"},
                                {"ZEPHYR_LAUNCHER_FRAMES", "300"}});
  if (!has(w.asked(), "PLAY")) std::printf("%s\nasked:\n%s\n", r.log.c_str(), w.asked().c_str());
  EXPECT(r.code == 0 && has(w.asked(), "--setup --look /copy/K.zip\n--setup --install /copy/K.zip\n") && count(w.asked(), "PLAY\n") == 1);
  EXPECT(foreign(r.log + "\n" + r.state).empty());
}

// PLAY that had to set it up first: what the setup left out is on the games screen, and the game waits for another PLAY.
TEST(one_family_launcher_says_what_a_setup_left_out_before_it_plays) {
  World w("left");
  w.link(), w.put("left");
  const Vars press{{"ZEPHYR_LAUNCHER_PRESS", "KITE"}, {"ZEPHYR_LAUNCHER_PRESS_THEN", "FIND THE GAME"}, {"ZEPHYR_LAUNCHER_GO", "1"}, {"ZEPHYR_LAUNCHER_FRAMES", "300"}};
  const World::Ran r = w.start(press);
  const bool set_up = has(w.asked(), "--setup --install /copy/K.zip\n"), said = has(r.state, "Kite is set up. Track 3 is an MP3 file."), played = has(w.asked(), "PLAY\n");
  if (r.code != 0 || !set_up || !said || played) std::printf("%s\nstate:\n%s\nasked:\n%s\n", r.log.c_str(), r.state.c_str(), w.asked().c_str());
  EXPECT(r.code == 0 && set_up && said && !played);
  w.start({{"ZEPHYR_LAUNCHER_PRESS", "KITE"}, {"ZEPHYR_LAUNCHER_FRAMES", "300"}});
  EXPECT(count(w.asked(), "PLAY\n") == 1);
}

// The counts switch is there only when the catalog in use names an address its counts or its report go to.
TEST(one_family_launcher_shows_the_counts_switch_only_with_an_address) {
  World w("counts");
  const std::vector<std::string> settings{"--launcher-shot", (w.root / "shot.bmp").string(), "--launcher-screen", "settings"};
  const std::string words = "Send anonymous usage counts", other = "Update games automatically", catalog = read(CATALOG);
  const World::Ran none = w.start({}, settings);
  EXPECT(none.code == 0 && !has(none.state, words) && has(none.state, other));
  for (const char* key : {"counts", "report"}) {
    const fs::path with = w.root / (std::string(key) + ".json");
    std::ofstream(with, std::ios::binary) << "{\"" << key << "\": \"https://example.invalid/hit\", " << catalog.substr(catalog.find('{') + 1);
    const World::Ran r = w.start({{"ZEPHYR_BUILTIN_CATALOG_FILE", with.string()}}, settings);
    EXPECT(r.code == 0 && has(r.state, words) && has(r.state, other));
  }
}

// The find screen of a game that takes one file, read where it is (BT-237): all its words, in a box that grows for them,
// no PICK A FOLDER, and the file's whole name in the path in use. The other game's screen as it was.
TEST(one_family_launcher_find_screen_follows_what_the_game_takes) {
  World w("find");
  w.link();
  struct Box {
    int x = 0, y = 0, w = 0, h = 0;
  };
  struct Screen {
    World::Ran r;
    std::vector<Box> box, slot, plates;
  };
  const auto find = [&] {
    Screen s;
    s.r = w.start({{"ZEPHYR_LAUNCHER_SHOT_SIZE", "1708x960"}}, {"--launcher-shot", (w.root / "shot.bmp").string(), "--launcher-screen", "files"});
    size_t at = 0;
    while ((at = s.r.log.find("box .find ", at)) != std::string::npos) {
      const std::string line = s.r.log.substr(at, s.r.log.find('\n', at) - at);
      Box b;
      const size_t space = line.find_last_of(' ');
      if (std::sscanf(line.c_str() + space, "%d,%d,%d,%d", &b.x, &b.y, &b.w, &b.h) == 4)
        (has(line, ".find .box") ? s.box : has(line, ".find .slot") ? s.slot : s.plates).push_back(b);
      at += line.size();
    }
    const bool ok = s.r.code == 0 && s.box.size() == 1 && s.slot.size() == 1 && s.plates.size() >= 2;
    if (!ok) std::printf("%s\n", s.r.log.c_str());
    EXPECT(ok);
    if (!ok) s.box.resize(1), s.slot.resize(1), s.plates.resize(2);
    return s;
  };
  const Screen kite = find();
  EXPECT(has(kite.r.log, "PICK A FOLDER") && kite.box[0].h == 128 && kite.plates.size() == 4 && has(kite.r.state, "\"takes_folder\": true"));  // 64 at twice the layout's size
  w.put("one-file");
  for (const bool set_up : {false, true}) {
    if (set_up) w.put("ready");
    const Screen s = find();
    EXPECT(has(s.r.log, "PICK A FILE") && !has(s.r.log, "PICK A FOLDER") && s.plates.size() == (set_up ? 2u : 3u) && has(s.r.state, "\"takes_folder\": false"));
    EXPECT(!has(s.r.log, "cut to fit") && has(s.r.log, "find words: The Kite Chronicles") && has(s.r.log, "unpacked into your user folder.\n"));
    EXPECT(s.box[0].h >= 4 * 42 && s.box[0].h < 5 * 42);  // four lines of 21
    const int more = s.box[0].h - kite.box[0].h;
    EXPECT(s.slot[0].y == kite.slot[0].y + more && s.plates[0].y == kite.plates[0].y + more && s.plates.back().y == kite.plates.back().y);
    EXPECT(s.plates[s.plates.size() - 2].y + s.plates[s.plates.size() - 2].h < s.plates.back().y);  // clear of BACK
    EXPECT(has(s.r.log, ".../Kite-Chronicles-A-Wind-Between-Towers(Europe)(En,Fr,De,Es).kite\n") == set_up);
  }
}

// Vulkan missing stops only the PLAY of a game whose status says it needs it, in words that name that game.
TEST(one_family_launcher_asks_for_vulkan_at_play_only) {
  World w("vulkan");
  w.link(), w.put("ready");
  const Vars play{{"ZEPHYR_LAUNCHER_PRESS", "KITE"}, {"ZEPHYR_VULKAN_CHECK", "nodriver"}, {"ZEPHYR_LAUNCHER_FRAMES", "150"}};
  const std::string help = "Kite needs Vulkan graphics, and this computer has no Vulkan driver", code = "\"graphics\"";
  EXPECT(w.start(play).code == 0 && count(w.asked(), "PLAY\n") == 1);  // it doesn't say so: started
  w.put("vulkan");
  const World::Ran open = w.start({{"ZEPHYR_VULKAN_CHECK", "nodriver"}});
  EXPECT(open.code == 0 && !has(open.log, "Vulkan") && !has(open.state, code));  // the launcher itself: nothing said
  const World::Ran held = w.start(play);
  if (!has(held.log, help)) std::printf("%s\n", held.log.c_str());
  EXPECT(held.code == 0 && has(held.log, help) && has(held.state, help) && has(held.state, code) && has(held.log, "mesa-vulkan-drivers"));
  EXPECT(count(w.asked(), "PLAY\n") == 1 && foreign(held.log + "\n" + held.state).empty());
  Vars there = play;
  there[1].second = "ok";
  EXPECT(w.start(there).code == 0 && count(w.asked(), "PLAY\n") == 2);
}

// A check run without folders of its own refuses to start (BT-201), naming this family's variables.
TEST(one_family_launcher_refuses_a_check_run_by_its_own_variables) {
  World w("refuses");
  const World::Ran r = w.start({}, {}, false);
  if (r.code != 2) std::printf("  exit %d\n%s\n", r.code, r.log.c_str());
  EXPECT(r.code == 2 && has(r.log, "ZEPHYR_USUAL_FOLDER") && has(r.log, "ZEPHYR_PREF_ROOT") && foreign(r.log).empty());
}

// A key forgotten in family.json that the build doesn't look at: named at the start, an error exit, no crash.
TEST(one_family_launcher_names_a_forgotten_key) {
  World w("forgot");
  const World::Ran r = w.start({}, {}, true, ZEPHYR_FORGOT);
  if (r.code != 1) std::printf("  exit %d\n%s\n", r.code, r.log.c_str());
  EXPECT(r.code == 1 && has(r.log, "the built-in family.json: window_title\n") && !has(r.log, "crashed"));
}

// Its name once with its update, and none of MechWarrior 3's words where the first launcher's were (BT-227): a file
// that holds no game of its, its games folder's mark, and the temporary files its questions go through.
TEST(one_family_launcher_says_its_own_name_once) {
  World w("name");
  std::string files;
  for (const char* file : {"Setup-9.9.9.exe", "9.9.9-mac.dmg", "9.9.9-x86_64.AppImage"})
    files += std::string("{\"name\": \"Zephyr-Launcher-") + file + "\", \"size\": 1000, \"browser_download_url\": \"file:///nowhere/x\"}, ";
  std::ofstream(w.root / "release.json") << "[{\"tag_name\": \"v9.9.9\", \"draft\": false, \"prerelease\": false, \"body\": \"x\", \"assets\": [" << files
                                         << "{\"name\": \"SHA256SUMS\", \"size\": 10, \"browser_download_url\": \"file:///nowhere/s\"}]}]";
  const World::Ran r = w.start({{"ZEPHYR_UPDATE_API", "file://" + slashed(w.root / "release.json")}, {"ZEPHYR_CURL_ARGS_TO", (w.root / "curl").string()}},
                               {"--launcher-shot", (w.root / "shot.bmp").string(), "--launcher-screen", "update"});
  const std::string asked = without_ours(read(w.root / "curl"));
  const bool once = has(r.state, "\"name\": \"Zephyr launcher\"") && has(r.state, "\"update\": {\"version\": \"9.9.9\""), temp = has(asked, "Zephyr-answer-") && !has(asked, "mw3-");
  if (!once || !temp) std::printf("%s\n%s\n%s\n", r.log.c_str(), r.state.c_str(), asked.c_str());
  EXPECT(r.code == 0 && once && temp);

  // A zip of one empty file, a.txt.
  const std::string mid("\x14\0\0\0\0\0\0\0\x21\0\0\0\0\0\0\0\0\0\0\0\0\0\x05\0\0\0", 26);
  const std::string local = "PK\x03\x04" + mid + "a.txt", dir = std::string("PK\x01\x02\x14\0", 6) + mid + std::string(14, '\0') + "a.txt";
  const std::string end = std::string("PK\x05\x06\0\0\0\0\x01\0\x01\0", 12) + static_cast<char>(dir.size()) + std::string(3, '\0') +
                          static_cast<char>(local.size()) + std::string(5, '\0');
  std::ofstream(w.root / "wrong.zip", std::ios::binary) << local << dir << end;
  const World::Ran f = w.start({{"ZEPHYR_LAUNCHER_INSTALL_FILE", "1"}, {"ZEPHYR_LAUNCHER_PICKER", "path:" + (w.root / "wrong.zip").string()},
                                {"ZEPHYR_LAUNCHER_INSTALL_ANYWAY", "1"}, {"ZEPHYR_LAUNCHER_FRAMES", "240"}});
  const std::string mark = read(w.root / "games" / "rebuild-games.txt");
  const bool said = has(f.log, "wrong.zip holds none of this launcher's games, so nothing was installed."), marked = has(mark, "# The Zephyr launcher's games.");
  if (!said || !marked) std::printf("%s\n%s\n", f.log.c_str(), mark.c_str());
  EXPECT(f.code == 0 && said && marked && foreign(f.log + "\n" + f.state + "\n" + mark).empty());
}

// An install that stops leaves the folder picked for it as it was (BT-227): quit while the game's own setup copies in,
// and a download that isn't the release's file. The marks go, an empty folder stays, a new one goes; what was there stays.
TEST(one_family_launcher_leaves_a_stopped_installs_folder_as_it_was) {
  const auto holds = [](const fs::path& d) {
    std::string n;
    for (const auto& e : fs::directory_iterator(d)) n += e.path().filename().string() + "|";
    return n;
  };
  {
    World w("stop_copy");
    const fs::path to = w.root / "picked";
    fs::create_directories(to), w.link(), w.put("slow");
    std::ofstream(w.own() / "zephyr.cfg", std::ios::app) << "games_kite=" << to.string() << "\n";
    const World::Ran r = w.start({{"ZEPHYR_LAUNCHER_PRESS", "KITE"}, {"ZEPHYR_LAUNCHER_PRESS_THEN", "FIND THE GAME"}, {"ZEPHYR_LAUNCHER_GO", "1"},
                                  {"ZEPHYR_LAUNCHER_FRAMES", "300"}});
    const bool begun = fs::exists(w.root / "kite" / "copying"), ok = r.code == 0 && begun && fs::exists(to) && holds(to).empty();
    if (!ok) std::printf("  quit: exit %d, begun %d, holds %s\n%s\n", r.code, begun, holds(to).c_str(), r.log.c_str());
    EXPECT(ok);
  }
  for (const char* was : {"empty", "missing", "marked"}) {
    World w((std::string("stop_") + was).c_str());
    const fs::path to = w.root / "picked";
    if (std::string(was) != "missing") fs::create_directories(to);
    if (std::string(was) == "marked")
      std::ofstream(to / "rebuild-games.txt") << "# x\n", std::ofstream(to / "rebuild-game-folder.txt") << "game=kite\n";
    const std::string from = damaged_release(w);
    const World::Ran r = w.start({{"ZEPHYR_GAMES_API", from}, {"ZEPHYR_LAUNCHER_GAME_INSTALL", "kite"},
                                  {"ZEPHYR_LAUNCHER_INSTALL_TO", to.string()}, {"ZEPHYR_LAUNCHER_FRAMES", "240"}});
    const bool said = has(r.log, "nothing was installed"), there = fs::exists(to);
    const bool ok = r.code == 0 && said && (std::string(was) == "missing" ? !there : there && holds(to).empty() == (std::string(was) == "empty"));
    if (!ok) std::printf("  %s: exit %d, said %d, there %d, holds %s\n%s\n", was, r.code, said, there, there ? holds(to).c_str() : "", r.log.c_str());
    EXPECT(ok && foreign(r.log + "\n" + r.state).empty());
  }
}

// The same for a game's files alone (BT-212): its page's DOWNLOAD into a folder picked, stopped while its setup copies in.
TEST(one_family_launcher_leaves_the_folder_of_stopped_game_files_as_it_was) {
  std::string catalog = read(CATALOG);
  const std::string at = "\"badge\": \"emblem.png\"";
  catalog.replace(catalog.find(at), at.size(), at + ", \"original\": [{\"url\": \"https://example.invalid/K.zip\", \"sha256\": \"" + std::string(64, 'a') + "\", \"size\": 5, \"name\": \"K.zip\"}]");
  for (const char* was : {"empty", "missing"}) {
    World w((std::string("files_") + was).c_str());
    const fs::path to = w.root / "picked";
    if (std::string(was) == "empty") fs::create_directories(to);
    w.link(), w.put("slow");
    std::ofstream(w.root / "with.json", std::ios::binary) << catalog;
    const World::Ran r = w.start({{"ZEPHYR_BUILTIN_CATALOG_FILE", (w.root / "with.json").string()}, {"ZEPHYR_LAUNCHER_PRESS", "KITE SETTINGS"},
                                  {"ZEPHYR_LAUNCHER_PRESS_THEN", "GAME FILES DOWNLOAD"}, {"ZEPHYR_LAUNCHER_FILES_PLACE", to.string()}, {"ZEPHYR_LAUNCHER_FRAMES", "300"}});
    const bool begun = has(w.asked(), "--setup --install /copy/K.zip --folder " + to.string()) && fs::exists(w.root / "kite" / "copying"), there = fs::exists(to);
    const bool ok = r.code == 0 && begun && there == (std::string(was) == "empty") && (!there || fs::is_empty(to));
    if (!ok) std::printf("  %s: exit %d, begun %d, there %d\n%s\nasked:\n%s\n", was, r.code, begun, there, r.log.c_str(), w.asked().c_str());
    EXPECT(ok && foreign(r.log + "\n" + r.state).empty());
  }
}

// A file of the player's that couldn't be installed is not asked about again: the next DOWNLOAD asks for the newest release
// (BT-212: it said INSTALL KITE FROM that file, and installed it).
TEST(one_family_launcher_asks_for_the_download_after_a_file_that_failed) {
  World w("file_failed");
  fs::create_directories(w.root / "mine");
  const fs::path file = w.root / "mine" / "Kite-kite-v0.2.0-win64.zip";
  std::ofstream(file) << "damaged";
  const World::Ran r = w.start({{"ZEPHYR_GAMES_API", damaged_release(w)}, {"ZEPHYR_LAUNCHER_PRESS", "KITE SETTINGS"}, {"ZEPHYR_LAUNCHER_PRESS_THEN", "DROP " + file.string() + "|KITE"},
                                {"ZEPHYR_LAUNCHER_INSTALL_ANYWAY", "1"}, {"ZEPHYR_LAUNCHER_INSTALL_TO", (w.root / "picked").string()}, {"ZEPHYR_LAUNCHER_FRAMES", "300"}});
  const std::string asks = "screen confirm: CHANGE FOLDER, ", file_first = asks + "INSTALL, BACK", then = asks + "DOWNLOAD, BACK";
  const bool ok = r.code == 0 && has(r.log, file_first) && has(r.log, then) && has(r.state, "\"DOWNLOAD KITE 0.3.0?\"");
  if (!ok) std::printf("%s\n", r.log.c_str());
  EXPECT(ok && foreign(r.log + "\n" + r.state).empty());
}

// A game the list marks as coming is listed as coming whatever its releases' server says, and with no connection
// (BT-253), until a release of it is found; its server's silence alone is no lost connection.
TEST(one_family_launcher_lists_a_coming_game_without_a_server) {
  World w("coming");
  const auto swap = [](std::string s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
    return s;
  };
  const auto glider = [&](const std::string& s) { return swap(swap(swap(s, "kite", "glider"), "Kite", "Glider"), "KITE", "GLIDER"); };
  const std::string own = read(CATALOG), soon = "\"state\": \"coming_soon\"";
  const size_t from = own.find('{', own.find("\"games\"")), to = own.rfind('}', own.rfind(']')) + 1;
  const std::string kite = own.substr(from, to - from), coming = swap(glider(kite), "\"state\": \"released\"", soon);
  const auto list = [&](const char* name, const std::string& games) {
    std::ofstream(w.root / name, std::ios::binary) << own.substr(0, from) << games << own.substr(to);
    return (w.root / name).string();
  };
  const std::string both = list("both.json", kite + ", " + coming), only = list("only.json", coming);
  EXPECT(has(coming, soon) && has(coming, "\"glider\""));
  const std::string api = damaged_release(w);
  const fs::path kites = w.root / "api" / "kite.json", gliders = w.root / "api" / "glider.json";
  // What the state's last line says: {game: status}, those listed, and the connection.
  struct Said {
    std::string kite, glider, online, all;
  };
  const auto start = [&](const std::string& catalog) {
    const World::Ran r = w.start({{"ZEPHYR_BUILTIN_CATALOG_FILE", catalog}, {"ZEPHYR_GAMES_API", api}, {"ZEPHYR_LAUNCHER_FRAMES", "120"}, {"ZEPHYR_LAUNCHER_FRAMES_HOLD", "checks"}});
    EXPECT(r.code == 0 && foreign(r.log + "\n" + r.state).empty());
    const size_t end = r.state.find_last_not_of('\n'), begin = r.state.rfind('\n', end) + 1;
    Said s;
    s.all = r.log + "\n" + r.state.substr(begin, end - begin + 1);
    const std::string last = swap(r.state.substr(begin, end - begin + 1), "\": ", "\":");
    const auto after = [&](const std::string& what, size_t at) {
      if ((at = last.find(what, at)) == std::string::npos) return std::string();
      at += what.size();
      return last.substr(at, last.find_first_of(",}", at) - at);
    };
    s.online = after("\"online\":", 0);
    for (const char* key : {"kite", "glider"})
      if (const size_t at = last.find(std::string("{\"key\":\"") + key + "\""); at != std::string::npos && after("\"listed\":", at) == "true")
        (std::string(key) == "kite" ? s.kite : s.glider) = after("\"status\":", at);
    return s;
  };
  const auto is = [](const char* what, const Said& s, const std::string& kite_is, const std::string& glider_is, const std::string& online) {
    const bool ok = s.kite == kite_is && s.glider == glider_is && s.online == online;
    std::printf("  %s: Kite %s, Glider %s, online %s\n", what, s.kite.empty() ? "not listed" : s.kite.c_str(), s.glider.empty() ? "not listed" : s.glider.c_str(), s.online.c_str());
    if (!ok) std::printf("%s\n", s.all.c_str());
    EXPECT(ok);
  };
  is("its releases can't be read", start(both), "\"available\"", "\"coming\"", "true");
  is("the only game, its releases can't be read", start(only), "", "\"coming\"", "null");
  std::ofstream(gliders) << glider(read(kites));
  is("a release of it is out", start(both), "\"available\"", "\"available\"", "true");
  fs::remove(gliders), fs::remove(kites);
  const Said none = start(both);
  is("no connection", none, "", "\"coming\"", "false");
  EXPECT(has(none.all, "Can't connect to the internet"));
}

// An error line is in the log a player sends, beside the others (BT-222: on Windows only a start with an output to inherit
// had them there).
TEST(one_family_launcher_log_has_its_error_lines) {
  World w("errors");
  EXPECT(w.double_click({{"SDL_RENDER_DRIVER", "none"}}) == 0);
  const std::string log = read(w.own() / "zephyr.log");
  const size_t first = log.find("write dir"), wrong = log.find("no window (");
  if (wrong == std::string::npos) std::printf("%s\n", log.c_str());
  EXPECT(first != std::string::npos && wrong != std::string::npos && first < wrong);
}
