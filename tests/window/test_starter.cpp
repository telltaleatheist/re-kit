// The starter's pages (starter/, docs/make-a-launcher.md) in the real window: they work on everything the launcher can say,
// ask only for what it has, and their made-up games are still written as the launcher writes its own.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "frontend/sdl/launcher_state.h"
#include "json.h"
#include "window/window.h"
#include "window_support.h"

namespace fs = std::filesystem;
namespace state = sdlfe::state;
using namespace rekit::window;
using namespace window_test;
using rekit::detail::Json;
using rekit::detail::Reader;

namespace {
const fs::path kPages = fs::path(REKIT_SOURCE_DIR) / "starter/assets/launcher/pages";
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

Json json_of(const std::string& text) {
  Json v;
  EXPECT(Reader(text).value(&v));
  return v;
}

// One of each thing the launcher can say, with nothing left empty.
state::State full() {
  using namespace state;
  State s;
  s.name = "Example Launcher", s.title = "EXAMPLE", s.version = "1.0.0", s.platform = "windows", s.online = true, s.front = true;
  s.update = Game::Update{"1.1.0", false, false, 5e6}, s.update_status = "available";
  s.pages = State::Pages{3, 4, 5, true, {{2, "it doesn't open"}}};
  s.data_folders = {{Text("one"), "C:/Data", true, true}, {std::nullopt, "C:/More", true, true}};
  s.picking_what = "file", s.input = Input{"keys", "Enter", "Esc", "F1", "F2", "LB", "RB"};
  Error wrong;
  wrong.code = "offline", wrong.words = "There is no connection.", wrong.next = {"install"};
  Game g;
  g.key = "one", g.name = "First Game", g.title = g.heading = "FIRST GAME", g.description = "Its description.", g.series = "SERIES", g.system_key = "windows", g.system_name = "Windows", g.look = "{\"color\": \"#fff\"}", g.year = 1999;
  g.featured = "new", g.cover = "launcher://art/one/cover", g.scene = "launcher://art/one/scene", g.status = "ready", g.last_played = "2026-12-20";
  g.installed = Game::Installed{"1.0.0", "launcher", "C:/Games/One"}, g.newest = Game::Newest{"1.1.0", 6e7}, g.update = Game::Update{"1.1.0", false, false, 5e6};
  g.next.action = "play", g.next.can = true, g.next.missing = {"music"}, g.next.input = {{"game", "one"}};
  for (const char* a : {"play", "install", "update", "uninstall", "unlink", "locate", "install_file", "files_open", "files_download", "configure", "controls_open", "open_folder", "notes_get"}) g.can.push_back({a, true, "", ""});
  g.files = {{"one", "FIRST GAME", true, "missing", "Missing.", Text("D:/"), Text("the disc"), Text("1.2"), {"music"}, FileSet::Download{6e8, "an archive"}}};
  g.problem = wrong;
  s.games = {g};
  Job j;
  j.id = "j1", j.kind = "update", j.game = "one", j.group = "g1", j.title = "Updating First Game", j.words = "10 of 60 MB", j.part = "the game", j.code = "held", j.from = "1.0.0", j.to = "1.1.0", j.fraction = .2, j.error = wrong;
  s.jobs = {j};
  s.groups = {{"g1", "Updating: 10 of 60 MB", "the game", .2, 1e7, 6e7, 3e7, 2, true}};
  Finder f;
  f.game = "one", f.words = "It needs your own copy.", f.pick_words = "a disc image", f.in_use = "Using 1.2.", f.refused = wrong, f.can_add = {"music"}, f.can_download = true;
  f.copies_words = "Pick one.", f.file_words = "An image", f.folder_words = "A folder", f.found = {{"c1", "Game", "First Game 1.2", "1.2", "D:/Game", false, {"music"}}};
  s.finder = f;
  Controls c;
  c.game = "one", c.devices = {{"d0", "Keyboard", "usual", "The game's keys"}}, c.setting_up = Controls::SettingUp{"d0", "PRESS FIRE", 1, 2, true, false, .5, "Esc stops it."};
  s.controls = c;
  s.settings = {{"update_games", "Update games", "In the background.", "Quietly", true, true}, {"update_launcher", "Update the launcher", "At its next start.", "Later", false, true}};
  s.banner = {{"b1", "News", "A line.", {{"wide", "launcher://art/banner/b1"}}, true, false}};
  s.messages = {{7, "bad", "offline", "There is no connection."}};
  return s;
}

const char* kind_of(const Json& v) {
  switch (v.type) {
    case Json::kNull: return "null";
    case Json::kBool: return "yes or no";
    case Json::kNumber: return "a number";
    case Json::kString: return "words";
    case Json::kArray: return "a list";
    default: return "an object";
  }
}

// What `made` has another way than `real` has it. Null is always allowed; what is free to have any names isn't looked into.
void differs(const Json& made, const Json& real, const std::string& at, std::set<std::string>* out) {
  if (made.type == Json::kNull || at == "games.look" || at == "store" || at == "banner.items.art") return;
  if (at.rfind("games.can.", 0) == 0 || at == "games.next.can") {  // yes, no or why not
    if (made.type != Json::kBool && made.type != Json::kString) out->insert(at + ": " + kind_of(made));
    return;
  }
  if (made.type != real.type) return void(out->insert(at + ": " + kind_of(made) + ", the launcher gives " + kind_of(real)));
  if (made.type == Json::kArray)
    for (const Json& i : made.items)
      if (real.items.empty()) out->insert(at + ": the test has none to compare");
      else differs(i, real.items[0], at, out);
  if (made.type != Json::kObject) return;
  const std::string in = at.empty() ? "" : at + ".";
  const bool some = at == "games.can" || at == "games.next.input" || at.find("values") != std::string::npos;
  for (const auto& [k, v] : made.fields)
    if (const Json* r = real.at(k.c_str())) differs(v, *r, in + k, out);
    else out->insert(in + k + ": the launcher has no such field");
  for (const auto& [k, v] : real.fields)
    if (!made.at(k.c_str()) && !some) out->insert(in + k + " is left out");
}

struct Pages {
  Window window;
  std::vector<std::string> errors, answers;
  std::vector<std::string> asked;
  std::string failed;
  int n = 0;

