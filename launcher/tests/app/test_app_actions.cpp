// Every action by name (docs/plan-launcher-pages.md, 2.3), on the launcher's own logic with no window: the program links
// rekit_launcher_app alone. Each test has its own folders and stand-in games (stand.cpp), asks for an action, lets the
// launcher take its turns until it is answered, and looks at the state a page would read.
#include <SDL3/SDL.h>

#if defined(__APPLE__)
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <thread>
#include <vector>

#include "app/app.h"
#include "check.h"
#include "core/catalog.h"
#include "frontend/sdl/sdl_update.h"
#include "frontend/sdl/settings_list.h"
#include "json.h"
#include "rekit/files.h"
#include "rekit/game_folder.h"
#include "rekit/hash.h"
#include "../pages/pages_support.h"

namespace fs = std::filesystem;

namespace {

using rekit::detail::Json;
namespace core = sdlfe::core;
namespace state = sdlfe::state;

std::string read(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
  return s;
}
void write(const fs::path& p, const std::string& text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary | std::ios::trunc) << text;
}
bool has(const std::string& t, const std::string& w) { return t.find(w) != std::string::npos; }
void set(const char* name, const std::string& value) {  // for this process, and for SDL's copy
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  value.empty() ? unsetenv(name) : setenv(name, value.c_str(), 1);
#endif
  if (value.empty()) SDL_UnsetEnvironmentVariable(SDL_GetEnvironment(), name);
  else SDL_SetEnvironmentVariable(SDL_GetEnvironment(), name, value.c_str(), true);
}

// The launcher with no screen: what it would have shown is noted.
#if defined(__APPLE__)
#define OTHER_SYSTEM "win64.zip"
#else
#define OTHER_SYSTEM "mac.dmg"
#endif

class Desk : public sdlfe::app::App {
 public:
  using App::App;
  std::vector<std::string> opened;
  int pick = 0;  // the system's file window: whose; 0 none open
  bool folder = false, front = false;
  std::optional<state::Input> hints;
  void picks(const std::string& path) { picked(std::exchange(pick, 0), path); }
  void picks_none() { pick = 0; }
  std::string used() const { return install_.dir; }
  using App::PagesFrom, App::use_pages, App::page_sets, App::pages_up, App::pages_passed, App::list_pages, App::pages_said;
  void key(const char* name, bool down) { controllers_.input({rekit::Input::kKeyboard, name}, down, SDL_GetTicks()); }
  static std::string version() { return own_version(); }
  // An update of `key` at its last step until `go`: its files go in.
  void goes_in(const char* key, std::atomic<bool>* go) {
    upgrades::update::Game g{};
    if (!upgrades::update::game_of_key(key, &g)) return;
    sdlfe::core::Job& job = jobs_.begin(sdlfe::core::Job::kGameInstall, static_cast<int>(g));
    job.start("UPDATING", [&job, go](const sdlfe::own::ProgressFn&) {
      sdlfe::own::Result r;
      r.ok = job.go_in();
      while (!*go) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      return r;
    });
  }
  bool files_after_install(const char* key) {  // as an install's end goes on
    upgrades::update::Game g{};
    return upgrades::update::game_of_key(key, &g) && get_original(static_cast<int>(g));
  }

 protected:
  void pick_file(int what, Picks) override { pick = what, folder = false; }
  void pick_folder(int what) override { pick = what, folder = true; }
  bool picking() const override { return pick != 0; }
  std::string picking_what() const override { return folder ? "folder" : "file"; }
  std::optional<state::Input> input() const override { return hints; }
  Window window() const override { return {front, false}; }
  void open(const std::string& target) override { opened.push_back(target); }
};

struct World {
  fs::path root;
  sdlfe::LauncherOptions o;
  std::unique_ptr<Desk> desk;
  std::function<void(Desk&)> before;  // a start

  explicit World(const char* name) : root(fs::path(REKIT_TEST_TMP) / name) {
    for (const char* d : {"usual/Launcher", "usual/Pine", "games", "rel"}) fs::create_directories(root / d);
    set("MEADOW_USUAL_FOLDER", (root / "usual" / "Launcher").string());
    set("MEADOW_PM_WRITE_DIR", (root / "usual" / "Pine").string());
    set("MEADOW_GAMES_DIR", (root / "games").string());
    set("MEADOW_GAMES_API", "file://" + (root / "rel").generic_string() + "/{repo}.json");
    set("MEADOW_UPDATE_API", "file://" + (root / "rel" / "self.json").generic_string());
    set("MEADOW_UPDATE_NO_RESTART", "1");
    set("MEADOW_COUNTS_TO", "http://127.0.0.1:9"), set("MEADOW_REPORT_TO", "http://127.0.0.1:9");
    set("MEADOW_VULKAN_CHECK", "ok"), set("MEADOW_LAUNCHER_OFFLINE", "");
    for (const char* repo : {"mw3", "pm", "kite", "lark", "moth", "wren"}) write(root / "rel" / (std::string(repo) + ".json"), "[]");
    self_release("v0.1.0");
    o.write_dir = (root / "usual" / "Launcher").string(), o.pm_write_dir = (root / "usual" / "Pine").string();
    o.hidden = o.check = true, o.no_import = true;
  }
  ~World() {
    for (const char* g : {"mw3", "pm", "kite", "lark", "moth"}) put(g, "stop", "x");
    if (desk) desk->leave([] {});  // as the launcher's own end: what is at work is told to stop
  }

  // ---- the games ----
  fs::path at(const std::string& key) const { return root / "own" / key; }
  void put(const std::string& key, const std::string& name, const std::string& text) const {
    if (fs::exists(at(key))) write(at(key) / name, text);
  }
  void free(const std::string& key, const std::string& name) const { fs::remove(at(key) / name); }
  std::string asked(const std::string& key) const { return read(at(key) / "asked"); }
  static std::string program(const std::string& key) {
#if defined(_WIN32)
    return key + ".exe";
#else
    return key;
#endif
  }
  static std::string status(const std::string& key, const std::string& state, const std::string& more = "") {
    return "{\"kit\": 1, \"game\": \"" + key + "\", \"version\": \"1.0.0\", \"files\": {\"state\": \"" + state + "\", \"where\": \"" +
           (state == "ready" ? (key == "mw3" ? (fs::path(REKIT_TEST_TMP)).generic_string() : "/copy/" + key) : std::string()) + "\"}, \"setup\": 1, \"play\": 1, \"first_run\": {\"pending\": []}" + more + "}";
  }
  // A copy of `key` of the player's own, linked; `where`: elsewhere, not linked.
  void game(const std::string& key, const std::string& said, bool link = true) {
    fs::create_directories(at(key));
    fs::copy_file(key == "mw3" || key == "pm" ? STAND_OLD : STAND, at(key) / program(key), fs::copy_options::overwrite_existing);
    write(at(key) / "status", said);
    if (link) std::ofstream(fs::path(o.write_dir) / "meadow.cfg", std::ios::app) << "link_" << key << "=" << (at(key) / program(key)).string() << "\n";
  }
  // The launcher's own copy, installed.
  void installed(const std::string& said, const std::string& tag, const std::string& key = "kite", const char* folder = "Red Kite") {
    const fs::path dir = root / "games" / folder;
    fs::create_directories(dir);
    fs::remove(dir / program(key));  // never written over: a Mac checks a program by its file
    fs::copy_file(key == "mw3" || key == "pm" ? STAND_OLD : STAND, dir / program(key));
    write(dir / "status", said);
    write(dir / "rebuild-game.txt", "game=" + key + "\ntag=" + tag + "\nfile=x.zip\nsha256=" + std::string(64, 'a') + "\nfrom=github\n");
  }
  void self_release(const std::string& tag) {
    std::string files;
    for (const std::string& name : {"Setup-" + tag + ".exe", tag + "-mac.dmg", tag + "-x86_64.AppImage", tag + "-win64.zip", std::string("SUMS")})
      files += (files.empty() ? "{\"name\": \"" : ", {\"name\": \"") + (name == "SUMS" ? "SHA256SUMS" : "Meadow-Launcher-" + name) +
               "\", \"size\": 1000, \"browser_download_url\": \"file://" + (root / "rel" / "none").generic_string() + "\"}";
    write(root / "rel" / "self.json", "[{\"tag_name\": \"" + tag + "\", \"draft\": false, \"prerelease\": false, \"body\": \"\", \"assets\": [" + files + "]}]");
  }
  // Its newest release: a file that isn't there, so an install begins and ends by itself.
  void release(const std::string& key, const std::string& tag, const std::string& stem, int size = 1000) {
    std::string files;
    for (const char* tail : {"-win64.zip", "-mac.dmg", "-x86_64.AppImage", "-mac.zip"})
      files += "{\"name\": \"" + stem + "-" + tag + tail + "\", \"size\": " + std::to_string(size) + ", \"browser_download_url\": \"file://" + (root / "rel" / "none").generic_string() + "\"}, ";
    files += "{\"name\": \"SHA256SUMS\", \"size\": 10, \"browser_download_url\": \"file://" + (root / "rel" / "none").generic_string() + "\"}";
    write(root / "rel" / (key + ".json"), "[{\"tag_name\": \"" + tag + "\", \"draft\": false, \"prerelease\": false, \"body\": \"- Faster\", \"assets\": [" + files + "]}]");
  }

  // ---- the launcher ----
  void start() {
    if (desk) desk->leave([] {}), desk.reset();  // before the next one: its end stops every ask of this program's
    sdlfe::settings::load("", o.write_dir);
    desk = std::make_unique<Desk>(o);
    if (before) before(*desk);
    desk->begin(), desk->look(true);
    until([&] { return !desk->fill().checking; });
  }
  bool until(const std::function<bool()>& what, int ms = 15000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (!what()) {
      if (std::chrono::steady_clock::now() > end) return false;
      desk->answers(), desk->step(), SDL_Delay(2);
    }
    return true;
  }
  struct Asked {
    int times = 0;
    std::string said;
  };
  std::shared_ptr<Asked> ask(const std::string& name, const std::string& input) {
    auto a = std::make_shared<Asked>();
    desk->act(name, input, [a](const std::string& s) { ++a->times, a->said = s; });
    return a;
  }
  // What it is answered with in the end: "ok", "ok j7", "held", or the refusal's name.
  std::string of(const std::shared_ptr<Asked>& a) {
    if (!until([&] { return a->times > 0; })) return "no answer";
    Json v;
    rekit::detail::Reader r(a->said);
    if (a->times != 1 || !r.value(&v) || !r.end() || !v.at("ok")) return "a bad answer: " + a->said;
    if (!v.at("ok")->b) {
      const Json* e = v.at("error");
      return e && e->at("code") && e->at("words") ? e->at("code")->s : "a bad error: " + a->said;
    }
    return v.at("held") ? "held" : v.at("job") ? "ok " + v.at("job")->s.substr(0, 1) : "ok";
  }
  std::string act(const std::string& name, const std::string& input) { return of(ask(name, input)); }
  std::string question() {
    const auto q = desk->question();
    return q ? q->id : "";
  }
  bool quiet() { return until([&] { return desk->fill().jobs.empty(); }); }
  const sdlfe::state::Game game_state(const std::string& key) {
    for (const sdlfe::state::Game& g : desk->fill().games)
      if (g.key == key) return g;
    return {};
  }
  std::string last_message() {
    const auto m = desk->fill().messages;
    return m.empty() ? "" : m.back().code + ": " + m.back().words;
  }
};