  Pages() : window([this] {
    Handlers h;
    h.action = [this](const Action& a, const Answer& answer) {
      asked.push_back(a.name + " " + a.input);
      answer.give(a.name == "notes_get" ? R"({"ok":true,"credit":"","words":"","notes":[{"version":"1.0.0","installed":true,"lines":[{"kind":"heading","text":"New"},{"kind":"item","text":"A thing."}]}]})" : ok());
      return true;
    };
    h.page_error = [this](const std::string& w) { errors.push_back(w), std::printf("  %s\n", w.c_str()); };
    h.failed = [this](const std::string& code, const std::string& words) { failed = code + ": " + words, std::printf("  %s\n", failed.c_str()); };
    h.test = [this](const std::string& r) { answers.push_back(r); };
    return h;
  }()) {}

  std::string ask(const std::string& what, const std::string& rest) {
    const std::string id = std::to_string(++n) + " ";
    window.test(what + " " + std::to_string(n) + (rest.empty() ? "" : " " + rest));
    for (const double by = now() + 15; now() < by && failed.empty(); window.wait(50), window.tick())
      for (const std::string& a : answers)
        if (a.rfind(id, 0) == 0) return a.substr(id.size());
    return "no answer";
  }
  std::string eval(const std::string& js) { return ask("eval", js); }
  bool becomes(const std::string& js) {
    for (const double by = now() + 10; now() < by && failed.empty(); window.wait(50), window.tick())
      if (eval(js) == "true") return true;
    std::printf("  never true: %s\n", js.c_str());
    return false;
  }
  void give(const state::State& s) {
    for (auto& [part, text] : state::parts(s)) window.state(part, text);
  }
  bool open(const fs::path& at, const state::State& s) {
    Options o;
#if defined(__APPLE__)
    o.program = (self().parent_path().parent_path() / "Frameworks/launcher-window.dylib").string();
#elif defined(_WIN32)
    o.program = std::string(REKIT_WINDOW_DIR) + "/" + REKIT_WINDOW_CHROMIUM + "/launcher-window.exe";
#else
    o.program = std::string(REKIT_WINDOW_DIR) + "/" + REKIT_WINDOW_CHROMIUM + "/launcher-window";
#endif
    o.pages = {{at.string(), {}}}, o.data = std::string(REKIT_TEST_TMP) + "/data", o.title = "STARTER", o.app_id = "re-setup-kit.window-test", o.hidden = true;
    if (!window.open(o)) return window.tick(), false;
    give(s);
    for (const char* p : {"cover", "scene"}) window.picture(std::string("one/") + p, (kPages.parent_path() / (std::string(p) + "_kite.png")).string());
    window.begin();
    return ask("ready", "") == "true";
  }
};

// Presses every button of the screen that is up, coming back to it each time; how many there were.
int press_all(Pages& p, const std::string& back) {
  const std::string buttons = "[...document.querySelectorAll('#screen button:enabled')]";
  const int count = std::atoi(p.eval(buttons + ".length").c_str());
  for (int i = 0; i < count; ++i) p.eval("(async () => { " + buttons + "[" + std::to_string(i) + "]?.click(); await new Promise(d => setTimeout(d, 30)); " + back + " })()");
  return count;
}
}  // namespace