const char kMark[] = "game=kite\n";
const char kKite[] = "{\"game\": \"kite\"}";
const char kOak[] = "{\"game\": \"mw3\"}";
const char kLark[] = "{\"game\": \"lark\"}";
const char kMoth[] = "{\"game\": \"moth\"}";
const char kWren[] = "{\"game\": \"wren\"}";
void is_said(int line, const std::string& got, const std::string& wanted) {
  if (got != wanted) std::printf("  line %d: got \"%s\", not \"%s\"\n", line, got.c_str(), wanted.c_str());
  EXPECT(got == wanted);
}
#define SAID(is, wanted) is_said(__LINE__, is, wanted)

}  // namespace

// The names come from the table a page is held to: one added there is answered here, or this fails.
TEST(app_every_action_answers) {
  World w("every");
  w.start();
  const std::string table = read(ACTIONS);
  const std::regex one("\\{\"([a-z_]+)\", \"([^\"]*)\"\\}");
  std::vector<std::pair<std::string, std::string>> names;
  for (std::sregex_iterator i(table.begin(), table.end(), one), end; i != end; ++i) names.push_back({(*i)[1], (*i)[2]});
  EXPECT(names.size() == 34);
  for (const auto& [name, takes] : names) {
    const std::string bad = "bad_input";
    SAID(w.act(name, "{\"surprise\": 1}"), bad);
    SAID(w.act(name, "[]"), bad), SAID(w.act(name, "{"), bad), SAID(w.act(name, ""), bad);
    if (has(takes, "game:s") && name != "open_folder") SAID(w.act(name, name == "files_close" ? "{\"game\": 3}" : "{\"game\": \"nobody\"}"), bad);
    if (has(takes, "game:s")) SAID(w.act(name, "{\"game\": null}"), bad);
  }
  SAID(w.act("dance", "{}"), "unknown_action"), SAID(w.act("", "{}"), "unknown_action");
  EXPECT(w.desk->fill().messages.empty());  // a page's mistakes are not the player's to read
  EXPECT(!w.desk->answer("quit", "yes"));   // no such question open
  EXPECT(SDL_WasInit(SDL_INIT_VIDEO) == 0);
}

// What the games list gives a game for its pages, in the state as they get it (BT-277); and nothing in it is never filled.
TEST(app_gives_pages_what_the_list_says) {
  World w("for_pages");
  w.start();
  const std::string all = state::to_json(w.desk->fill());
  Json v;
  rekit::detail::Reader r(all);
  EXPECT(r.value(&v) && r.end());
  const auto game = [&](const char* key) -> const Json& {
    static const Json none;
    for (const Json& g : v.at("games")->items)
      if (g.at("key")->s == key) return g;
    return none;
  };
  const Json &kite = game("kite"), &lark = game("lark");
  EXPECT(kite.at("system") && kite.at("system")->at("key")->s == "3ds" && kite.at("system")->at("name")->s == "Nintendo 3DS");
  EXPECT(kite.at("year")->s == "2013" && rekit::detail::text_of(*kite.at("look")) == "{\"color\": \"#a03020\", \"shapes\": [[\"hill\", 0.25, -3, true], [\"\xc3\xbc" "ber \\\"kite\\\"\", null]]}");
  EXPECT(lark.at("system")->type == Json::kNull && lark.at("year")->type == Json::kNull && rekit::detail::text_of(*lark.at("look")) == "{}");
  const std::string on = v.at("launcher")->at("platform")->s;
  EXPECT((on == "windows" || on == "mac" || on == "linux") && !v.at("launcher")->at("system"));
  for (const char* gone : {"tags", "links", "settings"}) EXPECT(!kite.at(gone));
  EXPECT(!kite.at("can")->at("repair"));
}

TEST(app_play) {
  World w("play");
  w.game("kite", World::status("kite", "ready")), w.game("mw3", World::status("mw3", "ready", ", \"notes\": [\"Its sound is off.\"], \"notes_once\": 1"));
  w.game("moth", World::status("moth", "missing"));
  w.start();
  SAID(w.act("play", kLark), "not_installed"), SAID(w.act("play", kMoth), "needs_files");
  EXPECT(has(w.last_message(), "needs_files: Moth needs its original game files first."));
  SAID(w.act("play", kKite), "ok");
  SAID(w.game_state("kite").running, "running");
  SAID(w.act("play", kKite), "running");
  // Its notes first: put off, asked again, and then played.
  auto a = w.ask("play", kOak);
  SAID(w.question(), "");
  EXPECT(w.until([&] { return w.question() == "before_play"; }));
  EXPECT(a->times == 0 && w.desk->fill().asking);
  SAID(w.act("play", kKite), "busy");  // a question is open
  EXPECT(!w.desk->answer("before_play", "maybe") && !w.desk->answer("uninstall", "yes"));
  EXPECT(w.desk->answer("before_play", "yes"));
  SAID(w.of(a), "ok");
  EXPECT(!w.game_state("mw3").running.empty());
  w.put("kite", "stop", "x");
  EXPECT(w.until([&] { return w.game_state("kite").running.empty(); }));
}

TEST(app_play_put_off) {
  World w("put_off");
  w.game("mw3", World::status("mw3", "ready", ", \"notes\": [\"Its sound is off.\"], \"notes_once\": 1"));
  w.start();
  const auto a = w.ask("play", kOak);
  EXPECT(w.until([&] { return w.question() == "before_play"; }));
  EXPECT(w.desk->answer("before_play", "no"));
  SAID(w.of(a), "declined");
  EXPECT(w.game_state("mw3").running.empty() && w.question().empty());
}

// It says nothing of itself: asked again, then the refusal, and its program is never started to play.
TEST(app_play_silent) {
  World w("silent");
  w.game("kite", World::status("kite", "ready"));
  w.start();
  write(w.at("kite") / "status", "nothing of use");
  w.desk->act("files_open", kKite, [](const std::string&) {});  // (asks nothing of its status)
  SAID(w.act("files_close", kKite), "ok");
  set("MEADOW_VULKAN_CHECK", "noloader");
  SAID(w.act("play", kKite), "ok");  // known since the start
  EXPECT(w.until([&] { return has(w.asked("kite"), "PLAY"); }));
}

TEST(app_play_unknown) {
  World w("unknown");
  w.game("mw3", "nothing of use");
  w.start();
  const auto a = w.ask("play", kOak);
  SAID(w.of(a), "no_answer");
  EXPECT(!has(w.asked("mw3"), "PLAY") && w.game_state("mw3").running.empty());
}

TEST(app_play_graphics) {
  World w("graphics");
  w.game("kite", World::status("kite", "ready", ", \"needs\": [\"vulkan\"]"));
  w.start();
  set("MEADOW_VULKAN_CHECK", "noloader");
  SAID(w.act("play", kKite), "graphics");
  EXPECT(has(w.last_message(), "graphics: ") && !w.desk->fill().asking && w.game_state("kite").running.empty());
  set("MEADOW_VULKAN_CHECK", "ok");
  SAID(w.act("play", kKite), "ok");
}

TEST(app_install) {
  World w("install");
  w.release("lark", "lark-v1.2.0", "Lark"), w.release("kite", "kite-v2.0.0", "Kite");
  w.start();
  SAID(w.act("install", kWren), "no_release"), SAID(w.act("install", kMoth), "no_release");
  // What it needs, then where; no at either.
  auto a = w.ask("install", kLark);
  SAID(w.question(), "needs");
  EXPECT(w.desk->answer("needs", "no"));
  SAID(w.of(a), "declined");
  a = w.ask("install", "{\"game\": \"kite\", \"change_folder\": true}");
  SAID(w.question(), "where");
  const auto twice = w.ask("install", "{\"game\": \"kite\", \"change_folder\": true}");
  EXPECT(w.desk->answer("where", "no"));
  SAID(w.of(a), "declined"), SAID(w.of(twice), "declined");
  // Another folder: the question stays, with it; the file window closed without a pick changes nothing.
  a = w.ask("install", kKite);
  EXPECT(w.desk->answer("where", "change_folder") && w.desk->folder);
  EXPECT(!w.desk->answer("where", "yes"));  // the file window is over it
  w.desk->picks_none();
  SAID(w.question(), "where");
  EXPECT(w.desk->answer("where", "change_folder"));
  fs::create_directories(w.root / "else");
  w.desk->picks((w.root / "else").string());
  EXPECT(has(*w.desk->question()->folder, "else"));
  EXPECT(w.desk->answer("where", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet());
  EXPECT(!w.desk->fill().messages.empty() && w.desk->fill().messages.back().kind == "bad");  // nothing there to download
  EXPECT(!w.game_state("kite").installed);
}

TEST(app_install_group) {
  World w("group");
  w.release("lark", "lark-v1.2.0", "Lark"), w.release("kite", "kite-v2.0.0", "Kite");
  w.start();
  const auto a = w.ask("install", kLark);
  EXPECT(w.desk->answer("needs", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet());
  SAID(w.question(), "");
}

TEST(app_update) {
  World w("update");
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.release("kite", "kite-v2.0.0", "Kite");
  w.game("moth", World::status("moth", "ready"));
  w.start();
  SAID(w.act("update", kLark), "not_installed"), SAID(w.act("update", kMoth), "no_release");
  SAID(w.act("install", kKite), "no_release");
  SAID(w.act("update_all", "{\"games\": [\"nobody\"], \"launcher\": false}"), "bad_input");
  SAID(w.act("update_all", "{\"games\": [], \"launcher\": false}"), "bad_input");
  SAID(w.act("update_all", "{\"games\": [\"moth\"], \"launcher\": false}"), "no_release");
  SAID(w.act("update_all", "{\"games\": [], \"launcher\": true}"), "no_release");
  // While it runs, it waits; asked twice, the same; dropped by its name.
  SAID(w.act("play", kKite), "ok");
  SAID(w.act("update_all", "{\"games\": [\"kite\"], \"launcher\": false}"), "running");
  SAID(w.act("update", kKite), "held"), SAID(w.act("update", kKite), "held");
  SAID(w.act("cancel", "{\"job\": \"b.kite\"}"), "ok"), SAID(w.act("cancel", "{\"job\": \"b.kite\"}"), "too_late");
  write(w.root / "games" / "Red Kite" / "stop", "x");
  EXPECT(w.until([&] { return w.game_state("kite").running.empty(); }));
  EXPECT(!w.game_state("kite").update->held);
  SAID(w.act("update", kKite), "ok j");
  EXPECT(w.quiet());
  // UPDATE ALL's rows stay until they are closed, and nothing waits for that.
  SAID(w.act("update_all", "{\"games\": [\"kite\"], \"launcher\": false}"), "ok");
  std::string row;
  EXPECT(w.until([&] {
    const auto jobs = w.desk->fill().jobs;
    return jobs.size() == 1 && jobs[0].status == "failed" && !(row = jobs[0].id).empty();
  }));
  SAID(w.act("job_close", "{\"job\": \"" + row + "\"}"), "ok"), SAID(w.act("job_close", "{\"job\": \"" + row + "\"}"), "ok");
  EXPECT(w.desk->fill().jobs.empty());
}

TEST(app_cancel) {
  World w("cancel");
  w.game("kite", World::status("kite", "missing"));
  w.put("kite", "describe", "{\"done\": true, \"ok\": true, \"title\": \"Kite\", \"find_words\": \"Show us.\", \"pick_words\": \"a file\"}");
  w.put("kite", "look", "{\"done\": true, \"ok\": true, \"words\": \"A copy.\"}"), w.put("kite", "hold-look", "x");
  w.start();
  SAID(w.act("cancel", "{}"), "bad_input"), SAID(w.act("cancel", "{\"job\": \"j1\"}"), "too_late"), SAID(w.act("cancel", "{\"group\": \"g9\"}"), "too_late");
  SAID(w.act("files_open", kKite), "ok");
  const auto a = w.ask("files_pick", "{\"kind\": \"file\"}");
  w.desk->picks((w.root / "K.zip").string());
  SAID(w.of(a), "ok j");
  const std::string job = w.desk->fill().jobs.at(0).id;
  SAID(w.act("files_search", "{}"), "busy"), SAID(w.act("job_close", "{\"job\": \"" + job + "\"}"), "busy");
  SAID(w.act("unlink", kKite), "busy"), SAID(w.act("check_updates", "{}"), "busy");
  SAID(w.act("cancel", "{\"job\": \"" + job + "\"}"), "ok");
  EXPECT(w.quiet());
  SAID(w.act("cancel", "{\"job\": \"" + job + "\"}"), "too_late");
  EXPECT(w.desk->fill().finder.has_value());
}

// Once the files of an install go in, no CANCEL is offered, and one sent all the same is told so (BT-255).
TEST(app_no_cancel_while_the_files_go_in) {
  World w("goes_in");
  w.installed(World::status("kite", "ready"), "kite-v1.0.0");
  w.start();
  std::atomic<bool> go{false};
  w.desk->goes_in("kite", &go);
  EXPECT(w.until([&] {
    const auto jobs = w.desk->fill().jobs;
    return jobs.size() == 1 && !jobs[0].can_cancel;
  }));
  SAID(w.act("cancel", "{\"job\": \"" + w.desk->fill().jobs.at(0).id + "\"}"), "too_late");
  go = true;
  EXPECT(w.quiet());
}

TEST(app_uninstall) {
  World w("uninstall");
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.game("moth", World::status("moth", "ready"));
  w.start();
  SAID(w.act("uninstall", kLark), "not_installed"), SAID(w.act("uninstall", kMoth), "no_uninstaller");
  SAID(w.act("play", kKite), "ok"), SAID(w.act("uninstall", kKite), "running");
  write(w.root / "games" / "Red Kite" / "stop", "x");
  EXPECT(w.until([&] { return w.game_state("kite").running.empty(); }));
  auto a = w.ask("uninstall", kKite);
  SAID(w.question(), "uninstall");
  EXPECT(w.desk->answer("uninstall", "no"));
  SAID(w.of(a), "declined");
  EXPECT(w.game_state("kite").installed.has_value());
  a = w.ask("uninstall", kKite);
  EXPECT(!w.desk->answer("uninstall", "all"));  // none of its files are ours to remove
  EXPECT(w.desk->answer("uninstall", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet());
  EXPECT(!w.game_state("kite").installed && !fs::exists(w.root / "games" / "Red Kite" / World::program("kite")));
}

// A game whose name is its key but for capitals, installed by an older launcher in <games>/<key>. Where the two names are
// one folder (Mac, Windows) it is in its place already: nothing moves, nothing goes. Where they are two it stays in use as
// ever, and once a new copy is in <games>/<name> the older one goes.
TEST(app_names_that_differ_by_capitals) {
  World w("capitals");
  const fs::path games = w.root / "games";
  w.installed(World::status("moth", "ready"), "moth-v1.0.0", "moth", "moth");
  write(games / "moth" / "saves" / "one.sav", "mine");
  const bool one_folder = fs::exists(games / "MOTH");
  for (int start = 0; start < 2; ++start) {
    w.start();
    EXPECT(w.game_state("moth").installed.has_value() && w.game_state("moth").status == "ready");
    EXPECT(fs::exists(games / "moth" / World::program("moth")) && read(games / "moth" / "saves" / "one.sav") == "mine");
  }
  w.installed(World::status("moth", "ready"), "moth-v1.0.0", "moth", "Moth");
  w.start();
  EXPECT(w.game_state("moth").installed.has_value() && fs::exists(games / "Moth" / World::program("moth")));
  EXPECT(fs::exists(games / "moth") == one_folder);
  EXPECT(read(games / "Moth" / "saves" / "one.sav") == "mine");
}

TEST(app_locate_unlink) {
  World w("locate");
  w.game("kite", World::status("kite", "ready"), false), w.game("moth", World::status("moth", "ready"));
  w.start();
  SAID(w.act("unlink", kKite), "not_installed");
  auto a = w.ask("locate", kKite);
  EXPECT(w.desk->pick != 0 && w.desk->fill().picking);
  w.desk->picks_none();
  SAID(w.of(a), "declined");
  a = w.ask("locate", kKite);
  w.desk->picks((w.at("moth") / World::program("moth")).string());
  SAID(w.of(a), "not_this_game");
  EXPECT(has(w.last_message(), "not_this_game: That isn't the rebuilt Red Kite."));
  a = w.ask("locate", kKite);
  w.desk->picks((w.at("kite") / World::program("kite")).string());
  SAID(w.of(a), "ok");
  SAID(w.game_state("kite").installed->from, "linked");
  SAID(w.act("unlink", kKite), "ok"), SAID(w.act("unlink", kKite), "not_installed");
  EXPECT(!w.game_state("kite").installed);
}

// Another file than its list says: refused. One nothing says anything about: asked, then where.
TEST(app_install_file) {
  World w("file");
  w.start();
#if defined(_WIN32)
  const std::string name = "Kite-kite-v1.0.0-win64.zip";
#elif defined(__APPLE__)
  const std::string name = "Kite-kite-v1.0.0-mac.dmg";
#else
  const std::string name = "Kite-kite-v1.0.0-x86_64.AppImage";
#endif
  const fs::path file = w.root / "down" / name;
  write(file, "not much of a game"), write(w.root / "down" / "SHA256SUMS", std::string(64, 'b') + "  " + name + "\n");
  auto a = w.ask("install_file", kKite);
  w.desk->picks_none();
  SAID(w.of(a), "declined");
  a = w.ask("install_file", kKite);
  w.desk->picks(file.string());
  SAID(w.of(a), "damaged");
  fs::remove(w.root / "down" / "SHA256SUMS");
  a = w.ask("install_file", kKite);
  w.desk->picks(file.string());
  EXPECT(w.until([&] { return w.question() == "unchecked_file"; }));
  EXPECT(a->times == 0);
  EXPECT(w.desk->answer("unchecked_file", "no"));
  SAID(w.of(a), "declined");
  a = w.ask("locate", kKite);  // the same way in for a release's file
  w.desk->picks(file.string());
  EXPECT(w.until([&] { return w.question() == "unchecked_file"; }));
  EXPECT(w.desk->answer("unchecked_file", "yes"));
  SAID(w.question(), "where");
  EXPECT(w.desk->answer("where", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet() && !w.game_state("kite").installed);
}

TEST(app_open) {
  World w("open");
  w.game("kite", World::status("kite", "ready"));
  w.start();
  SAID(w.act("open_folder", kLark), "not_installed"), SAID(w.act("open_folder", kKite), "ok"), SAID(w.act("open_folder", "{\"game\": \"data\"}"), "ok");
  SAID(w.act("open_link", "{\"item\": \"kite\", \"link\": \"credit\"}"), "ok");
  SAID(w.act("open_link", "{\"item\": \"kite\", \"link\": \"shop\"}"), "no_link"), SAID(w.act("open_link", "{\"item\": \"lark\", \"link\": \"credit\"}"), "no_link");
  SAID(w.act("open_link", "{\"item\": \"https://example.invalid\", \"link\": \"credit\"}"), "no_link");
  EXPECT(w.desk->opened.size() == 3);
  if (w.desk->opened.size() == 3) {
    std::error_code ec;
    EXPECT(fs::equivalent(w.desk->opened[0], w.at("kite"), ec) && w.desk->opened[1] == w.o.write_dir && w.desk->opened[2] == "https://example.invalid/wind");
  }
}

// The signed list's banner: its items as a page gets them, their pictures and their links.
TEST(app_banner) {
  World w("banner");
  w.start();
  EXPECT(w.desk->fill().banner.empty());
  const fs::path cache = fs::path(w.o.write_dir) / "catalog";
  fs::create_directories(cache);
  write(cache / "kites.png", "a picture");
  const std::string sum = rekit::sha256_path_hex(cache / "kites.png");
  rekit::Catalog c = upgrades::update::active_catalog();
  const rekit::Catalog before = c;
  c.launcher_banner = {{"kites", "Kites", "One line.", "https://example.invalid/kites", "", {{"wide", "kites.png", sum}, {"small", "none.png", sum}}},
                       {"kite", "Named as a game", "", "", "", {}},
                       {"gone", "Gone", "", "https://example.invalid/gone", "2026-01-01", {}},
                       {"last", "Its last day", "", "https://example.invalid/last", "2026-01-02", {}}};
  set("MEADOW_TODAY", "2026-01-02");
  EXPECT(upgrades::update::replace_catalog(c));
  auto is = w.desk->fill().banner;
  EXPECT(is.size() == 3);
  if (is.size() == 3) {
    EXPECT(is[0].id == "kites" && is[0].title == "Kites" && is[0].words == "One line." && is[0].link && is[1].id == "kite" && !is[1].link && is[2].id == "last");
    EXPECT(is[0].art.size() == 1 && is[0].art[0].first == "wide" && is[0].art[0].second == "launcher://art/banner/kites/wide-" + sum.substr(0, 8));
  }
  const std::string json = state::to_json(w.desk->fill());
  EXPECT(has(json, "\"link\": \"web\"") && !has(json, "example.invalid/kites"));  // a page never gets the address

  const auto link = [&](const char* item, const char* name) { return w.act("open_link", std::string("{\"item\": \"") + item + "\", \"link\": \"" + name + "\"}"); };
  w.desk->opened.clear();
  SAID(link("kites", "web"), "ok"), SAID(link("last", "web"), "ok");
  SAID(link("gone", "web"), "no_link"), SAID(link("kite", "web"), "no_link"), SAID(link("kites", "credit"), "no_link");
  SAID(link("https://example.invalid/kites", "web"), "no_link"), SAID(link("kites", "https://example.invalid/kites"), "no_link");
  EXPECT((w.desk->opened == std::vector<std::string>{"https://example.invalid/kites", "https://example.invalid/last"}));

  // Put away: one, or all of it. The next launcher on this folder knows it too.
  const auto hidden = [&] {
    std::string s = w.desk->fill().banner_hidden ? "all:" : "";
    for (const auto& i : w.desk->fill().banner) s += i.hidden ? "-" : "+";
    return s;
  };
  EXPECT(hidden() == "+++");
  SAID(w.act("banner_hide", "{\"hidden\": true, \"item\": \"kite\"}"), "ok");
  EXPECT(hidden() == "+-+" && read(fs::path(w.o.write_dir) / "banner-hidden.txt") == "kite\n");
  SAID(w.act("banner_hide", "{\"hidden\": true, \"item\": \"gone\"}"), "bad_input"), SAID(w.act("banner_hide", "{\"hidden\": true, \"item\": \"*\"}"), "bad_input");
  SAID(w.act("banner_hide", "{\"hidden\": true}"), "ok");
  EXPECT(hidden() == "all:+-+");
  w.start();
  EXPECT(hidden() == "all:+-+");
  SAID(w.act("banner_hide", "{\"hidden\": false}"), "ok"), SAID(w.act("banner_hide", "{\"hidden\": false, \"item\": \"kite\"}"), "ok");
  EXPECT(hidden() == "+++");

  // A picture that isn't the list's any more, then is again.
  write(cache / "kites.png", "another picture");
  EXPECT(w.desk->fill().banner.at(0).art.empty());
  write(cache / "kites.png", "a picture");
  EXPECT(w.desk->fill().banner.at(0).art.size() == 1);
  set("MEADOW_TODAY", "");
  EXPECT(upgrades::update::replace_catalog(before) && w.desk->fill().banner.empty());
}

TEST(app_configure) {
  World w("configure");
  w.game("kite", World::status("kite", "ready", ", \"configure\": 1")), w.game("moth", World::status("moth", "ready"));
  w.start();
  SAID(w.act("configure", kLark), "not_installed"), SAID(w.act("configure", kMoth), "too_old");
  SAID(w.act("configure", kKite), "ok"), SAID(w.act("configure", kKite), "running"), SAID(w.act("play", kKite), "running");
  w.put("kite", "stop", "x");
  EXPECT(w.until([&] { return w.game_state("kite").running.empty(); }));
  EXPECT(has(w.asked("kite"), "--setup --configure") && !has(w.asked("kite"), "PLAY"));
}

// A game on the kit's contract: its files found by its own search, picked, passed over, and copied in.
TEST(app_files) {
  World w("files");
  w.game("kite", World::status("kite", "missing")), w.game("moth", World::status("moth", "ready", ", \"x\": 0"));
  write(w.at("moth") / "status", "{\"kit\": 1, \"game\": \"moth\", \"version\": \"1.0.0\", \"files\": {\"state\": \"missing\"}}");
  w.put("kite", "describe", "{\"done\": true, \"ok\": true, \"title\": \"Kite\", \"find_words\": \"Show us.\", \"pick_words\": \"a file\", \"folders\": false}");
  w.put("kite", "search", "{\"done\": true, \"ok\": false, \"summary\": \"\"}");
  w.put("kite", "look", "{\"done\": true, \"ok\": true, \"words\": \"A copy.\", \"into\": \"/user/kite\"}");
  w.put("kite", "install", "{\"done\": true, \"ok\": true, \"where\": \"/user/kite\", \"summary\": \"Kite is set up.\"}");
  w.start();
  SAID(w.act("files_open", kLark), "not_installed"), SAID(w.act("files_open", kMoth), "too_old");
  for (const char* n : {"files_search", "files_pick", "files_use", "files_add"})
    SAID(w.act(n, std::string(n) == "files_search" ? "{}" : std::string(n) == "files_use" ? "{\"found\": \"c1\"}" : "{\"kind\": \"file\"}"), "bad_input");
  SAID(w.act("files_close", kKite), "ok");
  SAID(w.act("files_open", kKite), "ok");
  EXPECT(w.desk->fill().finder && w.desk->fill().finder->game == "kite" && w.desk->fill().finder->words == "Show us.");
  EXPECT(!w.desk->fill().finder->in_use && !w.desk->fill().finder->keeps_data);
  SAID(w.act("files_pick", "{\"kind\": \"disc\"}"), "bad_input"), SAID(w.act("files_pick", "{\"kind\": \"folder\"}"), "bad_input");
  SAID(w.act("files_use", "{\"found\": \"c1\"}"), "bad_input"), SAID(w.act("files_add", "{\"kind\": \"file\"}"), "bad_input");
  // Nothing found: said, and no file window opened by itself.
  SAID(w.act("files_search", "{}"), "ok j");
  EXPECT(w.until([&] { return w.desk->fill().finder && w.desk->fill().finder->searched && !w.desk->fill().finder->searching; }));
  EXPECT(w.desk->pick == 0 && has(w.last_message(), "Not found on this computer"));
  auto a = w.ask("files_pick", "{\"kind\": \"file\"}");
  w.desk->picks_none();
  SAID(w.of(a), "declined");
  EXPECT(w.desk->fill().finder.has_value());
  for (const char* choice : {"no", "yes"}) {
    a = w.ask("files_pick", "{\"kind\": \"file\"}");
    w.desk->picks((w.root / "K.zip").string());
    SAID(w.of(a), "ok j");
    EXPECT(w.until([&] { return w.question() == "use_files"; }));
    SAID(w.act("play", kKite), "busy");
    if (choice[0] == 'y') w.put("kite", "status", World::status("kite", "ready"));
    EXPECT(w.desk->answer("use_files", choice));
    EXPECT(w.desk->fill().finder.has_value() == (choice[0] == 'n'));
  }
  EXPECT(w.quiet() && w.until([&] { return w.game_state("kite").status == "ready"; }));
  EXPECT(has(w.last_message(), "Kite is set up.") && has(w.asked("kite"), "--setup --install"));
  SAID(w.act("files_open", kKite), "ok"), SAID(w.act("files_close", kMoth), "ok");
  EXPECT(w.desk->fill().finder && w.desk->fill().finder->in_use == "In use: /copy/kite");
  EXPECT(w.desk->fill().finder.has_value());
  SAID(w.act("files_close", kKite), "ok");
  EXPECT(!w.desk->fill().finder);
}

// The older path's: its copies listed, one of them used, and what it lacks added from its disc.
TEST(app_files_copies) {
  World w("copies");
  fs::create_directories(w.root / "a"), fs::create_directories(w.root / "b");
  const auto where = [&](const char* d) { return (w.root / d).generic_string(); };
  const std::string said = "{\"kit\": 1, \"game\": \"mw3\", \"version\": \"1.0.0\", \"files\": {\"state\": \"ready\", \"where\": \"" + where("a") +
                           "\", \"data\": \"1.2\", \"lacks\": [\"music\"]}, \"setup\": 1, \"play\": 1, \"first_run\": {\"pending\": []}}";
  w.game("mw3", said);
  w.put("mw3", "copies", "{\"done\": false, \"copy\": \"" + where("a") + "\", \"data\": \"1.2\", \"in_use\": true, \"missing\": [\"music\"]}\n{\"done\": false, \"copy\": \"" + where("b") +
                             "\", \"data\": \"1.1\", \"in_use\": false, \"missing\": []}\n{\"done\": true, \"ok\": true}");
  w.put("mw3", "look", "{\"done\": true, \"ok\": true, \"words\": \"A copy.\"}");
  w.put("mw3", "add", "{\"done\": true, \"ok\": true, \"summary\": \"Music added.\"}");
  w.start();
  SAID(w.act("files_open", kOak), "ok"), SAID(w.act("files_search", "{}"), "ok");
  EXPECT(w.until([&] { return w.desk->fill().finder && w.desk->fill().finder->found.size() == 2; }));
  const auto f = *w.desk->fill().finder;
  EXPECT(f.in_use == "Using MechWarrior 3 1.2 at " + w.desk->used() + ". No music." && f.keeps_data);
  EXPECT(has(f.copies_words, "Pick the copy") && !f.file_words.empty() && !f.folder_words.empty());
  SAID(w.act("files_use", "{\"found\": \"c3\"}"), "bad_input"), SAID(w.act("files_use", "{\"found\": \"b\"}"), "bad_input");
  SAID(w.act("files_use", "{\"found\": \"c1\"}"), "ok");  // in use already
  SAID(w.act("files_use", "{\"found\": \"c2\"}"), "ok j");
  EXPECT(w.until([&] { return w.question() == "use_files"; }));
  EXPECT(w.desk->answer("use_files", "other") && w.desk->pick != 0);  // another than the found one
  w.desk->picks_none();
  SAID(w.question(), "");
  SAID(w.act("files_add", "{\"kind\": \"cd\"}"), "bad_input");
  auto a = w.ask("files_add", "{\"kind\": \"folder\"}");
  EXPECT(w.desk->folder);
  w.desk->picks(where("b"));
  SAID(w.of(a), "ok j");
  EXPECT(w.until([&] { return w.question() == "no_music"; }));  // it lacks it still, says its status
  EXPECT(w.desk->answer("no_music", "file") && w.desk->pick != 0);
  w.desk->picks_none();
  EXPECT(w.desk->answer("no_music", "no"));
}

TEST(app_files_download) {
  World w("download");
  w.game("moth", World::status("moth", "missing")), w.game("kite", World::status("kite", "missing"));
  w.start();
  SAID(w.act("files_download", kLark), "not_installed"), SAID(w.act("files_download", kKite), "bad_input");
  auto a = w.ask("files_download", kMoth);
  SAID(w.question(), "where");
  EXPECT(w.desk->answer("where", "no"));
  SAID(w.of(a), "declined");
  a = w.ask("files_download", kMoth);
  EXPECT(w.desk->answer("where", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet());
  const auto g = w.game_state("moth");
  EXPECT(g.problem.has_value());
  EXPECT(std::any_of(g.can.begin(), g.can.end(), [](const auto& c) { return c.action == "files_download" && c.can; }));  // and again
}

// After an install: its program is asked first, on a thread.
TEST(app_files_download_after_an_install) {
  World w("download_after");
  w.game("moth", World::status("moth", "missing"));
  w.start();
  SAID(w.act("message_close", "{\"id\": 1}"), "ok");  // by name from here on
  w.until([] { return false; }, 50);
  w.put("moth", "hold-status", "x");
  const auto began = std::chrono::steady_clock::now();
  EXPECT(w.desk->files_after_install("moth") && std::chrono::steady_clock::now() - began < std::chrono::seconds(1));
  EXPECT(w.quiet());
  w.free("moth", "hold-status");
  EXPECT(w.until([&] { return !w.desk->fill().jobs.empty(); }));
  EXPECT(w.quiet() && has(w.asked("moth"), "--setup"));
  // One that gives no answer: left, and asked once more only.
  w.free("moth", "status");
  w.until([] { return false; }, 50);
  EXPECT(w.desk->files_after_install("moth") && w.quiet());
  w.until([] { return false; }, 500);
  EXPECT(w.desk->fill().jobs.empty());
}

TEST(app_notes) {
  World w("notes");
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.release("kite", "kite-v2.0.0", "Kite");
  w.start();
  const auto a = w.ask("notes_get", kKite);
  SAID(w.of(a), "ok");
  EXPECT(has(a->said, "\"notes\": [") && has(a->said, "Faster") && has(a->said, "\"credit\": "));
  fs::remove(w.root / "rel" / "lark.json");
  SAID(w.act("check_updates", "{}"), "ok");
  SAID(w.act("notes_get", kLark), "offline");
}

TEST(app_settings) {
  World w("settings");
  w.start();
  const auto on = [&] { return w.desk->fill().settings.at(0).value; };
  const std::string key = "\"key\": \"" + w.desk->fill().settings.at(0).key + "\"";
  const bool usual = on();
  SAID(w.act("setting_set", "{" + key + ", \"value\": " + (usual ? "false" : "true") + "}"), "ok");
  EXPECT(on() != usual && has(read(fs::path(w.o.write_dir) / "launcher-settings.json"), w.desk->fill().settings.at(0).key));
  SAID(w.act("setting_reset", "{" + key + "}"), "ok");
  EXPECT(on() == usual);
  SAID(w.act("setting_set", "{" + key + ", \"value\": 1}"), "bad_input"), SAID(w.act("setting_set", "{" + key + ", \"value\": null}"), "bad_input");
  SAID(w.act("setting_set", "{\"key\": \"connect_seconds\", \"value\": true}"), "bad_input");  // none a page is shown
  SAID(w.act("setting_set", "{" + key + ", \"value\": true, \"game\": \"kite\"}"), "bad_input"), SAID(w.act("setting_reset", "{\"key\": \"x\"}"), "bad_input");
  EXPECT(on() == usual);
}

TEST(app_controls) {
  World w("controls");
  const std::string file = (w.root / "kite-controls.toml").generic_string();
  w.game("kite", World::status("kite", "ready", ", \"controls\": 1")), w.game("moth", World::status("moth", "ready"));
  w.put("kite", "controls", "{\"kit\": 1, \"controls\": {\"file\": \"" + file + "\", \"entries\": [{\"id\": \"a\", \"label\": \"A\", \"kind\": \"button\", \"skippable\": true}]}}");
  w.start();
  SAID(w.act("controls_open", kLark), "not_installed"), SAID(w.act("controls_open", kMoth), "too_old");
  SAID(w.act("controls_start", "{\"device\": \"d0\"}"), "bad_input"), SAID(w.act("controls_cancel", "{}"), "ok"), SAID(w.act("controls_close", "{}"), "ok");
  SAID(w.act("play", kKite), "ok");
  SAID(w.act("controls_open", kKite), "ok");  // while it runs too
  EXPECT(w.desk->fill().controls && w.desk->fill().controls->game == "kite");
  SAID(w.act("controls_start", "{\"device\": \"d0\"}"), "running");
  w.put("kite", "stop", "x");
  EXPECT(w.until([&] { return w.game_state("kite").running.empty(); }));
  EXPECT(w.desk->fill().controls.has_value());
  SAID(w.act("controls_start", "{\"device\": \"d7\"}"), "bad_input"), SAID(w.act("controls_start", "{\"device\": \"keys\"}"), "bad_input");
  SAID(w.act("controls_start", "{\"device\": \"d0\", \"game\": \"moth\"}"), "bad_input");
  SAID(w.act("controls_start", "{\"device\": \"d0\", \"game\": \"kite\"}"), "ok"), SAID(w.act("controls_start", "{\"device\": \"d0\"}"), "busy");
  EXPECT(w.desk->fill().controls->setting_up && !w.desk->fill().controls->setting_up->hold);
  w.desk->key("a", true), SDL_Delay(20);
  const auto held = w.desk->fill().controls->setting_up->hold;
  EXPECT(held && *held > 0 && *held < 1);
  SAID(w.act("controls_cancel", "{}"), "ok");
  EXPECT(w.desk->fill().controls && !w.desk->fill().controls->setting_up);
  SAID(w.act("controls_close", "{}"), "ok");
  EXPECT(!w.desk->fill().controls);
  w.put("kite", "controls", "no");
  SAID(w.act("controls_open", kKite), "failed");
  EXPECT(!w.desk->fill().controls);
}

TEST(app_data_move) {
  World w("data");
  w.game("mw3", World::status("mw3", "ready"));
  write(w.root / "usual" / "Launcher" / "pilot.sav", "x");
  w.start();
  SAID(w.act("data_move", "{\"to\": \"there\"}"), "bad_input");
  SAID(w.act("data_move", "{\"to\": \"usual\"}"), "bad_input");  // it is there
  auto a = w.ask("data_move", "{\"to\": \"pick\"}");
  EXPECT(w.desk->folder);
  w.desk->picks_none();
  SAID(w.of(a), "declined");
  a = w.ask("data_move", "{\"to\": \"pick\"}");
  fs::create_directories(w.root / "away");
  w.desk->picks((w.root / "away").string());
  SAID(w.question(), "move_data");
  EXPECT(w.desk->answer("move_data", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.until([&] { return w.question() == "remove_old_data"; }));
  EXPECT(has(w.desk->fill().data_folders.at(0).folder, "away"));
  EXPECT(w.desk->answer("remove_old_data", "no"));
  EXPECT(fs::exists(w.root / "usual" / "Launcher" / "pilot.sav") && w.question().empty());
}

// Pirate's Moon's own.
TEST(app_data_move_of_the_other_game) {
  World w("data_pine");
  w.game("pm", World::status("pm", "ready"));
  write(w.root / "usual" / "Pine" / "pilot.sav", "x");
  w.start();
  SAID(w.act("data_move", "{\"to\": \"usual\", \"game\": \"kite\"}"), "bad_input");
  auto a = w.ask("data_move", "{\"to\": \"pick\", \"game\": \"pm\"}");
  fs::create_directories(w.root / "away_pine");
  w.desk->picks((w.root / "away_pine").string());
  SAID(w.question(), "move_data");
  EXPECT(w.desk->answer("move_data", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.until([&] { return w.question() == "remove_old_data"; }));
  EXPECT(has(w.desk->fill().data_folders.at(1).folder, "away_pine") && !has(w.desk->fill().data_folders.at(0).folder, "away_pine"));
  EXPECT(w.desk->answer("remove_old_data", "no"));
  EXPECT(read(w.root / "away_pine" / "pilot.sav") == "x");
}

// Another launcher on the same data folder.
TEST(app_another_launcher) {
  World w("another");
  using core::Locks;
  Locks other;
  EXPECT(other.open(w.o.write_dir));
  w.installed(World::status("kite", "ready"), "kite-v1.0.0");
  w.release("kite", "kite-v2.0.0", "Kite"), w.release("moth", "moth-v1.0.0", "Moth");
  write(w.root / "games" / "Red Kite" / rekit::kGameFolderMark, kMark);
  write(w.root / "games" / "Red Kite" / ".rebuild-part" / ".rebuild-staging", "");  // an install under way there
  auto theirs = other.change("kite", Locks::kUpdated);
  w.start();
  EXPECT(fs::exists(w.root / "games" / "Red Kite" / ".rebuild-part"));  // not tidied away under it
  const auto can = [&](const char* game, const char* action) {
    for (const auto& c : w.game_state(game).can)
      if (c.action == action) return c.can ? std::string("can") : c.code;
    return std::string("none");
  };
  SAID(can("kite", "play"), "busy_elsewhere"), SAID(can("kite", "update"), "busy_elsewhere"), SAID(can("moth", "install"), "can");
  SAID(w.act("play", kKite), "busy_elsewhere"), SAID(w.act("uninstall", kKite), "busy_elsewhere");
  SAID(w.last_message(), "busy_elsewhere: Red Kite is being updated by another launcher. Try again when it has ended.");
  theirs = {};
  EXPECT(w.until([&] { return can("kite", "play") == "can"; }));
  EXPECT(!fs::exists(w.root / "games" / "Red Kite" / ".rebuild-part"));  // left behind: put right by who comes next
  // Installed there while this one is open: it appears by itself.
  theirs = other.change("moth", Locks::kInstalled);
  EXPECT(w.until([&] { return can("moth", "install") == "busy_elsewhere"; }));
  w.installed(World::status("moth", "ready"), "moth-v1.0.0", "moth", "Moth");
  theirs = {};
  EXPECT(w.until([&] { return w.game_state("moth").installed.has_value() && w.game_state("moth").status == "ready"; }));
  // Seen at once, not only a second later.
  theirs = other.change("kite", Locks::kRemoved);
  SAID(w.act("play", kKite), "busy_elsewhere");
  theirs = {};
  EXPECT(w.until([&] { return can("kite", "play") == "can"; }));
  // It runs there: this one plays it too, but does not change it.
  theirs = other.play("kite");
  SAID(w.act("play", kKite), "ok");
  w.put("kite", "stop", "x"), write(w.root / "games" / "Red Kite" / "stop", "x");
  EXPECT(w.until([&] { return w.game_state("kite").running.empty(); }));
  SAID(w.act("update", kKite), "running");
  SAID(w.act("update_all", "{\"games\": [\"kite\"], \"launcher\": false}"), "ok");
  EXPECT(w.until([&] {
    const auto jobs = w.desk->fill().jobs;
    return jobs.size() == 1 && jobs[0].status == "skipped" && has(jobs[0].words, "running");
  }));
}

// A launcher killed half way through an update or an uninstall: the copy's own files are put aside, its lock is gone.
TEST(app_another_launcher_killed_half_way) {
  World w("another_killed");
  core::Locks other;
  EXPECT(other.open(w.o.write_dir));
  w.installed(World::status("kite", "ready"), "kite-v1.0.0");
  const fs::path in = w.root / "games" / "Red Kite", aside = in / ".rebuild-old";
  write(in / rekit::kGameFolderMark, kMark), write(aside / ".rebuild-staging", "");
  for (const std::string& n : {std::string("rebuild-game.txt"), World::program("kite")}) fs::rename(in / n, aside / n);
  auto theirs = other.change("kite", core::Locks::kUpdated);
  w.start();
  EXPECT(!w.game_state("kite").installed && fs::exists(aside / "rebuild-game.txt"));  // left alone: it may be at it still
  w.until([] { return false; }, 1500);
  EXPECT(fs::exists(aside / "rebuild-game.txt"));
  theirs = {};
  EXPECT(w.until([&] { return w.game_state("kite").installed && w.game_state("kite").status == "ready"; }));
  EXPECT(fs::exists(in / "rebuild-game.txt") && !fs::exists(aside));
}

// Updates that come by themselves (BT-266): what a page is told, one job for each game and for the launcher.
TEST(app_quiet_updates) {
  World w("quiet_updates");
  struct On {
    On() { set("MEADOW_UPDATE_STAGE", "1"); }
    ~On() { set("MEADOW_GAMES_AUTO_UPDATE", ""), set("MEADOW_UPDATE_STAGE", ""); }
  } on;
  const auto quiet = [&](const char* id) {
    for (const state::Job& j : w.desk->fill().jobs)
      if (j.id == std::string("b.") + id) return j;
    state::Job none;
    return none.status.clear(), none;
  };
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.release("kite", "kite-v2.0.0", "Kite");
  write(w.root / "games" / "Red Kite" / rekit::kGameFolderMark, kMark);
  w.game("moth", World::status("moth", "ready")), w.release("moth", "moth-v2.0.0", "Moth");
  w.self_release("v9.0.0");
  w.start();
  set("MEADOW_GAMES_AUTO_UPDATE", "1");
  // Under way. Asked for then, it is joined: the same job, no second one.
  state::Job comes = quiet("kite");
  for (int k = 0; k < 5000 && comes.status != "working"; ++k) w.desk->answers(), w.desk->step(), comes = quiet("kite");
  EXPECT(comes.background && comes.kind == "update" && comes.from == "1.0.0" && comes.to == "2.0.0" && comes.code == "background");
  auto a = w.ask("update", kKite);
  EXPECT(a->said == "{\"ok\":true,\"job\":\"b.kite\"}");
  // It fails: why, and the player's own try instead, one at a time.
  EXPECT(w.until([&] { return quiet("kite").status == "failed"; }));
  const state::Job failed = quiet("kite");
  EXPECT(failed.to == "2.0.0" && failed.error && !failed.words.empty() && failed.error->words == failed.words && failed.words.back() == '.');
  EXPECT(w.last_message().empty());
  SAID(w.act("update", kKite), "ok j");
  EXPECT(quiet("kite").id.empty());
  EXPECT(w.until([&] { return quiet("kite").status == "failed"; }));  // that failed too
  // The player's hand is needed: a linked copy; a launcher that isn't installed.
  EXPECT(quiet("moth").status == "waiting" && quiet("moth").code == "needs_player" && !quiet("moth").words.empty() && quiet("moth").to == "2.0.0");
#if defined(_WIN32)
  EXPECT(w.until([&] { return quiet("launcher").status == "failed"; }) && quiet("launcher").error);  // a build's zip can be put in place here
#else
  EXPECT(w.until([&] { return quiet("launcher").status == "waiting"; }) && quiet("launcher").code == "needs_player");
#endif
  EXPECT(quiet("launcher").kind == "launcher_update" && !quiet("launcher").game && quiet("launcher").to == "9.0.0");
  SAID(w.act("job_close", "{\"job\": \"b.kite\"}"), "ok");
  EXPECT(quiet("kite").id.empty());
  // Another launcher is at one.
  core::Locks other;
  EXPECT(other.open(w.o.write_dir));
  auto theirs = other.change("kite", core::Locks::kUpdated);
  EXPECT(w.until([&] { return quiet("kite").code == "busy_elsewhere"; }) && quiet("kite").status == "waiting");
  theirs = {};
  // Off: nothing of it. Each switch has its own part.
  SAID(w.act("setting_set", "{\"key\": \"update_games_automatically\", \"value\": false}"), "ok");
  EXPECT(quiet("moth").id.empty() && !quiet("launcher").id.empty());
  SAID(w.act("setting_set", "{\"key\": \"update_launcher_automatically\", \"value\": false}"), "ok");
  EXPECT(quiet("launcher").id.empty());
  SAID(w.act("setting_reset", "{\"key\": \"update_launcher_automatically\"}"), "ok"), SAID(w.act("setting_reset", "{\"key\": \"update_games_automatically\"}"), "ok");
}

#if defined(__APPLE__)
// macOS may forbid the launcher to change its own app (BT-280): what to do about it, and no download. Other reasons keep
// their words.
TEST(app_update_says_when_macos_forbids_it) {
  World w("mac_forbids");
  const fs::path app = w.root / "Apps" / "Meadow.app";
  write(app / "Contents" / "MacOS" / "meadow", "old");
  struct On {
    On() { set("MEADOW_UPDATE_STAGE", "1"); }
    ~On() { for (const char* k : {"MEADOW_UPDATE_STAGE", "MEADOW_UPDATE_TARGET", "MEADOW_UPDATE_ACCESS"}) set(k, ""); }
  } on;
  set("MEADOW_UPDATE_TARGET", app.string());
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.release("kite", "kite-v2.0.0", "Kite"), w.self_release("v9.0.0");
  const auto quiet = [&] {
    for (const state::Job& j : w.desk->fill().jobs)
      if (j.id == "b.launcher") return j;
    return state::Job{};
  };
  set("MEADOW_UPDATE_ACCESS", std::to_string(EACCES));  // a folder that isn't the player's
  w.start();
  EXPECT(w.until([&] { return quiet().status == "waiting"; }));
  const std::string other = quiet().words;
  EXPECT(other == "It can't be updated by itself where it is.");
  set("MEADOW_UPDATE_ACCESS", ""), ::chflags((app / "Contents").c_str(), UF_IMMUTABLE);  // one locked in the Finder: the same error number
  EXPECT(::access((app / "Contents").c_str(), W_OK) != 0 && errno == EPERM);
  EXPECT(quiet().words == other);
  ::chflags((app / "Contents").c_str(), 0);
  set("MEADOW_UPDATE_ACCESS", std::to_string(EPERM));
  const std::string words = sdlfe::mac_forbids();
  EXPECT(quiet().code == "needs_player" && quiet().words == "macOS doesn't let it be changed. UPDATE says what to do." && words.find("App Management") != std::string::npos && words.find("drag it into Applications") != std::string::npos);
  SAID(w.act("update_launcher", "{}"), "not_allowed");
  EXPECT(w.last_message() == "not_allowed: " + words && w.desk->fill().jobs.size() == 1);  // the quiet line's alone
  SAID(w.act("update_all", "{\"games\": [], \"launcher\": true}"), "not_allowed");
  SAID(w.act("update_all", "{\"games\": [\"kite\"], \"launcher\": true}"), "ok");  // the game goes without it
  const auto said = w.desk->fill();
  EXPECT(std::any_of(said.messages.begin(), said.messages.end(), [&](const auto& m) { return m.code == "not_allowed" && m.words == words; }));
  EXPECT(std::none_of(said.jobs.begin(), said.jobs.end(), [](const state::Job& j) { return j.kind == "launcher_update" && !j.background; }));
  EXPECT(read(app / "Contents" / "MacOS" / "meadow") == "old");
}
#endif

// A version the player went back to from a file is left alone (BT-261), as the settings keep it.
TEST(app_quiet_updates_leave_a_kept_version) {
  World w("kept");
  struct On {
    On() { set("MEADOW_GAMES_AUTO_UPDATE", "1"); }
    ~On() { set("MEADOW_GAMES_AUTO_UPDATE", ""); }
  } on;
  const fs::path settings = fs::path(w.o.write_dir) / "meadow.cfg";
  const auto kite = [&] {
    for (const state::Job& j : w.desk->fill().jobs)
      if (j.id == "b.kite") return j;
    state::Job none;
    return none.status.clear(), none;
  };
  const auto starts = [&](const std::string& kept, const char* out) {
    write(settings, "kept_kite=" + kept + "\n"), w.release("kite", out, "Kite"), w.start();
  };
  const auto left_alone = [&] { return !w.until([&] { return kite().status != "waiting"; }, 300); };
  const auto tried = [&] { return w.until([&] { return kite().status == "failed"; }); };  // its file isn't there
  w.installed(World::status("kite", "ready"), "kite-v1.0.0");
  write(w.root / "games" / "Red Kite" / rekit::kGameFolderMark, kMark);
  starts("1.0.0 2.0.0", "kite-v2.0.0");
  EXPECT(left_alone() && kite().code == "kept_version" && kite().to == "2.0.0" && !kite().error);
  SAID(kite().words, "It stays at this version until you press UPDATE or a version after 2.0.0 comes out.");
  EXPECT(w.game_state("kite").update && w.game_state("kite").update->version == "2.0.0");
  // One after it, found while the launcher is open.
  w.release("kite", "kite-v2.1.0", "Kite");
  SAID(w.act("check_updates", "{}"), "ok");
  EXPECT(tried() && kite().to == "2.1.0");
  // UPDATE and UPDATE ALL take it as any other. One that comes to nothing leaves it held.
  starts("1.0.0 2.0.0", "kite-v2.0.0");
  SAID(w.act("update", kKite), "ok j");
  EXPECT(w.until([&] { return kite().status == "waiting"; }) && left_alone());
  SAID(w.act("update_all", "{\"games\": [\"kite\"], \"launcher\": false}"), "ok");
  EXPECT(w.until([&] {
    const auto jobs = w.desk->fill().jobs;
    return std::any_of(jobs.begin(), jobs.end(), [](const state::Job& j) { return !j.background && j.game == "kite" && j.status == "failed"; });
  }));
  // Damaged, or of another version than the one that is there: none.
  for (const char* bad : {"1.0.0", "2.0.0", "1.0.0 9", "1.5.0 2.0.0", "\x01\x02 \xff"}) {
    starts(bad, "kite-v2.0.0");
    EXPECT(tried());
  }
  // It goes with the game.
  starts("1.0.0 2.0.0", "kite-v2.0.0");
  auto a = w.ask("uninstall", kKite);
  EXPECT(w.desk->answer("uninstall", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet() && w.until([&] { return !has(read(settings), "1.0.0 2.0.0"); }));
}

// Too little room (BT-260): said before a byte is asked for, by its name, wherever a release comes from the launcher.
TEST(app_says_there_is_no_room_first) {
  World w("no_room");
  struct Off {
    ~Off() { set("MEADOW_FREE_SPACE", ""), set("MEADOW_GAMES_AUTO_UPDATE", ""); }
  } off;
  const auto room = [](uint64_t bytes) { set("MEADOW_FREE_SPACE", std::to_string(rekit::space_spare() + bytes)); };
  const std::string none = "disk_full: There isn't enough free space for Red Kite 2.0.0. It needs ";
  const auto install = [&] {
    const auto a = w.ask("install", kKite);
    EXPECT(w.until([&] { return w.question() == "where"; }) && w.desk->answer("where", "yes"));
    SAID(w.of(a), "ok j");
  };
  w.release("kite", "kite-v2.0.0", "Kite");
  w.start();
  room(1000);  // the download alone would fit
  install();
  EXPECT(w.quiet() && has(w.last_message(), none) && w.last_message().back() == '.' && !has(w.last_message(), "another"));
  EXPECT(!fs::exists(w.root / "games" / "Red Kite"));
  room(4000);
  install();
  EXPECT(w.quiet() && !has(w.last_message(), "disk_full") && has(w.last_message(), "can't be downloaded"));  // it began: its file isn't there
  {  // what another download has yet to write is not free
    sdlfe::Room other;
    EXPECT(other.take({{w.root, 3000}}).empty());
    install();
    EXPECT(w.quiet() && has(w.last_message(), none) && has(w.last_message(), ", and another download needs "));
    other.wrote(0, 3000);
    install();
    EXPECT(w.quiet() && !has(w.last_message(), "disk_full"));
  }
  // A size nobody says keeps no game out.
  w.release("kite", "kite-v2.0.0", "Kite", 0), w.start(), room(0);
  install();
  EXPECT(w.quiet() && has(w.last_message(), "can't be downloaded"));
  // An update: UPDATE ALL's row and the background's say it the same way.
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.release("kite", "kite-v2.0.0", "Kite");
  write(w.root / "games" / "Red Kite" / rekit::kGameFolderMark, kMark), w.start();
  const auto job = [&](const char* status) {
    for (const state::Job& j : w.desk->fill().jobs)
      if (j.status == status) return j;
    return state::Job{};
  };
  SAID(w.act("update_all", "{\"games\": [\"kite\"], \"launcher\": false}"), "ok");
  EXPECT(w.until([&] { return job("failed").error.has_value(); }) && job("failed").error->code == "disk_full" && has(job("failed").words, "enough free space for Red Kite 2.0.0"));
  SAID(w.act("job_close", "{\"job\": \"" + job("failed").id + "\"}"), "ok");
  set("MEADOW_GAMES_AUTO_UPDATE", "1");
  w.start();
  EXPECT(w.until([&] { return job("failed").error.has_value(); }) && job("failed").id == "b.kite" && job("failed").error->code == "disk_full");
}

// What came in is said until a window in front has shown it, over a restart too.
TEST(app_quiet_updates_that_came_in) {
  World w("came_in");
  w.installed(World::status("kite", "ready"), "kite-v1.5.0"), w.release("kite", "kite-v1.5.0", "Kite");
  const fs::path file = fs::path(w.o.write_dir) / "updated.txt";
  const auto done = [&] {
    std::string all;
    for (const state::Job& j : w.desk->fill().jobs)
      if (j.status == "done" && j.background) all += j.id + " " + j.from.value_or("") + ">" + j.to.value_or("") + ",";
    return all;
  };
  const std::string both = "b.kite 1.0.0>1.5.0,b.launcher 0.0.9>" + Desk::version() + ",";
  write(file, "\t0.0.9\t" + Desk::version() + "\nkite\t1.0.0\t1.5.0\nmoth\t1.0.0\t1.5.0\n");  // moth is gone since
  w.start();
  SAID(done(), both);
  w.until([] { return false; }, 50);
  w.start();
  SAID(done(), both);  // nobody has seen it
  w.desk->front = true;
  SAID(done(), both);
  EXPECT(w.until([&] { return !has(read(file), "kite"); }));
  SAID(done(), both);  // while this one is open
  SAID(w.act("job_close", "{\"job\": \"b.kite\"}"), "ok");
  EXPECT(!has(done(), "kite"));
  w.start();
  SAID(done(), "");
}

// What the window the pages are in tells the state, and how long its loop may sleep.
TEST(app_and_its_window) {
  World w("window");
  w.game("moth", World::status("moth", "ready"));
  w.start();
  const auto json = [&] { return state::to_json(w.desk->fill()); };
  EXPECT(has(json(), "\"input\": null") && has(json(), "\"store\": {}") && has(json(), "\"picking_what\": null"));
  w.desk->hints = state::Input{"pad", "A", "B", "X", "Y", "LB", "RB"};
  SAID(w.act("store_set", "{\"key\": \"last\", \"value\": [1, \"a\"]}"), "ok");
  Json all;
  EXPECT(rekit::detail::parse_json(json(), &all) && all.at("input")->at("using")->s == "pad" && all.at("input")->at("hints")->at("tab_right")->s == "RB");
  EXPECT(all.at("store")->at("last")->items.at(1).s == "a");
  auto a = w.ask("locate", kMoth);
  EXPECT(has(json(), "\"picking_what\": \"file\"") && w.desk->idle_ms() == 50);
  w.desk->picks("");
  w.of(a);
  // Nothing under way: until the next look at what others did. Something: soon.
  EXPECT(w.until([&] { return w.desk->idle_ms() > 500; }) && w.desk->idle_ms() <= 1000);
  SAID(w.act("play", kMoth), "ok");
  EXPECT(w.desk->idle_ms() == 50);
}

// An update asked for while its game is still being asked how it is: answered then, and nothing stands still meanwhile.
TEST(app_update_waits_for_its_games_answer) {
  World w("answer_first");
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.release("kite", "kite-v2.0.0", "Kite");
  const fs::path in = w.root / "games" / "Red Kite";
  w.start();
  write(in / "hold-status", "x");
  core::Locks other;
  EXPECT(other.open(w.o.write_dir));
  { const auto theirs = other.change("kite", core::Locks::kUpdated); }
  w.installed(World::status("kite", "ready"), "kite-v1.5.0");
  EXPECT(w.until([&] { return w.game_state("kite").status == "checking"; }));
  const auto began = std::chrono::steady_clock::now();
  auto a = w.ask("update", kKite);
  w.until([] { return false; }, 300);
  EXPECT(a->times == 0 && std::chrono::steady_clock::now() - began < std::chrono::seconds(2));
  fs::remove(in / "hold-status");
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet());
  // UPDATE ALL: its row waits for the answer.
  EXPECT(w.until([&] { return w.game_state("kite").status == "ready"; }));
  write(in / "hold-status", "x");
  { const auto theirs = other.change("kite", core::Locks::kUpdated); }
  w.installed(World::status("kite", "ready"), "kite-v1.5.5");
  EXPECT(w.until([&] { return w.game_state("kite").status == "checking"; }));
  const auto all = std::chrono::steady_clock::now();
  a = w.ask("update_all", "{\"games\": [\"kite\"], \"launcher\": false}");
  w.until([] { return false; }, 300);
  const auto row = [&] {
    for (const state::Job& j : w.desk->fill().jobs)
      if (j.game == "kite" && j.group) return j;
    return state::Job{};
  };
  EXPECT(row().status == "working" && std::chrono::steady_clock::now() - all < std::chrono::seconds(2));
  fs::remove(in / "hold-status");
  SAID(w.of(a), "ok");
  EXPECT(w.until([&] { return row().status == "failed"; }));  // it began: its file isn't there
  SAID(w.act("job_close", "{\"job\": \"" + row().id + "\"}"), "ok");
  // Asked again between the uninstall's question and its yes: the same.
  EXPECT(w.until([&] { return w.game_state("kite").status == "ready"; }));
  a = w.ask("uninstall", kKite);
  SAID(w.question(), "uninstall");
  write(in / "hold-status", "x");
  { const auto theirs = other.change("kite", core::Locks::kUpdated); }
  w.installed(World::status("kite", "ready"), "kite-v1.6.0");
  EXPECT(w.until([&] { return w.game_state("kite").status == "checking"; }));
  const auto yes = std::chrono::steady_clock::now();
  EXPECT(w.desk->answer("uninstall", "yes") && !w.desk->question());
  w.until([] { return false; }, 300);
  EXPECT(a->times == 0 && fs::exists(in / World::program("kite")) && std::chrono::steady_clock::now() - yes < std::chrono::seconds(2));
  fs::remove(in / "hold-status");
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet() && !fs::exists(in / World::program("kite")));
}

// A game that runs on after its launcher closed holds nothing, and is still not changed under the player.
TEST(app_a_game_outlives_its_launcher) {
  World w("outlives");
  w.installed(World::status("kite", "ready"), "kite-v1.0.0"), w.release("kite", "kite-v2.0.0", "Kite");
  const fs::path in = w.root / "games" / "Red Kite";
  w.start();
  SAID(w.act("play", kKite), "ok");
  EXPECT(w.until([&] { return has(read(in / "asked"), "PLAY"); }));
  core::Locks other;
  EXPECT(other.open(w.o.write_dir) && other.change("kite", core::Locks::kUpdated).shared && other.everything().refused);
  w.desk->leave([] {}), w.desk.reset();
  EXPECT(other.change("kite", core::Locks::kUpdated).hold && other.everything().hold);  // the game has none of them
  w.start();
  EXPECT(w.game_state("kite").running.empty() && w.game_state("kite").update.has_value());
  SAID(w.act("update", kKite), "ok j");
  EXPECT(w.quiet());
  EXPECT(has(w.last_message(), "Red Kite is running. Close it and try again."));
  auto a = w.ask("uninstall", kKite);
  EXPECT(w.desk->answer("uninstall", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet() && has(w.last_message(), "Red Kite is running. Close it and try again."));
  EXPECT(fs::exists(in / World::program("kite")));
  write(in / "stop", "x");
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  a = w.ask("uninstall", kKite);
  EXPECT(w.desk->answer("uninstall", "yes"));
  SAID(w.of(a), "ok j");
  EXPECT(w.quiet() && !fs::exists(in / World::program("kite")));
}

TEST(app_settings_while_another_launcher_saves) {
  World w("saves");
  w.start();
  core::Locks other;
  EXPECT(other.open(w.o.write_dir));
  const auto key = sdlfe::settings_list::rows().at(0);
  const bool was = sdlfe::settings::on(key.id);
  std::string name;
  for (const auto& k : sdlfe::settings::keys())
    if (k.id == key.id) name = k.name;
  const fs::path file = fs::path(w.o.write_dir) / sdlfe::settings::kFileName;
  other.save([&] {
    SAID(w.act("setting_set", "{\"key\": \"" + name + "\", \"value\": " + (was ? "false" : "true") + "}"), "ok");
    EXPECT(sdlfe::settings::on(key.id) == !was && !has(read(file), name));  // in use, not written
    SAID(w.act("store_set", "{\"key\": \"a\", \"value\": 1}"), "busy_elsewhere");
    EXPECT(w.until([&] { return has(w.last_message(), "not saved yet"); }));
  });
  EXPECT(w.until([&] { return has(read(file), name); }) && sdlfe::settings::on(key.id) == !was);
  EXPECT(w.until([&] { return has(w.last_message(), "Your changes are saved."); }));
  SAID(w.act("store_set", "{\"key\": \"a\", \"value\": 1}"), "ok");
}

TEST(app_updates) {
  World w("updates");
  w.game("kite", World::status("kite", "ready"));
  w.start();
  SAID(w.act("update_launcher", "{}"), "no_release");
  const auto a = w.ask("check_updates", "{}"), b = w.ask("check_updates", "{}");
  EXPECT(a->times == 0 && w.desk->fill().checking);
  SAID(w.of(a), "ok"), SAID(w.of(b), "ok");
  w.self_release("v0.2.0");
  SAID(w.act("check_updates", "{}"), "ok");
  SAID(w.act("update_launcher", "{}"), "ok j");  // its file isn't there: it ends by itself
  EXPECT(w.quiet() && !w.desk->done() && w.desk->fill().messages.back().kind == "bad");
  fs::remove_all(w.root / "rel");
  SAID(w.act("check_updates", "{}"), "offline");
  EXPECT(has(w.last_message(), "offline: Couldn't check"));
}

TEST(app_messages_store) {
  World w("messages");
  w.start();
  SAID(w.act("play", kKite), "not_installed"), SAID(w.act("play", kLark), "not_installed");
  auto m = w.desk->fill().messages;
  EXPECT(m.size() == 2);
  SAID(w.act("message_close", "{\"id\": " + std::to_string(m.at(0).id) + "}"), "ok"), SAID(w.act("message_close", "{\"id\": 99}"), "ok");
  m = w.desk->fill().messages;
  EXPECT(m.size() == 1 && has(m[0].words, "Lark"));
  SAID(w.act("store_set", "{\"key\": \"last\", \"value\": {\"game\": \"kite\"}}"), "ok");
  EXPECT(has(read(fs::path(w.o.write_dir) / "page-store.json"), "\"last\": {\"game\": \"kite\"}"));
  SAID(w.act("store_set", "{\"key\": \"big\", \"value\": \"" + std::string(70000, 'x') + "\"}"), "store_full");
  SAID(w.act("store_set", "{\"key\": \"last\", \"value\": null}"), "ok");
  EXPECT(!has(read(fs::path(w.o.write_dir) / "page-store.json"), "last"));
}

TEST(app_quit) {
  World w("quit");
  w.game("kite", World::status("kite", "missing"));
  w.put("kite", "describe", "{\"done\": true, \"ok\": true, \"title\": \"Kite\", \"find_words\": \"Show us.\", \"pick_words\": \"a file\"}");
  w.put("kite", "look", "{\"done\": true, \"ok\": true, \"words\": \"A copy.\"}"), w.put("kite", "install", "{\"done\": true, \"ok\": true}");
  w.put("kite", "hold-install", "x");
  w.start();
  SAID(w.act("files_open", kKite), "ok");
  auto a = w.ask("files_pick", "{\"kind\": \"file\"}");
  w.desk->picks((w.root / "K.zip").string());
  EXPECT(w.until([&] { return w.question() == "use_files"; }));
  EXPECT(w.desk->answer("use_files", "yes"));
  a = w.ask("quit", "{}");
  SAID(w.question(), "quit");
  SAID(w.act("play", kKite), "busy");
  EXPECT(w.desk->answer("quit", "no") && !w.desk->done());
  SAID(w.of(a), "declined");
  a = w.ask("quit", "{}");
  EXPECT(w.desk->answer("quit", "yes") && w.desk->done());
  SAID(w.of(a), "ok");
  SAID(w.act("play", kKite), "canceled");
}

// One that waits for a program gives way to the next, and is answered; so is one the launcher's end finds open.
TEST(app_left_waiting) {
  World w("left");
  w.game("kite", World::status("kite", "ready", ", \"controls\": 1")), w.game("moth", World::status("moth", "ready"));
  w.put("kite", "controls", "no"), w.put("kite", "hold-controls", "x");
  w.start();
  auto a = w.ask("controls_open", kKite);
  EXPECT(a->times == 0);
  SAID(w.act("play", kMoth), "ok"), SAID(w.of(a), "canceled");
  EXPECT(!w.desk->fill().controls);
  a = w.ask("uninstall", kMoth);
  SAID(w.of(a), "no_uninstaller");
  a = w.ask("locate", kKite);
  SAID(w.act("quit", "{}"), "ok"), SAID(w.of(a), "canceled");
}

// None yet for any system, none for this one, and a game the list no longer has: three names. The last one's entry stays
// in use for whatever runs after this test.
TEST(app_no_download_for_three_reasons) {
  World w("no_download");
  write(w.root / "rel" / "lark.json", "[{\"tag_name\": \"lark-v1.0.0\", \"draft\": false, \"prerelease\": false, \"body\": \"\", \"assets\": ["
                                      "{\"name\": \"Lark-lark-v1.0.0-" OTHER_SYSTEM "\", \"size\": 10, \"browser_download_url\": \"file:///x\"}]}]");
  const std::string list =
        "{\"catalog\": 1, \"revision\": 9, \"families\": [{\"key\": \"meadow\", \"name\": \"Meadow\", \"order\": 1}], \"games\": [{\"key\": \"finch\", \"family\": \"meadow\", "
        "\"order\": 9, \"state\": \"released\", \"name\": \"Finch\", \"title\": \"FINCH\", \"heading\": \"FINCH\", \"button\": \"FINCH\", \"description\": \"A game.\", \"repo\": \"finch\", "
        "\"tag_prefix\": \"finch-v\", \"program\": \"finch\", \"assets\": {\"windows\": \"Finch-{tag}.zip\", \"mac\": \"Finch-{tag}.dmg\", \"linux\": \"Finch-{tag}.AppImage\"}, "
        "\"badge\": \"emblem.png\", \"min_launcher\": \"0.1.0\"}]}";
  w.game("finch", World::status("finch", "ready"));
  core::UsableCatalog c(upgrades::update::builtin_list());
  std::string bad;
  std::vector<std::string> ignored;
  const auto finch = core::KeptEntry::without_downloads("finch", list, upgrades::update::list_rules(Desk::version()), &ignored, &bad);
  EXPECT(finch.has_value() && ignored.empty());
  if (!finch) return;
  EXPECT(c.put_back(*finch) && upgrades::update::replace_catalog(c));
  w.start();
  const auto why = [&](const char* key) { const auto g = w.game_state(key); return g.problem ? g.problem->code + ": " + g.problem->words : g.status; };
  SAID(why("moth"), "no_release: Moth isn't out yet.");
  SAID(why("lark"), "no_build: There is no download of Lark for this computer yet.");
  EXPECT(w.until([&] { return w.game_state("finch").status == "ready"; }) && w.game_state("finch").delisted && !w.game_state("lark").delisted);
  SAID(w.act("unlink", "{\"game\": \"finch\"}"), "ok");
  SAID(why("finch"), "not_listed: Finch is no longer in the games list.");
  EXPECT(w.game_state("finch").delisted);
  SAID(w.act("install", "{\"game\": \"finch\"}"), "not_listed");
}

// ---- the web pages updated on their own ----
namespace {
struct PagesWorld : World {  // a launcher whose own pages are 13
  std::map<int, std::string> zips;
  std::atomic<int> asked{0};
  std::atomic<bool> there{true}, slow{false};  // what the addresses do
  std::vector<rekit::LauncherPages> list;

  explicit PagesWorld(const char* name) : World(name) {
    set("MEADOW_PAGES_FETCH", "1");
    write(root / "web" / "page.json", pages_support::page_json(13, "0.1.0", "meadow"));
    before = [this](Desk& d) {
      d.use_pages({(root / "web").string(), 1, {test_keys::public_key(1)}, [this](const std::string& url, int, uint64_t, const std::atomic<bool>* stop, std::string* bytes, std::string* why) {
                     ++asked;
                     while (slow && !*stop) SDL_Delay(2);
                     for (const auto& [n, z] : zips)
                       if (there && url.find("-" + std::to_string(n) + ".zip") != std::string::npos) return *bytes = z, true;
                     return *why = "no answer", false;
                   }});
    };
  }
  ~PagesWorld() {
    desk.reset();  // its fetch calls into this
    set("MEADOW_PAGES_FETCH", "");
  }
  void publish(int number) {  // in the list the launcher has in use
    zips[number] = pages_support::zip(pages_support::page_json(number, "0.1.0", "meadow"));
    auto e = pages_support::entry(number, "0.1.0", zips[number]);
    e.file = "meadow-pages-" + std::to_string(number) + ".zip", e.urls = {"https://example.invalid/" + e.file};
    list = {e}, desk->list_pages(list);
  }
  std::string sets() {
    std::string s;
    for (const auto& o : desk->page_sets()) s += (s.empty() ? "" : " ") + std::string(o.sha256.empty() ? "own" : "") + std::to_string(o.number);
    return s;
  }
  // "13, 14 waits, 15 offered, coming, 12 passed over: why"
  std::string now() {
    const auto p = desk->fill().pages;
    if (!p) return "none";
    std::string s = std::to_string(p->number);
    if (p->waiting) s += ", " + std::to_string(p->waiting) + " waits";
    if (p->offered) s += ", " + std::to_string(p->offered) + " offered";
    if (p->coming) s += ", coming";
    for (const auto& o : p->passed) s += ", " + std::to_string(o.first) + " passed over: " + o.second;
    return s;
  }
  std::string json() {  // with no spaces
    std::string s = state::to_json(desk->fill());
    s.erase(std::remove(s.begin(), s.end(), ' '), s.end());
    return s;
  }
  bool comes(const std::string& wanted) {
    if (until([&] { return now() == wanted; }, 5000)) return true;
    return std::printf("  it is \"%s\"\n", now().c_str()), false;
  }
  fs::path kept(int n) const { return fs::path(o.write_dir) / "pages" / ("meadow-pages-" + std::to_string(n) + ".zip"); }
};
const char kSwitch[] = "{\"key\": \"update_launcher_automatically\", \"value\": ";
}  // namespace

// The switch is on: fetched with no word to the player, and in at the next start.
TEST(app_pages_by_themselves) {
  PagesWorld w("pages");
  w.start();
  SAID(w.sets(), "own13");
  w.desk->pages_up(0);
  w.slow = true, w.publish(14);
  EXPECT(w.comes("13, coming") && w.desk->idle_ms() <= 50);
  w.slow = false;
  EXPECT(w.comes("13, 14 waits") && w.asked == 1 && fs::exists(w.kept(14)));
  EXPECT(w.desk->fill().messages.empty() && has(w.json(), "\"pages\":{\"number\":13,\"waiting\":14,\"offered\":null,\"coming\":false,\"passed\":[]}"));
  SAID(w.act("update_launcher", "{}"), "no_release");
  w.start();
  SAID(w.sets(), "14 own13");
  w.desk->pages_passed(0, "error", "a script's error"), w.desk->pages_up(1);
  SAID(w.now(), "13, 14 passed over: a script's error");
  SAID(w.desk->pages_said(), "0.1.0, pages 13; passed over 14: a script's error");
  EXPECT(has(w.json(), "\"passed\":[{\"number\":14,\"why\":\"ascript'serror\"}]"));
  w.publish(15);
  EXPECT(w.comes("13, 15 waits, 14 passed over: a script's error"));
}

// Off: none without the player, by either button; the switch takes effect at once.
TEST(app_pages_asked_for) {
  PagesWorld w("pages_asked");
  w.start(), w.sets(), w.desk->pages_up(0);
  w.slow = true, w.publish(14);
  EXPECT(w.comes("13, coming") && w.until([&] { return w.asked == 1; }));
  SAID(w.act("setting_set", kSwitch + std::string("false}")), "ok");
  EXPECT(w.comes("13, 14 offered"));
  w.slow = false;
  w.until([] { return false; }, 100);
  EXPECT(w.asked == 1 && w.now() == "13, 14 offered");
  SAID(w.act("update_launcher", "{}"), "ok");
  EXPECT(w.comes("13, 14 waits") && w.asked == 2 && w.desk->fill().messages.size() == 1 && w.desk->fill().messages.back().kind == "good");
  w.there = false, w.publish(15);
  EXPECT(w.comes("13, 14 waits, 15 offered"));
  SAID(w.act("update_all", "{\"games\": [], \"launcher\": true}"), "ok");
  EXPECT(w.until([&] { return w.desk->fill().messages.back().kind == "bad"; }, 5000) && w.now() == "13, 14 waits, 15 offered");
  SAID(w.act("update_all", "{\"games\": [\"kite\"], \"launcher\": true}"), "no_release");  // the game's: nothing is done
  EXPECT(w.asked == 3);
  w.there = true;
  SAID(w.act("setting_set", kSwitch + std::string("true}")), "ok");
  EXPECT(w.comes("13, 15 waits"));
  SAID(w.act("setting_set", kSwitch + std::string("false}")), "ok");
  w.slow = true, w.publish(16);
  EXPECT(w.comes("13, 15 waits, 16 offered"));
  const auto messages = w.desk->fill().messages.back().id;
  SAID(w.act("update_launcher", "{}"), "ok");
  w.desk->list_pages({});  // taken back meanwhile: said, as he waits for it
  EXPECT(w.until([&] { return w.desk->fill().messages.back().id > messages; }, 5000) && w.desk->fill().messages.back().kind == "bad" && w.now() == "13, 15 waits");
  SAID(w.act("update_launcher", "{}"), "no_release");
  SAID(w.act("update_all", "{\"games\": [], \"launcher\": true}"), "no_release");
}

// --own-pages, and a check run: nothing is asked for.
TEST(app_pages_not_fetched) {
  PagesWorld w("pages_own");
  w.start(), w.sets(), w.desk->pages_up(0), w.publish(14);
  EXPECT(w.comes("13, 14 waits"));
  w.o.own_pages = true;
  w.start();
  SAID(w.sets(), "own13");
  w.desk->pages_up(0), w.publish(15), w.until([] { return false; }, 100);
  EXPECT(w.now() == "13, 14 waits" && w.asked == 1 && !fs::exists(w.kept(15)));
  w.o.own_pages = false, set("MEADOW_PAGES_FETCH", "");
  w.start();
  SAID(w.sets(), "14 own13");
  w.desk->pages_up(0), w.publish(15), w.until([] { return false; }, 100);
  EXPECT(w.now() == "14" && w.asked == 1);
  w.before = nullptr;  // today's screens
  w.start(), w.desk->list_pages(w.list), w.until([] { return false; }, 50);
  EXPECT(w.now() == "none" && w.asked == 1 && w.desk->pages_said().empty());
}

// The data folder moves under a fetch: it ends first, and goes on in the new one. A quit doesn't wait for it either.
TEST(app_pages_while_the_data_moves) {
  PagesWorld w("pages_move");
  w.game("mw3", World::status("mw3", "ready"));
  w.start(), w.sets(), w.desk->pages_up(0), w.publish(14);
  EXPECT(w.comes("13, 14 waits"));
  w.slow = true, w.publish(15);
  EXPECT(w.comes("13, 14 waits, coming") && w.until([&] { return w.asked == 2; }));
  const auto a = w.ask("data_move", "{\"to\": \"pick\"}");
  fs::create_directories(w.root / "away");
  w.desk->picks((w.root / "away").string());
  EXPECT(w.desk->answer("move_data", "yes"));
  EXPECT(w.until([&] { return w.question() == "remove_old_data"; }));
  EXPECT(w.comes("13, 14 waits, coming") && w.until([&] { return w.asked == 3; }));  // begun again
  w.slow = false;
  EXPECT(w.comes("13, 15 waits") && !fs::exists(w.kept(15)));
  const fs::path now = w.desk->fill().data_folders.at(0).folder;
  EXPECT(fs::exists(now / "pages" / "meadow-pages-15.zip") && now != fs::path(w.o.write_dir));
  w.desk->answer("remove_old_data", "no");
  w.slow = true, w.publish(16);
  EXPECT(w.comes("13, 15 waits, coming"));
  const auto from = SDL_GetTicks();
  w.desk.reset();
  EXPECT(SDL_GetTicks() - from < 3000);
}