// Every screen with everything on it, every button of it pressed: no script's error, and nothing asked for that the
// launcher doesn't have or with an input it doesn't take (those come as page errors too).
TEST(window_starter_screens_ask_for_what_there_is) {
  Pages p;
  state::State s = full();
  s.finder.reset(), s.controls.reset(), s.picking_what.clear();
  EXPECT(p.open(kPages, s));
  EXPECT(p.eval("screens.map(x => x.name).join()") == "\"library,game,files,updates,settings\"");
  int all = 0;
  for (const std::string screen : {"library", "game", "updates", "settings"}) {
    const std::string go = "go('" + screen + "', 'one');";
    p.eval(go), all += press_all(p, go);
    EXPECT(p.eval("up().name") == "\"" + screen + "\"");
    EXPECT(p.eval("document.querySelector('#screen').contains(document.activeElement)") == "true");
  }
  s.finder = full().finder, p.give(s);
  EXPECT(p.becomes("up().name === 'files'"));
  all += press_all(p, "");
  std::set<std::string> names;
  for (const std::string& a : p.asked) names.insert(a.substr(0, a.find(' ')));
  std::printf("  %d buttons, %zu actions\n", all, names.size());
  for (const char* a : {"play", "update", "update_all", "uninstall", "unlink", "locate", "install_file", "files_open", "configure", "open_folder", "notes_get", "files_search", "files_pick", "files_use", "files_add",
                        "files_download", "files_close", "setting_set", "data_move", "check_updates", "open_link", "banner_hide", "store_set", "job_close"}) {
    if (a == std::string("job_close") || a == std::string("open_link")) continue;  // a job that has ended; a player's own press
    if (!names.count(a)) std::printf("  never asked for: %s\n", a);
    EXPECT(names.count(a) == 1);
  }
  EXPECT(p.errors.empty() && p.failed.empty());

  // With nothing at all, and with a screen left out.
  state::State none;
  none.input = state::Input{};
  p.give(none);
  EXPECT(p.becomes("up().name !== 'files'"));
  for (const char* screen : {"library", "game", "updates", "settings"}) p.eval("go('" + std::string(screen) + "', 'one')");
  p.eval("screens.splice(screens.findIndex(x => x.name === 'game'), 1), go('library')"), p.give(s);
  s.finder.reset(), p.give(s);
  EXPECT(p.becomes("document.querySelectorAll('#screen .words button').length === 2"));  // the next thing and UPDATE, no MORE
  EXPECT(p.errors.empty() && p.failed.empty());
}

// The same page on its made-up games, as an ordinary browser runs it: a copy whose stand-in takes the launcher's place.
// What it shows has the launcher's own fields, no more and no fewer, also while the pretend work is under way.
TEST(window_starter_made_up_games_are_as_the_launchers) {
  const fs::path at = fs::path(REKIT_TEST_TMP) / "starter-pages";
  fs::remove_all(at), fs::create_directories(at);
  fs::copy(kPages, at, fs::copy_options::recursive);
  for (const auto& f : fs::directory_iterator(kPages.parent_path()))  // "../cover_kite.png" is asked for at the top
    if (f.path().extension() == ".png") fs::copy_file(f.path(), at / f.path().filename());
  std::ifstream in(at / "made-up/launcher.js", std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(in)), {});
  in.close();
  const std::string guard = "if (!window.launcher) {";
  EXPECT(text.find(guard) != std::string::npos);
  std::ofstream(at / "made-up/launcher.js", std::ios::binary) << text.replace(text.find(guard), guard.size(), "{");

  Pages p;
  EXPECT(p.open(at, full()));
  const Json real = json_of(state::to_json(full()));
  const auto same = [&](const char* when) {
    std::set<std::string> wrong;
    differs(json_of(p.eval("launcher.state")), real, "", &wrong);
    for (const std::string& w : wrong) std::printf("  %s: %s\n", when, w.c_str());
    EXPECT(wrong.empty());
  };
  same("at the start");
  const auto press = [&](const std::string& words) {
    const std::string b = "[...document.querySelectorAll('button:enabled')].findLast(b => (b.querySelector('span') || b).textContent === '" + words + "')";
    const bool there = p.becomes("!!" + b);
    EXPECT(there);
    if (there) p.eval(b + ".click()");
  };
  p.eval("launcher.ask('store_set', {key: 'picked', value: 'windmill'})");
  press("INSTALL");
  EXPECT(p.becomes("launcher.state.asking && getComputedStyle(document.querySelector('.ask')).backgroundColor === 'rgb(45, 55, 68)'"));  // questions.css is on it
  press("INSTALL");
  EXPECT(p.becomes("launcher.state.jobs.length === 1 && document.querySelector('#bottom progress') !== null")); same("while it installs");
  press("CANCEL");
  EXPECT(p.becomes("!launcher.state.jobs.length")); same("canceled");
  press("INSTALL"), press("INSTALL");
  EXPECT(p.becomes("launcher.state.games.find(g => g.key === 'windmill').status === 'ready'")); same("installed");
  press("PLAY");
  EXPECT(p.becomes("launcher.state.games.find(g => g.key === 'windmill').running === 'running'"));
  p.eval("launcher.ask('store_set', {key: 'picked', value: 'harbor'})");
  press("FIND ITS FILES");
  EXPECT(p.becomes("up().name === 'files'")); same("its files");
  press("FIND IT FOR ME"), same("not found");
  press("PICK A FILE"), press("USE THEM");
  EXPECT(p.becomes("launcher.state.games.find(g => g.key === 'harbor').status === 'ready'")); same("its files are here");
  press("MORE");
  EXPECT(p.becomes("document.querySelector('#screen li')?.textContent === 'The hills are higher.'"));
  press("UNINSTALL"), press("UNINSTALL");
  EXPECT(p.becomes("launcher.state.games.find(g => g.key === 'harbor').status === 'available'")); same("uninstalled");
  for (const char* menu : {"UPDATES (1)", "UPDATE ALL"}) press(menu);
  EXPECT(p.becomes("!launcher.state.games.some(g => g.update)"));
  press("SETTINGS"), press("OFF");
  EXPECT(p.becomes("launcher.state.settings.every(s => s.value)"));
  EXPECT(p.asked.empty() && p.errors.empty() && p.failed.empty());
}
