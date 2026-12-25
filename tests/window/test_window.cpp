// The web-page window, opened hidden against made-up data (tests/window/main.cpp).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <dlfcn.h>
#include <libproc.h>
#include <objc/runtime.h>
#endif
#if !defined(_WIN32)
#include <signal.h>
#include <unistd.h>
#endif

#include "check.h"
#include "rekit/hash.h"
#include "zip_maker.h"
#include "frontend/sdl/launcher_state.h"
#include "window/check.h"
#if defined(__linux__)
#include "window/libraries_linux.h"
#endif
#include "window/lines.h"
#include "window/window.h"
#include "window/words_seen.h"
#include "window_support.h"

namespace fs = std::filesystem;
using namespace rekit::window;
namespace state = sdlfe::state;
using namespace window_test;

namespace {
double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

std::string program() {
#if defined(__APPLE__)
  return (self().parent_path().parent_path() / "Frameworks/launcher-window.dylib").string();
#elif defined(_WIN32)
  return std::string(REKIT_WINDOW_DIR) + "/" + REKIT_WINDOW_CHROMIUM + "/launcher-window.exe";
#else
  return std::string(REKIT_WINDOW_DIR) + "/" + REKIT_WINDOW_CHROMIUM + "/launcher-window";
#endif
}

// A launcher with made-up games, as far as a window's test needs one.
struct Launcher {
  Window window;
  std::vector<std::string> log, errors, answers;  // answers: the test tool's
  std::vector<Action> actions;
  std::vector<std::string> answered, dropped, used;
  std::string failed, failed_words;
  std::function<bool(const Action&, const Answer&)> on_action;
  std::string program = ::program(), drop_words;
  int closes = 0;  // its close button, pressed
  std::vector<std::string> pages;  // "0 error a script's error: ...", "1 up": what became of Options.pages
  std::vector<std::string> keys;  // "KeyA+" down, "KeyA-" up
  int turns = 0;  // of the loop
  bool ready = false, looked_at = false;

  Launcher() : window(Handlers{
        [this](const Action& a, const Answer& answer) { return actions.push_back(a), on_action ? on_action(a, answer) : (answer.give(ok()), true); },
        [this](const std::string& w) { errors.push_back(w); },
        [this](const std::vector<std::string>& f) { dropped = f; },
        [this](const std::string& q, const std::string& c) { answered.push_back(q + " " + c); }, [this](const std::string& w) { used.push_back(w); }, [this](bool yes) { looked_at = yes; }, [this] { ++closes; },
        [this](const std::string& code, const std::string& words) { failed = code, failed_words = words; },
        [this](const std::string& l) { log.push_back(l), l.find(": again") == std::string::npos && std::printf("    %s\n", l.substr(0, 300).c_str()); },
        [this](const std::string& r) { answers.push_back(r); }, [this](size_t n) { pages.push_back(std::to_string(n) + " up"); },
        [this](size_t n, const std::string& c, const std::string& w) { pages.push_back(std::to_string(n) + " " + c + " " + w); },
        {},  // checked: window_check_* has its own
        [this](const std::string& code, bool down) { keys.push_back(code + (down ? "+" : "-")); }}) {}

  Options options(const std::string& pages) {
    Options o;
    o.program = program, o.pages = {{std::string(REKIT_SOURCE_DIR) + "/" + pages, {}}}, o.data = std::string(REKIT_TEST_TMP) + "/data";
    o.title = "EXAMPLE", o.drop_words = drop_words, o.app_id = "re-setup-kit.window-test", o.hidden = true;
    return o;
  }

  void nothing_failed() {
    EXPECT(failed.empty());
    if (!failed.empty()) std::printf("  %s: %s\n", failed.c_str(), failed_words.c_str());
  }

  static std::string games(const std::string& first) {
    state::State s;
    s.name = "Example launcher";
    for (const char* key : {"one", "two"}) {
      state::Game g;
      g.key = key, g.name = std::string(key) == "one" ? first : "Second Game", g.title = g.name, g.status = "ready", g.next.action = "play", g.next.can = true;
      s.games.push_back(g);
    }
    const std::string all = state::to_json(s);  // the part, out of the whole
    const size_t at = all.find("\"games\": ") + 9;
    size_t end = at;
    for (int deep = 0; end < all.size(); ++end) {
      if (all[end] == '[') ++deep;
      if (all[end] == ']' && --deep == 0) break;
    }
    return all.substr(at, end - at + 1);
  }

  // Everything a page reads, once.
  void give() {
    window.state("launcher", R"({"name":"Example launcher","title":"EXAMPLE","version":"1.0.0","system":"windows","online":true,"checking":false,"update":null,"data_folders":[],"front":true,"quiet":false})");
    window.state("input", R"({"using":"keys","hints":{"press":"Enter","back":"Esc","more":"F1","extra":"F2","tab_left":"","tab_right":""}})");
    for (const char* part : {"jobs", "groups", "settings", "messages"}) window.state(part, "[]");
    for (const char* part : {"picking", "asking"}) window.state(part, "false");
    for (const char* part : {"finder", "controls"}) window.state(part, "null");
    window.state("banner", R"({"hidden":false,"items":[]})");
    window.state("store", "{}");
    window.state("games", games("First Game"));
  }

  bool until(const std::function<bool()>& done, double seconds = 15) {
    for (const double by = now() + seconds; !done(); ++turns) {
      const double left = by - now();
      if (left <= 0) return false;
      window.wait(static_cast<int>(left * 1000) + 1);
      window.tick();
    }
    return true;
  }

  bool sees(const std::function<bool()>& what, double seconds = 5) {  // looks again and again: nothing says when
    for (const double by = now() + seconds; !what(); window.wait(30), window.tick())
      if (now() > by) return false;
    return true;
  }

  std::string ask(const std::string& what) {  // of the test tool
    static int n = 0;
    const std::string id = std::to_string(++n), space = what.find(' ') == std::string::npos ? what + " " + id : what.substr(0, what.find(' ')) + " " + id + what.substr(what.find(' '));
    window.test(space);
    std::string answer;
    until([&] {
      for (const std::string& a : answers)
        if (a.rfind(id + " ", 0) == 0) return answer = a.substr(id.size() + 1), true;
      return !failed.empty();
    });
    return answer.empty() ? "no answer" : answer;
  }
  std::string eval(const std::string& js) { return ask("eval " + js); }
  bool becomes(const std::string& js, const std::string& value) {  // the state and a test's question travel by different ways
    std::string is;
    const bool yes = until([&] { return (is = eval(js)) == value; }, 5);
    if (!yes) std::printf("  it is %s\n", is.c_str());
    return yes;
  }
  std::string press(const std::string& selector) { return ask("click " + selector); }

  bool open(const std::string& pages) {
    if (!window.open(options(pages))) return window.tick(), false;
    give();
    window.begin();
    return ask("ready") == "true";
  }
  bool said(const std::vector<std::string>& in, const std::string& what) {
    for (const std::string& s : in)
      if (s.find(what) != std::string::npos) return true;
    return false;
  }
};
constexpr char kExample[] = "docs/examples/launcher-page";

using Files = std::map<std::string, std::string>;
Files files_in(const fs::path& folder) {
  Files all;
  for (const auto& f : fs::recursive_directory_iterator(folder)) {
    std::ifstream in(f.path(), std::ios::binary);
    if (f.is_regular_file()) all[fs::relative(f.path(), folder).generic_string()].assign(std::istreambuf_iterator<char>(in), {});
  }
  return all;
}
// A package of these files, on the disk. page.json gets what a package's has to say.
PageSet package(const std::string& name, Files files, int interface = 1) {
  std::string start = "index.html";
  if (const std::string& had = files["page.json"]; had.find("\"start\": \"") != std::string::npos) start = had.substr(had.find("\"start\": \"") + 10), start.resize(start.find('"'));
  files["page.json"] = "{\"interface\": " + std::to_string(interface) + ", \"start\": \"" + start + "\"" + (files.count("questions.css") ? ", \"questions\": \"questions.css\"" : "") +
                       ", \"pages\": \"example\", \"number\": 14, \"launcher\": \"3.0.0\"}";
  std::vector<zip_maker::File> list;
  for (const auto& [n, text] : files) list.push_back({n, text});
  const std::string bytes = zip_maker::zip(list), at = std::string(REKIT_TEST_TMP) + "/" + name + ".zip";
  std::ofstream(at, std::ios::binary) << bytes;
  return {at, rekit::sha256_hex(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size())};
}
}  // namespace

// The launcher's loop: it sleeps until there is something to do, and Chromium does its work meanwhile, on the Mac inside
// the same loop. A page's clock and its own drawing go on; a page that is quiet costs next to nothing.
TEST(window_loop_sleeps_and_wakes) {
  Launcher l;
  EXPECT(l.open(kExample));
  EXPECT(l.eval("document.getElementById('name').textContent") == "\"First Game\"");
  // Something moving: how many pictures the page drew in a second. The best of three: a busy computer isn't the loop.
  double drawn = 0;
  for (int i = 0; i < 3 && drawn < 55; ++i) drawn = std::max(drawn, std::atof(l.eval("(async () => { let n = 0, on = true; const go = () => { ++n; document.body.style.opacity = 0.5 + n % 50 / 100; if (on) requestAnimationFrame(go); }; go();"
                                   " await new Promise(d => setTimeout(d, 2000)); on = false; document.body.style.opacity = ''; return n / 2; })()").c_str()));
  std::printf("  drawn a second: %.1f\n", drawn);
  EXPECT(drawn > 45);
  // A timer is on time.
  const std::string late = l.eval("(async () => { let worst = 0; for (let i = 0; i < 40; ++i) { const at = performance.now(); await new Promise(d => setTimeout(d, 10)); worst = Math.max(worst, performance.now() - at - 10); } return worst; })()");
  std::printf("  a 10 ms timer's worst lateness: %s ms\n", late.c_str());
  EXPECT(std::atof(late.c_str()) < 60);
  // Quiet: the loop isn't turned at all, and the processor has next to nothing to do.
  l.until([] { return false; }, 1);
  l.turns = 0;
  const double before = processor_seconds();
  l.until([] { return false; }, 3);
  const double busy = (processor_seconds() - before) / 3 * 100;
  std::printf("  quiet: %d turns in 3 s, %.2f%% of a processor\n", l.turns, busy);
  EXPECT(l.turns <= 3);
  EXPECT(busy < 3);
  // Another thread wakes it at once.
  std::atomic<bool> done{false};
  double woken = 0;
  std::thread t([&] { std::this_thread::sleep_for(std::chrono::milliseconds(300)), woken = now(), done = true, l.window.wake(); });
  EXPECT(l.until([&] { return done.load(); }, 5));
  std::printf("  woken after %.1f ms\n", (now() - woken) * 1000);
  EXPECT(now() - woken < 0.1);
  t.join();
  const double closing = now();
  l.window.close();
  std::printf("  closed in %.0f ms\n", (now() - closing) * 1000);
  EXPECT(now() - closing < 2.5);
}

// The state is there before a page's own scripts run and stays whole; what changed comes in one piece, before the answer
// of the action that changed it; one lost on the way brings everything again.
TEST(window_state_and_actions) {
  Launcher l;
  EXPECT(l.open(kExample));
  EXPECT(l.errors.empty());
  EXPECT(l.eval("Object.keys(launcher.state).sort().join()") == "\"asking,banner,controls,finder,games,groups,input,jobs,launcher,messages,picking,settings,store\"");
  EXPECT(l.eval("[launcher.interface, document.querySelectorAll('#covers button').length, launcher.state.games[1].name].join()") == "\"1,2,Second Game\"");

  // An action: the page's press, what it takes, the state, the answer.
  l.on_action = [&](const Action&, const Answer& answer) {
    l.window.state("games", Launcher::games("Changed Game"));
    l.window.state("messages", R"([{"id":1,"kind":"good","code":"x","values":{},"words":"Said."}])");
    answer.give(ok("j1"));
    return true;
  };
  EXPECT(l.eval("(async () => { window.told = []; launcher.on('change', n => told.push(n.join())); const a = await launcher.ask('play', {game: 'one'});"
                " return JSON.stringify([a, launcher.state.games[0].name, launcher.state.messages.length, told]); })()") ==
         R"("[{\"ok\":true,\"job\":\"j1\"},\"Changed Game\",1,[\"games,messages\"]]")");
  EXPECT(l.actions.size() == 1 && l.actions[0].name == "play" && l.actions[0].input == "{\"game\":\"one\"}");
  EXPECT(l.eval("document.getElementById('name').textContent") == "\"Changed Game\"");
  EXPECT(l.press("#next") == "true");  // a player's click on the example's own button
  EXPECT(l.until([&] { return l.actions.size() == 2; }));
  EXPECT(l.actions.back().name == "play");

  // Words with everything a text can hold.
  const std::string odd = "\"\\ </script> \xE2\x80\xA8 \xF0\x9F\x8E\xAE \x01 '`${1}";
  l.window.state("store", state::json_object({{"__proto__", state::json_text(odd)}, {"words", state::json_text(odd)}}));
  EXPECT(l.becomes("launcher.state.store.words === '\"\\\\ </script> \\u2028 \\u{1F3AE} \\u0001 \\'`${1}'", "true"));

  // Far more changes than anybody could draw: the last one is what is there, and nothing piles up.
  for (int i = 0; i < 20000; ++i) l.window.state("store", "{\"i\":" + std::to_string(i) + "}");
  EXPECT(l.becomes("launcher.state.store.i", "19999"));

  // One lost on the way: whole again with the next.
  l.window.test("lose");
  l.window.state("picking", "true");
  EXPECT(l.eval("launcher.state.picking") == "false");
  l.window.state("jobs", R"([{"id":"j1"}])");
  EXPECT(l.eval("(async () => { for (let i = 0; i < 50 && !launcher.state.picking; ++i) await new Promise(d => setTimeout(d, 20)); return [launcher.state.picking, launcher.state.jobs.length].join(); })()") == "\"true,1\"");

  // Events, and one page's own that fails keeps nothing from the others.
  EXPECT(l.eval("(window.got = [], launcher.on('game_started', () => { throw new Error('mine') }), launcher.on('game_started', g => got.push(g)), 1)") == "1");
  l.window.event("game_started", "\"one\"");
  EXPECT(l.becomes("got.join()", "\"one\""));
  EXPECT(l.until([&] { return l.said(l.errors, "mine"); }));

  // The page loaded again has it all, and an answer to the one before goes nowhere.
  std::vector<Answer> old;
  l.on_action = [&](const Action&, const Answer& answer) { return old.push_back(answer), true; };
  l.eval("(launcher.ask('check_updates'), 1)");
  EXPECT(l.until([&] { return !old.empty(); }));
  l.eval("(window.old = true, setTimeout(() => location.reload(), 0), 1)");
  EXPECT(l.until([&] { return l.eval("window.old === undefined && document.readyState === 'complete' && launcher.state.jobs.length") == "1"; }));
  old[0].give(ok());
  EXPECT(l.until([&] { return l.said(l.log, "an answer to a page that is gone"); }));
  l.nothing_failed();
}

// A banner item of the signed list on the example's page: its words, and its link by a player's press alone.
TEST(window_banner_link) {
  Launcher l;
  EXPECT(l.open(kExample));
  EXPECT(l.eval("document.getElementById('news').hidden") == "true");
  l.window.state("banner", R"({"hidden":false,"items":[{"id":"kites","title":"The kite launcher","words":"Fly <b>now</b>.","art":{},"game":null,"link":"web","look":{},"hidden":false},)"
                           R"({"id":"calm","title":"No wind today","words":"","art":{},"game":null,"link":null,"look":{},"hidden":false}]})");
  EXPECT(l.becomes("[...document.querySelectorAll('#news button')].map(b => b.innerText + b.disabled).join('|') === 'The kite launcher Fly <b>now</b>.false|No wind todaytrue'", "true"));
  // Nothing was pressed yet: a page can't open it by itself, nor by pressing its own button.
  const std::string asks = "launcher.ask('open_link', {item: 'kites', link: 'web'}).then(a => a.ok ? 'ok' : a.error.code)";
  EXPECT(l.eval(asks) == "\"no_press\"");
  l.eval("(document.querySelector('#news button').click(), 1)");
  EXPECT(l.eval("1") == "1" && l.actions.empty());

  const auto opened = [&](size_t n) { return l.until([&] { return l.actions.size() == n; }) && l.actions.back().name == "open_link" && l.actions.back().input == R"({"item":"kites","link":"web"})"; };
  l.press("#news button");
  EXPECT(opened(1));
  EXPECT(l.eval(asks) == "\"no_press\"" && l.actions.size() == 1);  // one press, one link
  l.eval("(document.querySelector('#news button').focus(), 1)");
  l.ask("key Enter");
  EXPECT(opened(2));
  l.window.input("press");
  EXPECT(opened(3));
  l.nothing_failed();
}

// Whatever the launcher does with an action, its page gets one answer: also when nobody has it, when it is forgotten, when
// the answer isn't one, and from any thread. What is dropped or given once the page or the window is gone goes nowhere.
TEST(window_every_action_is_answered) {
  Launcher l;
  EXPECT(l.open(kExample));
  const auto ask = [&] {
    return l.eval("(async () => { const a = await Promise.race([launcher.ask('repair', {game: 'one'}), new Promise(d => setTimeout(() => d({error: {code: 'none'}}), 3000))]);"
                  " return a.ok ? 'ok ' + (a.job || '') : a.error.code; })()");
  };
  const auto gone = [&] { return std::count_if(l.log.begin(), l.log.end(), [](const std::string& w) { return w.find("an answer to a page that is gone") != std::string::npos; }); };
  l.on_action = [](const Action&, const Answer&) { return false; };
  EXPECT(ask() == "\"unknown_action\"");
  EXPECT(l.said(l.errors, "repair: this launcher can't do that"));
  l.on_action = [](const Action&, const Answer&) { return true; };
  EXPECT(ask() == "\"failed\"");
  for (const char* odd : {"", "not JSON", "null", "7", "{}", "{\"ok\":false}", "{\"ok\":\"yes\"}"}) {
    l.on_action = [&](const Action&, const Answer& answer) { return answer.give(odd), true; };
    EXPECT(ask() == "\"failed\"");
  }
  l.on_action = [](const Action&, const Answer& answer) { return answer.give(ok("j1")), answer.give(ok("j2")), false; };
  EXPECT(ask() == "\"ok j1\"");

  std::thread other;
  for (const bool given : {true, false}) {
    l.on_action = [&](const Action&, const Answer& answer) {
      other = std::thread([answer = std::make_unique<Answer>(answer), given]() mutable {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        if (given) answer->give(ok("j3"));
        answer.reset();
      });
      return true;
    };
    EXPECT(ask() == (given ? "\"ok j3\"" : "\"failed\""));
    other.join();
  }
  EXPECT(gone() == 0);  // a second answer to any of them would be one to nobody

  // Another page meanwhile.
  std::vector<Answer> kept;
  l.on_action = [&](const Action&, const Answer& answer) { return kept.push_back(answer), true; };
  l.eval("(launcher.ask('check_updates'), 1)");
  EXPECT(l.until([&] { return kept.size() == 1; }));
  l.eval("(window.old = true, setTimeout(() => location.reload(), 0), 1)");
  EXPECT(l.until([&] { return l.eval("window.old === undefined && document.readyState === 'complete' && launcher.state.games.length") == "2"; }));
  kept.clear();
  EXPECT(l.until([&] { return gone() > 0; }));
  EXPECT(ask() == "\"none\"");  // still kept
  EXPECT(gone() == 1);

  // The window closed meanwhile, and another opened: its actions are counted from 1 again.
  l.eval("(launcher.ask('check_updates'), 1)");
  EXPECT(l.until([&] { return kept.size() == 2; }));
  l.window.close();
  kept[1].give(ok());
  l.window.tick();
#if !defined(__APPLE__)  // Chromium starts once in a program's life there
  kept.clear(), l.log.clear();
  EXPECT(l.open(kExample));
  for (int i = 0; i < 12; ++i) l.eval("(window.all = [...window.all || [], launcher.ask('check_updates')], 1)");
  EXPECT(l.until([&] { return kept.size() == 12; }));
  l.window.close();
  EXPECT(l.open(kExample));
  std::vector<Answer> before;
  before.swap(kept);
  l.eval("(window.count = 0, 1)");
  for (int i = 0; i < 12; ++i) l.eval("(launcher.ask('check_updates').then(() => ++count), 1)");
  EXPECT(l.until([&] { return kept.size() == 12; }));
  before.clear();
  l.window.tick();
  EXPECT(l.eval("new Promise(d => setTimeout(() => d(count), 300))") == "0");
#endif
  kept.clear();
  l.nothing_failed();
}

// An unknown action, a wrong input, a page's mistake and a page that asks too much are answered and said.
TEST(window_says_what_is_wrong) {
  Launcher l;
  EXPECT(l.open(kExample));
  const auto ask = [&](const std::string& js) { return l.eval("(async () => { const a = await " + js + "; return a.ok ? 'ok' : a.error.code + ': ' + a.error.words; })()"); };
  EXPECT(ask("launcher.ask('format_disk')") == "\"unknown_action: there is no action format_disk\"");
  EXPECT(ask("launcher.ask('../x y')") == "\"unknown_action: there is no action of that name\"");
  EXPECT(ask("launcher.ask('play')") == "\"bad_input: it needs game\"");
  EXPECT(ask("launcher.ask('play', {game: 7})") == "\"bad_input: game isn't a text\"");
  EXPECT(ask("launcher.ask('play', {game: 'one', path: '/etc'})") == "\"bad_input: it takes no path\"");
  EXPECT(ask("launcher.ask('update_all', {games: ['one', 2], launcher: true})") == "\"bad_input: games isn't a list of texts\"");
  EXPECT(ask("launcher.ask('store_set', {key: 'x', value: 'y'.repeat(200000)})") == "\"bad_input: too much at once\"");
  EXPECT(l.actions.empty());
  for (const char* words : {"format_disk", "it needs game", "it takes no path", "sent too much"}) EXPECT(l.said(l.errors, words));
  EXPECT(ask("launcher.ask('store_set', {key: 'x', value: 'y'.repeat(60000)})") == "\"ok\"");
  EXPECT(ask("launcher.ask('install', {game: 'one', change_folder: null})") == "\"ok\"");

  // Past the page's own script: the same query, with whatever it likes.
  const auto raw = [&](const std::string& request) { return l.eval("new Promise(d => launcherQuery({request: " + request + ", onSuccess: a => d(a), onFailure: (c, w) => d(c + ' ' + w)}))"); };
  EXPECT(raw("'action play {'").find("bad_input") != std::string::npos);
  EXPECT(raw("'action play {}\\nfailed ended x'").find("bad_input") != std::string::npos);
  EXPECT(raw("'action play ' + '['.repeat(1000)").find("bad_input") != std::string::npos);
  EXPECT(raw("'something else'") == "\"400 not a request\"");
  l.nothing_failed();

  // Its mistakes.
  l.eval("(setTimeout(() => { undefined_thing(); }, 0), Promise.reject(new Error('nobody took it')), 1)");
  EXPECT(l.until([&] { return l.said(l.errors, "undefined_thing is not defined") && l.said(l.errors, "nobody took it"); }));

  // Too much at once: those over the limit are answered at once, the launcher's own never sees them.
  l.actions.clear(), l.errors.clear();
  std::vector<Answer> later;
  l.on_action = [&](const Action&, const Answer& answer) { return later.push_back(answer), true; };
  EXPECT(l.eval("(async () => { const all = Array.from({length: 1000}, () => launcher.ask('check_updates')); const first = await Promise.any(all); window.rest = all; return first.error.code; })()") == "\"too_many\"");
  EXPECT(l.actions.size() == 64);
  EXPECT(l.errors.size() == 1);
  for (const Answer& a : later) a.give(ok());
  EXPECT(l.eval("(async () => (await Promise.all(rest)).filter(a => a.ok).length)()") == "64");
  // A page that complains without end doesn't fill the log.
  l.errors.clear();
  l.eval("(() => { for (let i = 0; i < 5000; ++i) console.error('again'); return 1; })()");
  EXPECT(l.errors.size() <= 101);
  // Nor one that writes without end; how many were left out is said by itself.
  l.log.clear();
  EXPECT(l.eval("(() => { for (let i = 0; i < 10000; ++i) console.log('again ' + i); return 1; })()") == "1");
  EXPECT(l.until([&] { return l.said(l.log, "window: page: and 9") && l.said(l.errors, "and 4"); }, 10));
  EXPECT(std::count_if(l.log.begin(), l.log.end(), [](const std::string& w) { return w.find("page: again") != std::string::npos; }) <= 200);
  EXPECT(l.eval("1 + 1") == "2");
  l.nothing_failed();
}

// A page can't get out: nothing is loaded, called, opened or saved but the launcher's own files, by itself or by a
// player's click. What it tried is said.
namespace {
void stay_inside(bool packed) {
  Listener outside(18182);
  EXPECT(outside.ok());
  Launcher l;
  Options o = l.options("tests/window/pages/limits");
  if (packed) o.pages = {package("limits", files_in(o.pages[0].at))};
  l.window.open(o);
  l.give();
  l.window.picture("mw3/cover", std::string(REKIT_SOURCE_DIR) + "/tests/window/pages/limits/cover.png");
  l.window.begin();
  EXPECT(l.ask("ready") == "true");
  EXPECT(l.until([&] { return l.eval("window.done === true") == "true"; }, 40));
  const std::string got = l.eval("Object.entries(tried).filter(([k, v]) => !v.startsWith('refused')).map(([k, v]) => k + ' ' + v).join('; ')");
  if (got != "\"\"") std::printf("  got out: %s\n", got.c_str());
  EXPECT(got == "\"\"");
  EXPECT(l.eval("Object.keys(tried).length") == "34" && l.eval("window.writtenRan === undefined") == "true");
  EXPECT(l.eval("[document.getElementById('art').naturalWidth, document.getElementById('none').naturalWidth].join()") == "\"2,0\"");
  for (const char* link : {"#web", "#blank", "#file", "#mail", "#save", "#pick", "#post"}) EXPECT(l.press(link) == "true");
  EXPECT(l.eval("location.href") == "\"launcher://ui/limits.html\"");
  for (const char* words : {"go to https://example.com/a-web-link: refused", "https://example.com/new-window: refused", "Not allowed to load local resource: file:///etc/hosts (limits.html:0)", "x-window-test://run", "open a file window: refused",
                            "save launcher://ui/limits.js: refused", "isn't there: launcher://art/mw3/none"}) {
    EXPECT(l.said(l.errors, words));
    if (!l.said(l.errors, words)) std::printf("  not said: %s\n", words);
  }
  // about:blank asks nobody: the first page is brought back.
  l.eval("(setTimeout(() => (location.href = 'about:blank'), 0), 1)");
  EXPECT(l.until([&] { return l.said(l.errors, "go to about:blank: refused"); }));
  EXPECT(l.until([&] { return l.eval("location.href + (window.tried ? ' again' : '')") == "\"launcher://ui/limits.html again\""; }));
  // A link in the player's own browser: by its name, and the launcher opens it.
  l.eval("(launcher.ask('open_link', {item: 'mw3', link: 'notes'}), 1)");
  EXPECT(l.until([&] { return !l.actions.empty(); }) && l.actions[0].name == "open_link" && l.actions[0].input == R"({"item":"mw3","link":"notes"})");
  l.nothing_failed();
  l.window.close();
  EXPECT(outside.heard().empty());
  for (const std::string& h : outside.heard()) std::printf("  reached the outside: %s\n", h.c_str());
}
}  // namespace
TEST(window_pages_stay_inside) { stay_inside(false); }
TEST(window_pages_of_a_package_stay_inside) { stay_inside(true); }

// A package's pages come from memory: read once, checked by its sum, there with their questions' style and their font also
// when its file is gone and a game has run meanwhile.
TEST(window_pages_of_a_package_come_from_memory) {
  Launcher l;
  Options o = l.options(kExample);
  Files files = files_in(o.pages[0].at);
  files["questions.css"] += "\n.ask { --ask-back: rgb(1, 2, 3); }";
  const PageSet own = o.pages[0], packed = package("example", files);
  o.pages = {packed, own};
  EXPECT(l.window.open(o));
  l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true" && l.until([&] { return l.pages.size() == 1; }) && l.pages[0] == "0 up");
  EXPECT(l.eval("document.getElementById('name').textContent") == "\"First Game\"" && l.errors.empty());
  EXPECT(fs::remove(packed.at));
  l.window.rest(true), l.until([] { return false; }, 1), l.window.rest(false);
  EXPECT(l.ask("ready") == "true" && l.eval("document.getElementById('name').textContent") == "\"First Game\"");
  const std::string question = R"({"id": "q", "title": "SURE?", "lines": [], "choices": [{"id": "a", "words": "YES"}], "start_on": "a", "back": "a"})";
  EXPECT(l.window.ask(question) && l.ask("ready-over") == "true");
  l.window.test("at over");
  EXPECT(l.eval("getComputedStyle(document.querySelector('.ask')).backgroundColor") == "\"rgb(1, 2, 3)\"" && l.errors.empty());
  EXPECT(l.pages.size() == 1);
  l.nothing_failed();
}

// Each way pages don't come up, one after another in one window, and at last the launcher's own.
TEST(window_pages_that_do_not_come_up_are_passed_over) {
  Launcher l;
  Options o = l.options(kExample);
  const PageSet own = o.pages[0];
  const std::string head = "<!doctype html><title>x</title>", button = "<button>PLAY</button>";
  PageSet changed = package("changed", {{"index.html", head + button}});
  std::ofstream(changed.at, std::ios::binary | std::ios::app) << " ";
  const std::vector<std::pair<PageSet, std::string>> bad = {
      {package("process", {{"index.html", head + "<p>x"}}), "ended the page's process ended"},  // ended below
      {changed, "damaged its file isn't the one"},
      {{std::string(REKIT_TEST_TMP) + "/none.zip", std::string(64, '0')}, "damaged its file can't be read"},
      {package("interface", {{"index.html", head + button}}, 2), "pages the pages are written for interface 2"},
      {package("start", {{"other.html", head + button}}), "pages page.json names index.html"},
      {package("throws", {{"index.html", head + "<script src=a.js defer></script>" + button}, {"a.js", "launcher.nothing.there();"}}), "error a script's error at a.js:1: Uncaught TypeError"},
      {package("syntax", {{"index.html", head + "<script src=a.js></script>" + button}, {"a.js", "const = ;"}}), "error a script's error at a.js:1: Uncaught SyntaxError"},
      {package("promise", {{"index.html", head + "<script src=a.js></script>" + button}, {"a.js", "(async () => { await 0; throw new Error('mine'); })();"}}), "error a script's error at a.js:1: mine"},
      {package("written", {{"index.html", head + "<script>1</script>" + button}}), "error a script is written in the page itself, not in a file, at index.html:1"},
      {package("script", {{"index.html", head + "<script src=gone/a.js></script>" + button}}), "missing a file is missing: gone/a.js"},
      {package("style", {{"index.html", head + "<link rel=stylesheet href=gone.css>" + button}}), "missing a file is missing: gone.css"},
      {package("empty", {{"index.html", head + "<p>PLAY</p>"}}), "nothing there is nothing on it to press"},
      {package("hidden", {{"index.html", head + "<link rel=stylesheet href=a.css>" + button}, {"a.css", "button { opacity: 0 }"}}), "nothing there is nothing on it to press"},
      {package("covered", {{"index.html", head + "<link rel=stylesheet href=a.css>" + button + "<div></div>"}, {"a.css", "div { position: fixed; inset: 0; background: #000 }"}}), "nothing there"},
      {package("hangs", {{"index.html", head + "<script src=a.js></script>" + button}, {"a.js", "for (;;) {}"}}), "late it wasn't there after 4 seconds"}};
  o.pages.clear();
  for (const auto& [set, why] : bad) o.pages.push_back(set);
  o.pages.push_back(own);
  EXPECT(l.window.open(o));
  l.give();
  EXPECT(l.ask("patience 20000 20000") == "true");
  l.window.begin();
  EXPECT(l.sees([&] { return l.eval("document.querySelector('p') !== null") == "true"; }, 15));
  EXPECT(l.ask("patience 4000 700") == "true");
  for (const Process& p : processes_of(program()))
    if (p.renderer) end_process(p.pid);
  EXPECT(l.until([&] { return l.pages.size() > bad.size() || !l.failed.empty(); }, 60));
  for (size_t i = 0; i < bad.size(); ++i) {
    const std::string got = i < l.pages.size() ? l.pages[i] : "nothing", want = std::to_string(i) + " " + bad[i].second;
    if (got.rfind(want, 0)) std::printf("  \"%s\", not \"%s\"\n", got.c_str(), want.c_str());
    EXPECT(got.rfind(want, 0) == 0);
  }
  EXPECT(!l.pages.empty() && l.pages.back() == std::to_string(bad.size()) + " up");
  EXPECT(l.eval("document.getElementById('name').textContent") == "\"First Game\"");
  l.on_action = [](const Action&, const Answer& answer) { return answer.give(ok("j1")), true; };
  EXPECT(l.eval("(async () => (await launcher.ask('play', {game: 'one'})).job)()") == "\"j1\"" && l.actions.size() == 1);
  EXPECT(l.ask("ready") == "true");  // the window was shown with these alone: once
  l.nothing_failed();
}

// What the launcher refuses isn't an error: launcher.ask() has always an answer, so a page that asks at its start, without a
// connection and without looking at the answer, comes up. A script that then takes the answer for a good one fails.
TEST(window_pages_that_ask_and_are_refused_come_up) {
  for (const char* script : {"launcher.ask('check_updates');", "(async () => { await launcher.ask('check_updates'); await launcher.ask('nonsense', {a: 1}); })();",
                             "(async () => { (await launcher.ask('notes_get', {game: 'one'})).notes[0]; })();"}) {
    Launcher l;
    Options o = l.options(kExample);
    o.pages.insert(o.pages.begin(), package("asks", {{"index.html", "<!doctype html><title>x</title><script src=a.js></script><button>PLAY</button>"}, {"a.js", script}}));
    l.on_action = [](const Action&, const Answer& answer) { return answer.give(refused("offline", "There is no connection.")), true; };
    EXPECT(l.window.open(o));
    l.give(), l.window.begin();
    EXPECT(l.until([&] { return !l.pages.empty(); }));
    const std::string want = std::strstr(script, ".notes[0]") ? "0 error a script's error at a.js:1: Cannot read" : "0 up";
    EXPECT(!l.pages.empty() && l.pages[0].rfind(want, 0) == 0);
    if (l.pages.empty() || l.pages[0].rfind(want, 0)) std::printf("  %s: %s\n", script, l.pages.empty() ? "nothing" : l.pages[0].c_str());
    l.nothing_failed();
#if defined(__APPLE__)
    break;  // one window a process
#endif
  }
}

// Up, and later its process ends again and again: the next, though the player has seen it. The last keep what they had: they
// are loaded again, and then it is over.
TEST(window_pages_whose_process_keeps_ending) {
  Launcher l;
  Options o = l.options(kExample);
  o.pages.insert(o.pages.begin(), package("example", files_in(o.pages[0].at)));
  EXPECT(l.window.open(o));
  l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true" && l.until([&] { return l.pages.size() == 1; }));
  for (int i = 0; i < 8 && l.failed.empty(); ++i) {
    const size_t said = l.errors.size();
    for (const Process& p : processes_of(program()))
      if (p.renderer) end_process(p.pid);
    EXPECT(l.until([&] { return l.errors.size() > said; }));
    if (i == 3) {
      EXPECT(l.until([&] { return l.pages.size() == 3; }));
      EXPECT(l.pages.size() == 3 && l.pages[1].rfind("0 ended", 0) == 0 && l.pages[2] == "1 up");
    }
    if (i < 7) EXPECT(l.ask("ready") == "true" && l.eval("document.getElementById('name').textContent") == "\"First Game\"");
    if (i == 2) EXPECT(l.pages.size() == 1);
  }
  EXPECT(l.until([&] { return !l.failed.empty(); }) && l.failed == "ended");
}

// None comes up, the launcher's own neither: failed(), and the system's box takes over (window_plain_box).
TEST(window_pages_none_of_which_comes_up) {
  const fs::path own = fs::path(REKIT_TEST_TMP) / "own";
  fs::create_directories(own);
  std::ofstream(own / "page.json") << R"({"interface": 1})";
  std::ofstream(own / "index.html") << "<!doctype html><script src=gone.js></script><p>x";
  const std::string marker = std::string(REKIT_TEST_TMP) + "/data/window-opening";
  Launcher l;
  Options o = l.options(kExample);
  o.pages = {package("bad", {{"index.html", "<!doctype html><script src=gone.js></script>"}}), {own.generic_string(), {}}};
  const auto what = [&] {
    std::string s;
    return std::ifstream(marker) >> s, s;
  };
  EXPECT(l.window.open(o) && what() == "package");
  l.give();
  EXPECT(l.ask("patience 3000 500") == "true");
  l.window.begin();
  EXPECT(l.until([&] { return l.pages.size() == 1; }) && what() == "pages");  // the launcher's own from here on
  EXPECT(l.until([&] { return !l.failed.empty(); }));
  EXPECT(l.failed == "pages" && l.failed_words == "there is nothing on it to press" && l.pages.size() == 1 && l.pages[0].rfind("0 missing", 0) == 0 && !l.window.is_open());
#if !defined(__APPLE__)
  // A launcher that ended while it opened a package tries again: the keeper chooses other pages. While its own: not at once.
  for (const char* left : {"package", "pages", ""}) {
    std::ofstream(marker) << left << "\n";
    l.failed.clear(), l.window.open(l.options(kExample)), l.window.tick();
    EXPECT(l.failed == (std::string(left) == "package" ? "" : "last_time"));
    l.window.close();
  }
  o.pages.clear(), l.window.open(o), l.window.tick();
  EXPECT(l.failed == "pages");
#endif
}

// Words can't become markup, by any way this Chromium has.
TEST(window_text_stays_text) {
  Launcher l;
  l.window.open(l.options("tests/window/pages/text"));
  l.give();
  l.window.state("store", R"({"words":"<b>bold</b><a href='https://example.com'>x</a><img src='/x.png' onerror='window.ran = true'><script>window.ran = true</script>"})");
  l.window.begin();
  EXPECT(l.ask("ready") == "true");
  EXPECT(l.eval("made.shown") == "true");
  const std::string in = l.eval("Object.entries(made).filter(([k, v]) => k !== 'shown' && v !== 0).map(([k, v]) => k + ' ' + v).join('; ')");
  if (in != "\"\"") std::printf("  went in: %s\n", in.c_str());
  EXPECT(in == "\"\"");
  std::printf("  tried %s; still there, refused at use: %s\n", l.eval("Object.keys(made).length - 1").c_str(), l.eval("[...new Set(left)].join()").c_str());
  EXPECT(std::atoi(l.eval("Object.keys(made).length").c_str()) > 15);
  EXPECT(l.eval("window.ran === undefined") == "true");
  l.nothing_failed();
}

// What the launcher is told when the window can't be opened, and what it hears of a window that isn't right.
TEST(window_that_cannot_open_says_why) {
  const auto why = [](const std::function<void(Options*)>& change, const std::string& stand_in = {}) {
    Launcher l;
    if (!stand_in.empty()) set_env("REKIT_WINDOW_STAND_IN", stand_in);
    Options o = l.options(kExample);
    change(&o);
    l.window.open(o), l.give(), l.window.begin();
    l.until([&] { return !l.failed.empty(); }, 30);
    EXPECT(!l.window.is_open());
    std::printf("  %s: %s\n", l.failed.c_str(), l.failed_words.c_str());
    return l.failed;
  };
  EXPECT(why([](Options* o) { o->program += ".gone"; }) == "missing");
#if defined(__APPLE__)
  EXPECT(why([](Options* o) { o->program = REKIT_SOURCE_DIR "/README.md"; }) == "start");  // Chromium itself once a process: the rest is the other systems'
  EXPECT(why([](Options* o) { o->pages[0].at += "/none"; }) == "pages");
#else
  const std::string pages = std::string(REKIT_TEST_TMP) + "/pages";
  fs::create_directories(pages);
  const auto page = [&](const std::string& json) { return std::ofstream(pages + "/page.json") << json, [pages](Options* o) { o->pages = {{pages, {}}}; }; };
  EXPECT(why([](Options* o) { o->pages[0].at += "/none"; }) == "pages");
  EXPECT(why(page("{")) == "pages");
  EXPECT(why(page(R"({"interface": 2, "start": "index.html"})")) == "pages");
  const auto self_as = [](Options* o) { o->program = self().string(); };
  EXPECT(why(self_as, "version") == "version");
  EXPECT(why(self_as, "half") == "ended");      // ends in the middle of a line: that line is nothing
  {  // one that never stops talking: the launcher gets its turn back each time, and the end when it is behind
    set_env("REKIT_WINDOW_STAND_IN", "flood");
    Launcher l;
    Options o = l.options(kExample);
    self_as(&o);
    l.window.open(o);
    double longest = 0;
    for (int i = 0; i < 5 && l.failed.empty(); ++i) {
      const double at = now();
      l.window.wait(1000), l.window.tick();
      longest = std::max(longest, now() - at);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const double at = now();
    l.until([&] { return !l.failed.empty(); });
    EXPECT(l.failed == "protocol");
    EXPECT(longest < 1 && now() - at < 2);
  }
  EXPECT(why(self_as, "long") == "protocol");
  EXPECT(why(self_as, "unknown") == "protocol");
  {  // a window that passes a page's wrong actions on: the launcher checks them itself
    set_env("REKIT_WINDOW_STAND_IN", "wrong");
    Launcher l;
    Options o = l.options(kExample);
    self_as(&o);
    l.window.open(o);
    EXPECT(l.until([&] { return l.actions.size() == 1; }));
    EXPECT(l.actions[0].name == "quit" && l.said(l.errors, "there is no action format_disk") && l.said(l.errors, "it needs game"));
  }
  // One that takes nothing: the launcher never waits for it, and says so once two thousand lines are waiting.
  {
    set_env("REKIT_WINDOW_STAND_IN", "stuck");
    Launcher l;
    Options o = l.options(kExample);
    self_as(&o);
    l.window.open(o);
    const double at = now();
    for (int i = 0; i < 5000; ++i) l.window.event("back", "\"" + std::string(500, 'x') + "\"");
    std::printf("  5000 lines given in %.0f ms\n", (now() - at) * 1000);
    EXPECT(now() - at < 1);
    const double closing = now();
    l.window.tick();
    EXPECT(l.failed == "stuck");
    EXPECT(now() - closing < 1);  // one that is stuck isn't waited for
  }
#endif
}

#if defined(__linux__)
// Linux: what the window's program lacks is named, and the package's own copy is taken for that alone.
TEST(window_libraries) {
  const std::string at = std::string(REKIT_TEST_TMP) + "/libraries", program = at + "/needs", a = "librekit_test_needed_a.so", b = "librekit_test_needed_b.so";
  const char* const given = std::getenv("LD_LIBRARY_PATH");  // the test run's own
  const std::string own = given ? given : "";
  unsetenv("LD_LIBRARY_PATH");
  fs::remove_all(at), fs::create_directories(at);
  fs::copy_file(REKIT_TEST_NEEDS, program);
  const auto pack = [&](const std::string& l) {
    fs::create_directories(at + "/libraries/" + l);
    return fs::copy_file(std::string(REKIT_TEST_NEEDED) + "/" + l, at + "/libraries/" + l + "/" + l);
  };
  EXPECT(find_libraries(program).missing == std::vector<std::string>{a});
  Launcher w;
  Options o = w.options(kExample);
  o.program = program;
  EXPECT(!w.window.open(o));
  w.window.tick();
  EXPECT(w.failed == "libraries" && w.failed_words == a);
  EXPECT(pack(a));
  Libraries l = find_libraries(program);
  EXPECT(l.missing == std::vector<std::string>{b});  // the package's own needs one too
  EXPECT(pack(b));
  l = find_libraries(program);
  EXPECT(l.missing.empty() && l.path == at + "/libraries/" + a + ":" + at + "/libraries/" + b);
  EXPECT(WEXITSTATUS(std::system(("LD_LIBRARY_PATH='" + l.path + "' '" + program + "'").c_str())) == 7);
  set_env("LD_LIBRARY_PATH", REKIT_TEST_NEEDED);  // a system that has them: the package's aren't looked at
  EXPECT(find_libraries(program).path == REKIT_TEST_NEEDED);
  unsetenv("LD_LIBRARY_PATH");
  EXPECT(find_libraries("/bin/true").missing.empty() && find_libraries("/bin/true").path.empty());
  if (given) set_env("LD_LIBRARY_PATH", own);
}
#endif

// Half lines wait for their rest, one past the limit is the end, and a state still waiting is replaced.
TEST(window_lines_and_queue) {
  std::vector<std::string> got;
  Lines lines(10);
  const auto keep = [&](std::string l) { got.push_back(std::move(l)); };
  EXPECT(lines.feed("ab", keep) && lines.feed("c\nde", keep) && got == std::vector<std::string>{"abc"} && lines.half() == 2);
  EXPECT(lines.feed("f\n\n0123456789\n", keep) && (got == std::vector<std::string>{"abc", "def", "", "0123456789"}));
  EXPECT(!lines.feed("0123456789a", keep) && got.size() == 4);

  Queue q;
  std::string l;
  EXPECT(q.push("state a 1", "a") && q.push("answer 1") && q.push("state a 2", "a") && q.push("state b 1", "b"));
  got.clear();
  while (q.take(&l)) got.push_back(l);
  EXPECT((got == std::vector<std::string>{"state a 2", "answer 1", "state b 1"}));
  EXPECT(!q.wait(0));
  q.wake();
  EXPECT(q.wait(0) && !q.wait(0));
  for (size_t i = 0; i < kMostWaiting; ++i) EXPECT(q.push("x"));
  EXPECT(!q.push("x"));
  q.end("last");
  while (q.take(&l)) {}
  EXPECT(l == "last" && q.ended() && q.wait(-1));

  bool known = false;
  EXPECT(check_action("quit", "{}", &known).empty() && known);
  EXPECT(!check_action("quit", "[]", &known).empty() && known);
  EXPECT(!check_action("quit", "{} x", &known).empty());
  EXPECT(!check_action("nothing", "{}", &known).empty() && !known);
}

// The page's process is inside Chromium's sandbox. Linux: where the system refuses it the window opens without, and the
// log has the reason; elsewhere a sandbox that can't start is an error, and there is no switch for it.
TEST(window_sandbox) {
  {
    Launcher l;
    EXPECT(l.open(kExample));
    const std::vector<Process> all = processes_of(program());
    int inside = 0;
    for (const Process& p : all) inside += p.renderer && sandboxed(p.pid);
    std::printf("  %zu processes, %d of the page's inside the sandbox\n", all.size(), inside);
    EXPECT(inside >= 1);
#if defined(__APPLE__)  // signed, the page's alone may make code (mac/in_app.sh)
    for (const Process& p : all) {
      if (p.graphics) continue;  // "(GPU)" only where Chromium may draw 3D by the processor
      char path[PROC_PIDPATHINFO_MAXSIZE] = "";
      proc_pidpath(static_cast<pid_t>(p.pid), path, sizeof path);
      const std::string at = path, own = p.renderer ? " Helper (Renderer)" : " Helper";
      if (at.size() < own.size() || at.compare(at.size() - own.size(), own.size(), own) != 0) std::printf("  %s runs from %s\n", own.c_str(), path);
      EXPECT(at.size() > own.size() && at.compare(at.size() - own.size(), own.size(), own) == 0);
    }
#elif defined(__linux__)
    EXPECT(l.said(l.log, "Chromium's sandbox: on"));
#endif
  }
#if defined(__linux__)
  for (const bool rights : {false, true}) {  // last: what a process refuses itself it can't have again, so each in one of its own
    const int code = in_a_child([&] {
      if (!refuse_namespaces(rights)) return 9;
      Launcher l;
      const bool open = l.open(kExample) && l.eval("document.getElementById('name').textContent") == "\"First Game\"";
      const bool said = l.said(l.log, rights ? "sandbox: off, this system gives a user namespace no rights" : "sandbox: off, this system refuses user namespaces");
      return !open ? 1 : !said ? 2 : !l.errors.empty() ? 3 : 0;
    });
    std::printf("  refused%s: %d\n", rights ? " its rights" : "", code);
    EXPECT(code == 0);
  }
#elif defined(_WIN32)
  Launcher l;
  set_env("REKIT_WINDOW_STAND_IN", "no_sandbox " + program());
  l.program = self().string();
  l.open(kExample);
  EXPECT(l.failed == "sandbox");
#endif
}

#if defined(__APPLE__)
// The Mac: an app whose framework has lost the sandbox's library doesn't show a page without it.
TEST(window_sandbox_missing_is_an_error) {
  if (const char* inner = std::getenv("REKIT_WINDOW_INNER"); inner && *inner) {
    Launcher l;
    l.open(kExample);
    std::printf("  %s: %s\n", l.failed.c_str(), l.failed_words.c_str());
    EXPECT(l.failed == "sandbox");
    return;
  }
  const fs::path app = self().parent_path().parent_path().parent_path(), copy = fs::path(REKIT_TEST_TMP) / app.filename();
  EXPECT(copy_app(app, copy));
  EXPECT(fs::remove(copy / "Contents/Frameworks/Chromium Embedded Framework.framework/Versions/A/Libraries/libcef_sandbox.dylib") ||
         fs::remove(copy / "Contents/Frameworks/Chromium Embedded Framework.framework/Libraries/libcef_sandbox.dylib"));
  set_env("REKIT_WINDOW_INNER", "1");
  EXPECT(run_program(copy / "Contents/MacOS" / self().filename()) == 0);
}
#endif

// The launcher gone, however it went: nothing of the window stays. Started by hand, the window says what it is.
TEST(window_ends_with_its_launcher) {
  if (const char* inner = std::getenv("REKIT_WINDOW_INNER"); inner && *inner) {
    static Launcher l;
    std::printf("  a launcher with its window open: %s\n", l.open(kExample) ? "yes" : "no");
    std::fflush(stdout);
    std::_Exit(l.failed.empty() ? 42 : 1);  // without a word to the window
  }
  set_env("REKIT_WINDOW_INNER", "1");
  EXPECT(run_program(self()) == 42);
  const double at = now();
  size_t left = 1;
  while (now() - at < 5 && (left = processes_of(program()).size()) > 0) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  std::printf("  gone after %.0f ms\n", (now() - at) * 1000);
  EXPECT(left == 0);
#if !defined(__APPLE__)
  const std::string words = output_of(program());
  std::printf("  by hand: %s\n", words.c_str());
  EXPECT(words.find("Start the launcher instead") != std::string::npos);
#endif
}

namespace {
state::Question uninstall(int lines = 2) {
  state::Question q;
  q.id = "uninstall", q.title = "UNINSTALL FIRST GAME?";
  for (int i = 0; i < lines; ++i) q.lines.push_back(i ? "Your pilots, saves, settings and mods stay. Line " + std::to_string(i) : "Removes this folder:");
  q.folder = "/games/First Game";
  q.choices = {{"yes", "UNINSTALL", "Your game files stay", true}, {"all", "UNINSTALL AND REMOVE GAME FILES", "", true}, {"no", "KEEP IT", "", false}};
  q.start_on = "yes", q.back = "no";  // a careless one: it starts on what can't be undone
  return q;
}
bool shows(Launcher& l, const state::Question& q) {
  l.window.test("at page");
  const bool yes = l.window.ask(state::to_json(q)) && l.ask("ready-over") == "true";
  l.window.test("at over");
  return yes;
}
void rest(Launcher& l, double seconds = .45) { l.until([] { return false; }, seconds); }  // a press sooner than that doesn't count
}  // namespace

// A question: over the page, which can't see, answer or cover it; the safe answer first; one answer, the player's own.
TEST(window_question) {
  Launcher l;
  EXPECT(l.open(kExample));
  l.eval("(window.heard = [], ['mousedown', 'mousemove', 'keydown', 'keyup', 'click', 'wheel'].forEach(n => addEventListener(n, () => heard.push(n), true)), document.getElementById('next').focus(), 1)");
  EXPECT(l.eval("document.hasFocus()") == "true");
  EXPECT(!l.window.ask("{") && !l.window.ask(R"({"id":"x","choices":[{"id":"a"}],"back":"b"})"));
  EXPECT(shows(l, uninstall()));
  l.eval("(document.querySelector('[data-choice=yes]').click(), 1)"), l.ask("key Enter");  // meant for the page: at once doesn't count
  EXPECT(!l.window.ask(state::to_json(uninstall())));  // one at a time
  EXPECT(l.eval("[...document.querySelectorAll('.ask-words')].map(e => e.textContent).join('|')") ==
         "\"UNINSTALL FIRST GAME?|Removes this folder:|Your pilots, saves, settings and mods stay. Line 1|/games/First Game|CHANGE FOLDER|UNINSTALL|Your game files stay|UNINSTALL AND REMOVE GAME FILES|KEEP IT\"");
  EXPECT(l.eval("document.activeElement.dataset.choice") == "\"no\"");
  EXPECT(l.eval("getComputedStyle(document.querySelector('.ask')).backgroundColor") == "\"rgb(45, 55, 68)\"");  // the example's own style
  EXPECT(l.errors.empty());

  // Nor one that is held since before.
  rest(l);
  EXPECT(l.eval("['Enter', ' ', 'Escape'].map(key => document.activeElement.dispatchEvent(new KeyboardEvent('keydown', {key, repeat: true, bubbles: true, cancelable: true}))).join()") == "\"false,false,false\"");
  if (const char* to = std::getenv("REKIT_WINDOW_PICTURES")) l.ask("picture " + std::string(to) + "/question.png");
  EXPECT(l.answered.empty());

  // The page: no keys, no way to the question's address, no answering for the player.
  l.window.test("at page");
  EXPECT(l.eval("(window.focus(), document.getElementById('next').focus(), document.hasFocus())") == "false");
  EXPECT(l.eval("new Promise(d => launcherQuery({request: 'answer yes', onSuccess: () => d('taken'), onFailure: (c, w) => d(w)}))") == "\"not a request\"");
  l.eval("(setTimeout(() => { location.href = 'launcher://ask/ask.html'; }, 0), 1)");
  EXPECT(l.until([&] { return l.said(l.errors, "go to launcher://ask/ask.html: refused"); }));
  EXPECT(l.eval("heard.length") == "0");
  EXPECT(l.answered.empty());

  // The player: arrows, then Enter; the keyboard is the page's again, on the button it came from.
  l.window.test("at over");
  l.ask("key Left");
  EXPECT(l.eval("document.activeElement.dataset.choice") == "\"all\"");
  l.ask("key Right"), l.ask("key Right"), l.ask("key Enter");
  EXPECT(l.until([&] { return !l.answered.empty(); }) && l.answered == std::vector<std::string>{"uninstall no"});
  l.window.test("at page");
  EXPECT(l.becomes("[document.hasFocus(), document.activeElement.id].join()", "\"true,next\""));
  l.eval("(heard.length = 0, 1)"), l.ask("key Down");
  EXPECT(l.eval("heard.includes('keydown')") == "true");

  // By mouse, and Escape. One taken back has no answer.
  EXPECT(shows(l, uninstall()));
  rest(l), l.press("[data-choice=yes]");
  EXPECT(l.until([&] { return l.answered.size() == 2; }) && l.answered[1] == "uninstall yes");
  EXPECT(shows(l, uninstall()));
  rest(l), l.ask("key Escape");
  EXPECT(l.until([&] { return l.answered.size() == 3; }) && l.answered[2] == "uninstall no");
  EXPECT(shows(l, uninstall()));
  l.window.unask();
  EXPECT(shows(l, uninstall()));  // the next one, at once
  EXPECT(l.answered.size() == 3);
  rest(l), l.press(".ask-change");
  EXPECT(l.until([&] { return l.answered.size() == 4; }) && l.answered[3] == "uninstall change_folder");

  // Its process ends: the answer is no.
  rest(l, .5);
  const std::vector<Process> before = processes_of(::program());
  EXPECT(shows(l, uninstall()));
  for (const Process& p : processes_of(::program()))
    if (p.renderer && std::none_of(before.begin(), before.end(), [&](const Process& b) { return b.pid == p.pid; })) end_process(p.pid);
  EXPECT(l.until([&] { return l.answered.size() == 5; }) && l.answered[4] == "uninstall no" && l.said(l.errors, "the question's process ended"));
  l.window.test("at page");
  EXPECT(l.eval("document.querySelectorAll('#covers button').length") == "2");  // the page's own is as it was
  l.nothing_failed();
}

// A launcher's stylesheet can do what it likes to a question but hide, change or cover a word or a button: then the
// default style is used, the log says why, and the question is asked all the same.
TEST(window_question_style) {
  const fs::path pages = fs::path(REKIT_TEST_TMP) / "pages";
  fs::copy(fs::path(REKIT_SOURCE_DIR) / kExample, pages, fs::copy_options::recursive);
  Launcher l;
  Options o = l.options(kExample);
  o.pages = {{pages.generic_string(), {}}};
  l.window.open(o), l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true");
  size_t asked = 0;
  const auto looks = [&](const std::string& css, const std::string& why, const char* name = nullptr) {
    fs::remove(pages / "questions.css");
    if (css != "none") std::ofstream(pages / "questions.css", std::ios::binary) << css << "\n.ask { --ask-back: rgb(1, 2, 3); }\n";
    l.errors.clear();
    const bool shown = shows(l, uninstall());
    const std::string back = l.eval("getComputedStyle(document.querySelector('.ask')).backgroundColor");
    const char* pictures = std::getenv("REKIT_WINDOW_PICTURES");
    if (pictures && name) l.ask("picture " + std::string(pictures) + "/" + name + ".png");
    const bool own = back == "\"rgb(1, 2, 3)\"", right = why.empty() ? own && l.errors.empty() : !own && l.said(l.errors, "stylesheet for questions isn't used: " + why);
    if (!shown || !right) std::printf("  %s: shown %d, own %d, said: %s\n", css.c_str(), shown, own, l.errors.empty() ? "nothing" : l.errors[0].c_str());
    rest(l), l.ask("key Escape");
    EXPECT(shown && right);
    EXPECT(l.until([&] { return l.answered.size() == asked + 1; }));
    asked = l.answered.size();
  };
  // Fine: a box's own border and background aren't over it, nor is what decorates it beside its words.
  looks(".ask { border: 24px solid; border-image: linear-gradient(45deg, #c84, #246) 24 fill; box-shadow: 0 0 90px #c84; }", "", "border");
  looks(".ask { position: relative; background-image: linear-gradient(#0008, #0000); } .ask::before { content: ''; position: absolute; left: 0; top: 0; width: 14px; height: 14px; background: #c84; }"
        " .ask-choices { grid-template-columns: 1fr; } .ask-choice { text-transform: lowercase; border-radius: 2rem; } @keyframes glow { 50% { border-color: #fff; } } .ask-choice:focus { animation: glow 1s infinite; }", "", "corner");
  looks(".ask { animation: in .5s; } @keyframes in { from { opacity: 0; transform: scale(.2); } }", "");
  looks(".ask-choice { visibility: hidden !important; clip-path: circle(0) !important; } html { opacity: 0 !important; } .ask-title { content: url(x.png); }", "");  // the base's rules win
  // Not.
  looks("none", "it can't be loaded");
  looks("[data-choice=no] { display: none; }", "\"KEEP IT\" is too small");
  looks(".ask { position: relative; } .ask::after { content: ''; position: absolute; inset: 0; background: #400; pointer-events: none; }", "something covers \"UNINSTALL FIRST GAME?\"", "covered");
  looks(".ask-choice { position: relative; } .ask-choice::after { content: ''; position: absolute; inset: 0; background: #400; }", "something covers \"UNINSTALL\"");
  looks("body::before { content: ''; position: fixed; inset: 60% 0 0 0; background: #400; z-index: 9; }", "something covers");
  looks(".ask-title { color: transparent; }", "\"UNINSTALL FIRST GAME?\" can't be seen");
  looks("[data-danger] { opacity: 0 !important; }", "\"UNINSTALL\" can't be seen");
  looks("[data-choice=yes]::before { content: \"DON'T \"; }", "it adds words of its own");
  looks(".ask-choices { position: fixed; left: -4000px; }", "\"UNINSTALL\" isn't all in the box");
  looks(".ask { min-width: 3000px; }", "the box isn't all in the window");
  looks(".ask-choice { height: 1rem; padding: 0; flex: 0 0 5rem; overflow: hidden; }", "\"");
  looks(".ask { animation: in 1s 5s backwards; } @keyframes in { from { opacity: 0; } }", "it takes too long to open");
  // The color of what is behind it, whatever way it is written; and what is readable stays.
  looks(".ask-title { color: var(--ask-back); }", "\"UNINSTALL FIRST GAME?\" has the color of what is behind it", "same");
  looks(".ask-choice { background: oklch(.95 0 0); color: #eee; }", "\"UNINSTALL\" has the color of what is behind it");
  looks(".ask-line { color: #333; }", "\"Removes this folder:\" has the color");
  looks(".ask-title { opacity: .45; color: #888; }", "\"UNINSTALL FIRST GAME?\" has the color");
  looks(".ask { background: linear-gradient(#e6e9ee, #ddd); }", "\"UNINSTALL FIRST GAME?\" has the color");
  looks(".ask-choice { background: linear-gradient(#111, #444); } [data-choice=no] { background: #fff; color: color-mix(in srgb, black 80%, white); }", "", "light");
  looks("body { background: none; } .ask { background: #0008; }", "\"UNINSTALL FIRST GAME?\" has the color");  // the page under it may be white
  // Turned, mirrored, blurred, run together.
  looks(".ask-title { transform: scaleX(-1); }", "\"UNINSTALL FIRST GAME?\" is turned");
  looks("[data-choice=all] .ask-words { display: inline-block; rotate: 180deg; }", "\"UNINSTALL AND REMOVE GAME FILES\" is turned");
  looks("body { transform: rotate(180deg); }", "\"UNINSTALL FIRST GAME?\" is turned");
  looks("[data-choice=no] .ask-words { display: inline-block; rotate: y 180deg; }", "\"KEEP IT\" is turned");
  looks(".ask-title { transform: skewX(-8deg); } .ask-choice { scale: .95; }", "");
  looks("[data-choice=no] { letter-spacing: -.5em; }", "\"KEEP IT\" can't be read");
  looks(".ask-text { width: 9rem; } .ask-line { line-height: .1; }", "\"");
  looks("html, body, .ask, .ask-words { filter: blur(20px) !important; mix-blend-mode: difference !important; } .ask-title { writing-mode: vertical-rl !important; }", "", "blur");  // the base's rules win
  EXPECT(shows(l, uninstall()) && l.eval("[...document.querySelectorAll('html, body, .ask, .ask-words')].every(e => getComputedStyle(e).filter === 'none' && getComputedStyle(e).mixBlendMode === 'normal')") == "true");
  rest(l), l.ask("key Escape");
  EXPECT(l.until([&] { return l.answered.size() == asked + 1; }));
  asked = l.answered.size();
  l.ask("slow 1500");
  looks("", "it took over a second");
  l.ask("slow 0");

  // One that hides an answer only later is found while the question is open.
  std::ofstream(pages / "questions.css") << ".ask-choice { animation: gone 3s infinite step-end; } @keyframes gone { 50% { opacity: 0; } }";
  l.errors.clear();
  EXPECT(shows(l, uninstall()) && l.errors.empty());
  EXPECT(l.until([&] { return l.said(l.errors, "can't be seen"); }, 6));
  EXPECT(l.answered.size() == asked);

  // A small window and a long text: the text scrolls, the answers stay.
  l.window.unask(), l.window.test("at page"), l.ask("size 480 320"), l.errors.clear();
  std::ofstream(pages / "questions.css") << "";
  EXPECT(shows(l, uninstall(60)));
  EXPECT(l.errors.empty());
  EXPECT(l.eval("(() => { const t = document.querySelector('.ask-text'), r = document.querySelector('[data-choice=no]').getBoundingClientRect(); return innerWidth === 480 && innerHeight < 330 && t.scrollHeight > t.clientHeight * 3 && r.bottom < innerHeight; })()") == "true");
  l.ask("key PageDown");
  EXPECT(l.eval("document.querySelector('.ask-text').scrollTop > 0") == "true");
  if (const char* to = std::getenv("REKIT_WINDOW_PICTURES")) l.ask("picture " + std::string(to) + "/small.png");
  // No room for it at all: nobody saw it, so the answer is no.
  l.window.unask(), l.window.test("at page"), l.ask("size 60 40");
  EXPECT(l.window.ask(state::to_json(uninstall())));
  EXPECT(l.until([&] { return l.answered.size() == asked + 1; }) && l.answered.back() == "uninstall no" && l.said(l.errors, "a question couldn't be shown"));
  l.nothing_failed();
}

// A file dragged over the window: the page hears nothing of it, the launcher has its path.
TEST(window_drop) {
  Launcher l;
  l.drop_words = "DROP IT HERE";
  EXPECT(l.open(kExample));
  l.eval("(window.heard = [], ['dragenter', 'dragover', 'drop', 'dragleave'].forEach(n => addEventListener(n, () => heard.push(n), true)), 1)");
  const std::string file = REKIT_SOURCE_DIR "/README.md", two = file + "|" + REKIT_SOURCE_DIR "/CMakeLists.txt";
  const auto drag = [&](const std::string& what) {
    l.window.test("at page"), l.ask("drag " + what);
    const double at = now();
    const bool yes = l.ask("ready-over") == "true";
    std::printf("  the box came after %.0f ms\n", (now() - at) * 1000);
    l.window.test("at over");
    return yes;
  };
  EXPECT(drag(two));
  EXPECT(l.eval("[...document.querySelectorAll('.ask-words')].map(e => e.textContent).join('|')") == "\"DROP IT HERE|README.md|CMakeLists.txt\"");
  if (const char* to = std::getenv("REKIT_WINDOW_PICTURES")) l.ask("picture " + std::string(to) + "/drop.png");
  l.ask("drop");
  EXPECT(l.until([&] { return !l.dropped.empty(); }));
  EXPECT((l.dropped == std::vector<std::string>{file, REKIT_SOURCE_DIR "/CMakeLists.txt"}));
  // Taken away again.
  l.dropped.clear();
  EXPECT(drag(file));
  l.ask("leave");
  l.window.test("at page");
  EXPECT(l.becomes("document.hasFocus()", "true"));
  // It was gone before the box was there.
  EXPECT(drag(file));
  l.window.test("at page");
  EXPECT(l.becomes("document.hasFocus()", "true"));
  // A question that is open keeps its place.
  EXPECT(shows(l, uninstall()));
  l.window.test("at page"), l.ask("drag " + file), l.window.test("at over"), l.ask("drop");
  EXPECT(l.eval("document.querySelector('.ask').dataset.question") == "\"uninstall\"");
  EXPECT(l.dropped.empty() && l.answered.empty());
  l.window.test("at page");
  EXPECT(l.eval("heard.length + location.href") == "\"0launcher://ui/index.html\"");
  l.nothing_failed();
}

// The page authors' tool (tools/page_picture): what it is given reaches the page, and what went wrong is said.
TEST(window_page_picture) {
  const fs::path at = fs::path(REKIT_TEST_TMP) / "p i";
  fs::create_directories(at / "pages"), fs::create_directories(at / "art/one");
  fs::copy_file(REKIT_SOURCE_DIR "/tests/window/pages/limits/cover.png", at / "art/one/cover.png");
  std::ofstream(at / "pages/page.json") << R"({"interface": 1})";
  std::ofstream(at / "pages/index.html") << "<!DOCTYPE html><title>x</title><body><img id=i src='launcher://art/one/cover'><script src=a.js></script>";
  std::ofstream(at / "pages/a.js") << "const s = launcher.state, i = document.getElementById('i'); document.body.style.background = s.store.color || 'red'; launcher.on('back', () => launcher.ask('quit'));"
                                      "i.decode().then(() => console.log([innerWidth, innerHeight, s.launcher.title, s.games.length, i.naturalWidth > 0, s.asking].join())); if (s.store.wrong) throw Error('a mistake of mine');";
  std::ofstream(at / "good.json") << R"({"store": {"color": "blue"}})";
  std::ofstream(at / "wrong.json") << R"({"store": {"wrong": true}, "games": []})";
  std::ofstream(at / "none.json") << R"({"gams": []})";
  std::ofstream(at / "ask.json") << state::to_json(uninstall());
#if defined(__APPLE__)
  const std::string tool = REKIT_PAGE_PICTURE "/page-picture.app/Contents/MacOS/page-picture";
#else
  const std::string tool = REKIT_PAGE_PICTURE "/page-picture";
#endif
  std::string said;
  const auto run = [&](const std::string& pages, const std::string& picture, const std::string& more) {
    const auto q = [&](const std::string& name) { return "\"" + (at / name).make_preferred().string() + "\""; };
    std::string line = "\"" + fs::path(tool).make_preferred().string() + "\" " + q(pages) + " " + q(picture) + " --art " + q("art") + " " + more + " > " + q("said") + " 2>&1";
#if defined(_WIN32)
    line = "\"" + line + "\"";  // cmd takes the outer pair away
#endif
    const int code = std::system(line.c_str());
    std::ifstream in(at / "said");
    said.assign(std::istreambuf_iterator<char>(in), {});
#if defined(_WIN32)
    return code;
#else
    return code / 256;
#endif
  };
  const auto has = [&](const std::string& what) { return said.find(what) != std::string::npos || (std::printf("  it said: %s\n", said.c_str()), false); };
  const auto file = [&](const char* name) {
    std::ifstream in(at / name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  const auto quoted = [&](const char* name) { return "\"" + (at / name).string() + "\""; };
  EXPECT(run("pages", "new/a.png", "--size 640x480 --press back --state " + quoted("good.json")) == 0);
  EXPECT(has("log: 640,480,EXAMPLE,4,true,false") && has("asked: quit {}"));
  const std::string a = file("new/a.png");
  EXPECT(a.size() > 24 && a.substr(16, 8) == std::string("\0\0\x02\x80\0\0\x01\xE0", 8));  // a PNG's own width and height
  EXPECT(run("pages", "b.png", "--size 640x480 --question " + quoted("ask.json") + " --state " + quoted("wrong.json")) == 2);
  EXPECT(has("log: 640,480,EXAMPLE,0,true,true") && has("error: ") && has("a mistake of mine"));
  EXPECT(!file("b.png").empty() && file("b.png") != a);
  EXPECT(run("pages", "b.png", "--state " + quoted("none.json")) == 1 && has("has no \"gams\""));
  EXPECT(run("art", "b.png", "") == 1 && has("no page.json") && !fs::exists(at / "b.png"));  // the old picture isn't left as if it were the new
}

// REKIT_WINDOW_TEST_SCREEN: an Xvfb's, for the real window (Linux). "": none, so hidden.
namespace {
std::string given_screen() {
  const char* const s = std::getenv("REKIT_WINDOW_TEST_SCREEN");
  if (s && *s) set_env("DISPLAY", s), set_env("XDG_SESSION_TYPE", "x11"), set_env("WAYLAND_DISPLAY", "");
  return s ? s : "";
}
}  // namespace

constexpr char kMoving[] = "(() => { let n = 0; const go = () => { document.body.style.opacity = .5 + ++n % 50 / 100; requestAnimationFrame(go); }; go(); })()";

// The keyboard being set up: each key is the launcher's by its place, with its up whatever comes between, and no script of the
// page hears of one, not even one that listens before any other.
TEST(window_keys) {
  Launcher l;
  EXPECT(l.open(kExample));
  l.eval("(window.heard = [], ['keydown', 'keyup', 'keypress'].forEach(n => [window, document].forEach(o => o.addEventListener(n, () => heard.push(n), true))), launcher.on('back', () => heard.push('back')), launcher.on('move', () => heard.push('move')), document.getElementById('next').focus(), 1)");
  const auto are = [&](const std::vector<std::string>& all) {
    const bool yes = l.until([&] { return l.keys.size() >= all.size(); }, 5) && l.keys == all;
    if (!yes)
      for (const std::string& k : l.keys) std::printf("  %s\n", k.c_str());
    return l.keys.clear(), yes;
  };
  l.ask("key Space down"), l.window.keys(true), rest(l, .1), l.eval("(heard.length = 0, 1)"), l.ask("key Space up");  // pressed before: not one of these
#if !defined(__APPLE__)
  l.ask("key PrintScreen up");  // Windows says no more of it
  EXPECT(are({"PrintScreen+", "PrintScreen-"}));
#endif
  l.ask("key Tab"), l.ask("key Escape"), l.ask("key Enter"), l.ask("key Space"), l.ask("key Up"), l.ask("key A");
  EXPECT(are({"Tab+", "Tab-", "Escape+", "Escape-", "Enter+", "Enter-", "Space+", "Space-", "ArrowUp+", "ArrowUp-", "KeyA+", "KeyA-"}));
  EXPECT(l.eval("[heard.length, document.activeElement.id].join()") == "\"0,next\"");
  // Held: down once. A script's own key isn't one.
  l.ask("key A down"), l.ask("key A down"), l.eval("(dispatchEvent(new KeyboardEvent('keydown', {code: 'KeyB'})), 1)"), l.ask("key A up");
  EXPECT(are({"KeyA+", "KeyA-"}));
  // A question over the page takes the keyboard: what is held goes up, its keys are its own.
  l.ask("key A down");
  EXPECT(shows(l, uninstall()));
  EXPECT(are({"KeyA+", "KeyA-"}));
  rest(l), l.ask("key Escape");
  EXPECT(l.until([&] { return l.answered.size() == 1; }) && l.keys.empty());
  l.window.test("at page");
  EXPECT(l.becomes("document.hasFocus()", "true"));
  // The page loads again with one held, and the keyboard is still the launcher's.
  l.ask("key A down"), l.eval("(setTimeout(() => location.reload(), 20), window.old = 1)");
  EXPECT(are({"KeyA+", "KeyA-"}));
  EXPECT(l.becomes("!window.old && document.readyState === 'complete' && document.hasFocus()", "true"));
  l.ask("key Escape");
  EXPECT(are({"Escape+", "Escape-"}));
  // Over with one held: it goes up, and the page has its keys again.
  l.ask("key A down"), l.window.keys(false);
  EXPECT(are({"KeyA+", "KeyA-"}));
  l.ask("key A up"), l.eval("(window.heard = [], launcher.on('back', () => heard.push('back')), 1)"), l.ask("key Escape");
  EXPECT(l.becomes("heard.join()", "\"back\"") && l.keys.empty());
}

// Keys and a controller as one: the nearest thing that way, a press, back. The page may do it itself; a question gets it first.
TEST(window_input) {
  Launcher l;
  EXPECT(l.open(kExample));
  // Nine buttons in a square, no style of the page's.
  l.eval("(document.body.replaceChildren(), Array.from({length: 9}, (_, i) => { const b = document.body.appendChild(document.createElement('button')); b.id = 'b' + i; b.style = `all: revert; position: fixed; width: 100px; height: 60px; left: ${100 + i % 3 * 200}px; top: ${100 + Math.floor(i / 3) * 150}px`;"
         " b.onclick = () => heard.push('click ' + b.id); }), window.heard = [], ['back', 'more', 'extra', 'tab'].forEach(e => launcher.on(e, x => heard.push(e + (x || '')))), document.getElementById('b4').disabled = true, document.getElementById('b0').focus(), 1)");
  const auto at = [&] { return l.eval("document.activeElement.id"); };
  const auto pad = [&](const char* name, bool again = false) { l.window.input(name, again), rest(l, .08); };  // a press and the eval go different ways
  l.ask("key Right"); EXPECT(at() == "\"b1\"");
  pad("down"); EXPECT(at() == "\"b7\"");  // over the one that can't be pressed
  pad("left"); EXPECT(at() == "\"b6\"");
  pad("left", true); EXPECT(at() == "\"b6\"");  // held: it stops there
  pad("left"); EXPECT(at() == "\"b5\"");        // pressed: on along the row before
  l.ask("key Tab"); EXPECT(at() == "\"b6\"");
  pad("press"), l.ask("key Enter"), pad("back"), l.ask("key Escape"), pad("tab_left"), pad("tab_right"), pad("more"), l.ask("key F1"), pad("extra");
  EXPECT(l.becomes("heard.join()", "\"click b6,click b6,back,back,tab-1,tab1,more,more,extra\""));
  // One the page took out of the order (tabindex="-1") is passed over; where the page puts the focus there itself, it is
  // pressed and moved from as any.
  l.eval("(heard.length = 0, document.getElementById('b1').tabIndex = -1, document.getElementById('b0').focus(), 1)");
  l.ask("key Right"); EXPECT(at() == "\"b2\"");
  pad("left"); EXPECT(at() == "\"b0\"");
  l.eval("(document.getElementById('b1').focus(), 1)");
  pad("press"), pad("down");
  EXPECT(at() == "\"b7\"" && l.becomes("heard.join()", "\"click b1\""));
  l.eval("(document.getElementById('b1').tabIndex = 0, document.getElementById('b6').focus(), 1)");
  // The page does it itself.
  l.eval("(heard.length = 0, launcher.on('move', way => (heard.push(way), way === 'up')), launcher.on('press', () => (heard.push('press'), true)), 1)");
  pad("up"), l.ask("key Up"), pad("right"), pad("press"), l.ask("key Enter");
  EXPECT(l.becomes("heard.join()", "\"up,up,right,press,press\"") && at() == "\"b7\"");
  // A field's keys are its own, but Escape.
  l.eval("(heard.length = 0, document.body.appendChild(document.createElement('input')).focus(), 1)");
  l.ask("key Left"), l.ask("key Escape");
  EXPECT(l.eval("heard.join()") == "\"back\"");
  // What was touched last, said once each time it changes.
  EXPECT((l.used == std::vector<std::string>{"keys", "keys", "keys", "keys", "keys", "keys", "keys", "keys"}));
  l.press("#b0");
  EXPECT(l.until([&] { return l.used.back() == "mouse"; }));
  // A question: the controller is its own.
  l.eval("(heard.length = 0, document.getElementById('b0').focus(), 1)");
  EXPECT(shows(l, uninstall()));
  pad("press"), pad("back");  // meant for the page still
  rest(l), pad("left"), pad("left");
  EXPECT(l.becomes("document.activeElement.dataset.choice", "\"yes\""));
  pad("press");
  EXPECT(l.until([&] { return !l.answered.empty(); }) && l.answered == std::vector<std::string>{"uninstall yes"});
  EXPECT(shows(l, uninstall()));
  rest(l), pad("back");
  EXPECT(l.until([&] { return l.answered.size() == 2; }) && l.answered[1] == "uninstall no");
  l.window.test("at page");
  EXPECT(l.eval("heard.join() + document.activeElement.id") == "\"b0\"");
  l.nothing_failed();
}

// A modal dialog of the page's: arrows and presses stay in it, and in the last opened of two.
TEST(window_dialog) {
  Launcher l;
  EXPECT(l.open(kExample));
  // Two dialogs, "b" before "a" in the document. Between the two buttons of each is one that is nearer, and behind it.
  l.eval("(document.body.replaceChildren(), window.heard = [], ['b', 'a'].forEach(id => { const d = document.body.appendChild(document.createElement('dialog')); d.id = id; }),"
         " [['', 'p0', 100, 100], ['', 'p1', 500, 100], ['', 'p2', 500, 300], ['a', 'a0', 100, 300], ['a', 'a1', 900, 300], ['a', 'a2', 500, 520], ['b', 'b0', 100, 520], ['b', 'b1', 900, 520]].forEach(([to, id, x, y]) => {"
         " const b = (document.getElementById(to) || document.body).appendChild(document.createElement('button')); b.id = id; b.style = `all: revert; position: fixed; width: 100px; height: 60px; left: ${x}px; top: ${y}px`; b.onclick = () => heard.push(id); }),"
         " window.$ = id => document.getElementById(id), $('a1').commandForElement = $('b'), $('a1').command = 'show-modal', $('p0').focus(), $('a').showModal(), 1)");
  const auto after = [&](const char* name, bool again = false) { return l.window.input(name, again), rest(l, .08), l.eval("document.activeElement.id"); };
  EXPECT(l.eval("document.activeElement.id") == "\"a0\"");
  EXPECT(after("right") == "\"a1\"");  // not p2
  EXPECT(after("right", true) == "\"a1\"");
  EXPECT(after("press") == "\"b0\"");  // opens the other over it, with no script of the page's
  EXPECT(after("right") == "\"b1\"");  // not a2
  EXPECT(after("right") == "\"b0\"");  // round, in it alone
  l.eval("(document.activeElement.blur(), 1)");
  EXPECT(after("left") == "\"b1\"");
  l.ask("key Left");
  EXPECT(after("press") == "\"b0\"");
  EXPECT(l.eval("($('b').close(), document.activeElement.id + heard.join())") == "\"a1a1,b0\"");
  EXPECT(after("left") == "\"a0\"");  // not p2
  // The other way round, and a dialog that isn't modal keeps nothing.
  l.eval("($('a').close(), $('b').showModal(), $('a').showModal(), 1)");
  EXPECT(after("right") == "\"a1\"");
  l.eval("($('a').close(), $('b').close(), $('b').show(), $('p2').focus(), 1)");
  EXPECT(after("up") == "\"p1\"");
  l.nothing_failed();
}

#if defined(__APPLE__)
// Closing waits for none of Chromium's processes: here the network's and its like don't end (BT-264).
TEST(window_closes_past_a_stuck_process) {
  Launcher l;
  l.window.open(l.options(kExample)), l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true");
  std::string stuck;
  for (const Process& p : processes_of(::program()))
    if (!p.renderer && !p.graphics) kill(static_cast<pid_t>(p.pid), SIGSTOP), stuck += " " + std::to_string(p.pid);
  EXPECT(!stuck.empty());
  if (stuck.empty()) return;
  std::system(("(sleep 20; kill -9" + stuck + ") >/dev/null 2>&1 &").c_str());  // also when this program is ended before its time
  const double closing = now();
  l.window.close();
  std::printf("  closed in %.2f s\n", now() - closing);
  EXPECT(now() - closing < 2.5);
  while (!processes_of(::program()).empty() && now() < closing + 5) std::this_thread::sleep_for(std::chrono::milliseconds(50));
  EXPECT(processes_of(::program()).empty());  // none waits for the launcher to end
}

// Chromium's library makes its memory the program's as it loads: no thread may be without the system's then (BT-273).
TEST(window_opens_beside_busy_threads) {
  std::atomic<bool> done{false};
  std::vector<std::thread> busy;
  for (int i = 0; i < 6; ++i)
    busy.emplace_back([&] {
      while (!done)
        for (size_t n = 16; n < 5000; n += 48) {
          char* volatile p = static_cast<char*>(std::malloc(n));
          p[0] = 1, std::free(p);
        }
    });
  Launcher l;
  l.window.open(l.options(kExample)), l.give(), l.window.begin();
  const bool ready = l.ask("ready") == "true";
  done = true;
  for (std::thread& t : busy) t.join();
  EXPECT(ready);
}

// Chromium never asks macOS about the camera and the microphone: its shutdown would wait for the answer (BT-264).
std::atomic<int> g_asked{0};
TEST(window_asks_for_no_camera) {
  EXPECT(dlopen("/System/Library/Frameworks/AVFoundation.framework/AVFoundation", RTLD_NOW) != nullptr);
  // At its first use macOS puts the second one's methods into the first, over any set before.
  int hooked = 0;
  for (const char* name : {"AVCaptureDevice", "AVCaptureDevice_Tundra"}) {
    const Method asks = class_getClassMethod(objc_getClass(name), sel_registerName("authorizationStatusForMediaType:"));
    if (asks) method_setImplementation(asks, reinterpret_cast<IMP>(+[](id, SEL, id) -> long { return ++g_asked, 0; })), ++hooked;
  }
  EXPECT(hooked > 0);
  {
    Launcher l;
    l.window.open(l.options(kExample)), l.give(), l.window.begin();
    EXPECT(l.ask("ready") == "true");
    const double from = now();
    while (!g_asked && now() < from + 8) rest(l, .2);
    if (g_asked) std::printf("  asked %.1f s after the page was there\n", now() - from);
    l.nothing_failed();
  }
  EXPECT(g_asked == 0);
}
#endif

#if defined(_WIN32) || defined(__APPLE__)
// Google Chrome's own list (Google/RLZ, docs/launcher-window.md) is never opened. On the Mac that would make its folder; on
// Windows it would only be read, so its lock is held here and nobody else may come to have a handle to it.
TEST(window_leaves_chrome_alone) {
#if defined(_WIN32)
  const HeldLock lock("{A946A6A9-917E-4949-B9BC-6BADA8C7FD63}");
  const auto opened = [&] { return lock.wanted(); };
#else
  const fs::path list = fs::path(std::getenv("CFFIXED_USER_HOME")) / "Library/Application Support/Google", ours = fs::path(REKIT_TEST_TMP) / "data/chromium/list/RlzStore.plist";
  const auto opened = [&] { return fs::exists(list); };
#endif
  EXPECT(!opened());
  {
    Launcher l;
    l.window.open(l.options(kExample)), l.give(), l.window.begin();
    EXPECT(l.ask("ready") == "true");
    const double from = now();
    bool seen = false;
    while (!(seen = opened()) && now() < from + 12) {
      rest(l, .2);
#if defined(__APPLE__)
      if (fs::exists(ours)) break;  // what it asks for now is our own
    }
    EXPECT(fs::exists(ours));
#else
    }
#endif
    EXPECT(!seen);
    if (seen) std::printf("  opened %.1f s after the page was there\n", now() - from);
    l.nothing_failed();
  }
  EXPECT(!opened());
}
#endif

#if !defined(_WIN32)
// The launcher's handlers for a crash are still its own while the window is open: on the Mac Chromium is in its process.
TEST(window_leaves_the_crash_handlers) {
  void (*const mine)(int) = [](int) { _exit(139); };
  const int all[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
  struct sigaction was[std::size(all)], ours {};
  ours.sa_handler = mine;
  for (size_t i = 0; i < std::size(all); ++i) sigaction(all[i], &ours, &was[i]);
  {
    Launcher l;
    l.window.open(l.options(kExample)), l.give(), l.window.begin();
    EXPECT(l.ask("ready") == "true");
    for (const int sig : all) {
      struct sigaction is {};
      sigaction(sig, nullptr, &is);
      EXPECT(is.sa_handler == mine);
    }
    l.nothing_failed();
  }
  for (size_t i = 0; i < std::size(all); ++i) sigaction(all[i], &was[i], nullptr);
}
#endif

// A game runs: the page goes and gives its memory back, and is there again, with what changed, when the player looks.
// Measured against the window only being hidden, with its page kept.
TEST(window_rests) {
  const std::string screen = given_screen();
  Launcher l;
  Options o = l.options(kExample);
  o.hidden = screen.empty();
  l.window.open(o), l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true");
  const auto all = [&] {
    std::vector<Process> p = processes_of(::program());
#if defined(__APPLE__)
    p.push_back({static_cast<long>(getpid()), false, false});  // Chromium is in this one
#endif
    return p;
  };
  const auto pages = [&] { int n = 0; for (const Process& p : all()) n += p.renderer; return n; };
  struct Cost { double megabytes, processor; };
  const auto cost = [&](const char* what) {
    rest(l, 1.5);
    const Used was = used_by(all());
    rest(l, 2.5);
    const std::vector<Process> now_ = all();
    const Used is = used_by(now_);
    const Cost c{is.megabytes, (is.seconds - was.seconds) / 2.5 * 100};
    std::printf("  cost: %-24s %5.0f MB, %5.1f%% of a processor, %zu processes\n", what, c.megabytes, c.processor, now_.size());
    return c;
  };
  l.eval(kMoving);
  const Cost shown = cost("shown, moving");
  l.ask("hide true");
  const Cost hidden = cost("hidden, page kept");
  l.ask("hide false");
  const int before = pages();
  l.window.rest(true);
  EXPECT(l.sees([&] { return pages() < before; }));
  const Cost away = cost("page away, picture kept");
  EXPECT(away.megabytes < hidden.megabytes && away.processor < 3 && away.processor < shown.processor);
  if (const char* to = std::getenv("REKIT_WINDOW_PICTURES"); to && !screen.empty()) command_output("ffmpeg -loglevel error -y -f x11grab -video_size 1600x1000 -i " + screen + " -frames:v 1 " + to + "/rest.png 2>&1");
  // What changes meanwhile is there when it is back; the press that brings it back does nothing else.
  l.window.state("games", Launcher::games("Changed Game"));
  const double at = now();
  l.window.input("press");
  EXPECT(l.ask("ready") == "true");
  std::printf("  back after %.0f ms\n", (now() - at) * 1000);
  EXPECT(l.eval("document.getElementById('name').textContent") == "\"Changed Game\"");
  EXPECT(l.actions.empty() && pages() == before);
  // A question brings it back too; the page goes again once that is answered.
  l.window.rest(true);
  EXPECT(l.sees([&] { return pages() < before; }));
  EXPECT(shows(l, uninstall()));
  rest(l), l.window.input("back");
  EXPECT(l.until([&] { return l.answered.size() == 1; }));
  l.window.test("at page");
  EXPECT(l.ask("ready") == "true");  // the one under the question
  if (l.looked_at) {  // not under the player's eyes
    EXPECT(l.sees([&] { return pages() == before; }));  // the question's own is gone
    rest(l, .5);
    EXPECT(pages() == before);
    l.window.rest(true);  // the next game started
  }
  EXPECT(l.sees([&] { return pages() < before; }));
  l.window.rest(false);
  EXPECT(l.ask("ready") == "true");
  // Sent away again while it is being made; then closed while it is away: as quick as ever.
  l.window.rest(true), l.window.rest(false), l.window.test("at page"), l.window.rest(true);
  EXPECT(l.sees([&] { return pages() < before; }));
  const double closing = now();
  l.window.close();
  EXPECT(now() - closing < 2.5);
  l.nothing_failed();
}

// Chromium's graphics process fails again and again. Chromium would end the program it is in, on the Mac the launcher: it
// is stopped first, the launcher is told, and goes on.
TEST(window_without_graphics) {
  const auto stops_at = [](const std::vector<int>& counts, bool card) {
    GraphicsTries t;
    double at = 100;
    for (size_t i = 0; i < counts.size(); ++i, at += .1)
      if (t.last(counts[i], card, at)) return static_cast<int>(i);
    return -1;
  };
  EXPECT(stops_at({0, 1, 2}, false) == 2);           // as Chromium 156 counts them: without a card,
  EXPECT(stops_at({0, 1, 2, 3, 1, 2}, true) == 5);   // with one,
  EXPECT(stops_at({0, 0, 0, 0, 1, 2}, true) == 5);   // with one it can't use
  EXPECT(stops_at({0, 0, 0, 0}, true) == -1);
  GraphicsTries slow;
  for (int i = 0; i < 20; ++i) EXPECT(!slow.last(1, true, 100 + i * 3600.0));  // one failure an hour is nothing

  Launcher l;
  Options o = l.options(kExample);
  o.hidden = given_screen().empty();
  l.window.open(o), l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true");
  l.eval(kMoving);  // a page that stands still doesn't need it
  const double at = now();
  int ended = 0;
  EXPECT(l.sees([&] {
    for (const Process& p : processes_of(::program()))
      if (p.graphics) end_process(p.pid), ++ended;
    return !l.failed.empty();
  }, 20));
  std::printf("  graphics: %s: %s, after %.1f s, %d ended\n", l.failed.c_str(), l.failed_words.c_str(), now() - at, ended);
  EXPECT(l.failed == "graphics" && !l.window.is_open());
  std::atomic<bool> done{false};  // its own work goes on: an update
  std::thread t([&] { std::this_thread::sleep_for(std::chrono::seconds(2)), done = true, l.window.wake(); });
  EXPECT(l.until([&] { return done.load(); }, 5));
  t.join();
  EXPECT(!l.window.ask(state::to_json(uninstall())));

  // Should the launcher end with its window after all: said at the next start, once, before a window is tried.
  Launcher next;
  const Options again = next.options(kExample);
  std::ofstream(again.data + "/window-opening") << "";
  EXPECT(!next.window.open(again));
  next.window.tick();
  EXPECT(next.failed == "last_time" && !fs::exists(again.data + "/window-opening"));
}

// A page that hangs: its process is ended, and it is there again.
TEST(window_page_hangs) {
  Launcher l;
  EXPECT(l.open(kExample));
  l.window.test("hang");
  rest(l, .3), l.ask("key Down");
  EXPECT(l.until([&] { return l.said(l.errors, "the page hangs"); }, 25));
  EXPECT(l.ask("ready") == "true");
  EXPECT(l.eval("document.getElementById('name').textContent") == "\"First Game\"");
  EXPECT(l.failed.empty());
}

#if defined(__linux__)
// The real window, on a screen of its own (REKIT_WINDOW_TEST_SCREEN, an Xvfb's): never on anybody's. Its title, its name to
// the desktop, a player's mouse, and a close button that asks the launcher.
TEST(window_shown) {
  const char* screen = std::getenv("REKIT_WINDOW_TEST_SCREEN");
  if (!screen || !*screen) return static_cast<void>(std::printf("  not run: no screen for it\n"));
  set_env("DISPLAY", screen), set_env("XDG_SESSION_TYPE", "x11"), set_env("WAYLAND_DISPLAY", "");
  Launcher l;
  Options o = l.options(kExample);
  o.hidden = false;
  o.icon = REKIT_SOURCE_DIR "/tests/window/pages/limits/cover.png", o.drop_words = "DROP IT HERE";
  l.window.open(o), l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true");
  EXPECT(!fs::exists(o.data + "/window-opening"));
  const auto x = [](const std::string& what) { return command_output("xdotool " + what); };
  std::string id;
  EXPECT(l.until([&] { return id = x("search --onlyvisible --name '^EXAMPLE$'"), !id.empty() || (l.window.wait(50), false); }));
  id.erase(id.find_last_not_of("\n") + 1);
  EXPECT(x_class(std::strtoul(id.c_str(), nullptr, 10)) == "re-setup-kit.window-test");
  EXPECT(std::to_string(l.window.handle()) == id);  // for a file window to be over
  const std::string at = l.eval("(() => { const r = document.getElementById('next').getBoundingClientRect(); return Math.round(r.x + r.width / 2) + ' ' + Math.round(r.y + r.height / 2); })()");
  x("mousemove --window " + id + " " + at.substr(1, at.size() - 2) + " click 1");
  EXPECT(l.until([&] { return !l.actions.empty(); }) && l.actions[0].name == "play");
  // A question over it, in the real window: as large as it is, and it has the mouse and the keys.
  const unsigned long window = std::strtoul(id.c_str(), nullptr, 10);
  x("windowfocus --sync " + id);  // there is no window manager to do it
  EXPECT(l.becomes("[document.hasFocus(), document.activeElement.id].join()", "\"true,next\""));
  l.eval("(document.documentElement.style.background = document.body.style.background = '#f0a020', 1)");
  EXPECT(l.until([&] { return x_color(window, 6, 6) == 0xf0a020; }));
  std::atomic<bool> up{false};
  std::set<unsigned> seen;
  std::thread eyes([&] { while (!up) seen.insert(x_color(window, 6, 6)), std::this_thread::sleep_for(std::chrono::milliseconds(4)); });
  EXPECT(shows(l, uninstall()));
  rest(l), up = true, eyes.join();
  // The page is dimmed behind it, not hidden (a view over another has no see-through in a window), and never away on the way there.
  const auto dimmed = [&](int at, int less) { const unsigned c = x_color(window, 6, 6); return static_cast<int>(c >> at & 255) > less; };
  EXPECT(seen.size() > 1 && x_color(window, 6, 6) != 0xf0a020 && dimmed(16, 40) && !dimmed(16, 200));
  for (const unsigned c : seen) EXPECT((c >> 16) > 40 || (std::printf("  it was #%06x\n", c), false));
  EXPECT(l.eval("document.hasFocus() && innerWidth === 1280") == "true");
  l.window.test("at page");
  EXPECT(l.eval("document.visibilityState") == "\"visible\"");  // it shows through: Chromium stops drawing what it takes for covered
  l.window.test("at over");
  l.window.test("at page"), l.eval("(document.documentElement.style.background = document.body.style.background = '#20a0f0', 1)"), l.window.test("at over");
  x("windowsize --sync " + id + " 900 600");
  EXPECT(l.becomes("innerWidth + ' ' + innerHeight", "\"900 599\""));
  EXPECT(l.until([&] { return dimmed(0, 40) && !dimmed(16, 40); }));  // the page as it is at the new size
  rest(l), x("key Escape");
  EXPECT(l.until([&] { return l.answered.size() == 1; }) && l.answered[0] == "uninstall no");
  l.window.test("at page");
  EXPECT(l.becomes("[document.hasFocus(), document.activeElement.id].join()", "\"true,next\""));
  // Another one, as often as it takes: the page's picture leaves nothing behind in it.
  for (int i = 0; i < 3; ++i) {
    EXPECT(shows(l, uninstall()));
    rest(l), x("key Escape");
    EXPECT(l.until([&] { return l.answered.size() == static_cast<size_t>(i) + 2; }));
    l.window.test("at page");
    EXPECT(l.becomes("document.hasFocus()", "true"));
  }
  // A file from another program, taken away again and let go.
  const std::string file = fs::canonical(REKIT_SOURCE_DIR "/README.md").string();
  for (const bool let_go : {false, true}) {
    std::atomic<bool> over{false}, accepted{false};
    std::thread other([&] { accepted = x_drag(window, file, 400, 300, let_go), over = true; });
    EXPECT(l.until([&] { l.window.wait(50); return over.load(); }));
    other.join();
    EXPECT(accepted);
    EXPECT((l.dropped == (let_go ? std::vector<std::string>{file} : std::vector<std::string>{})));
    EXPECT(l.becomes("document.hasFocus()", "true"));
  }
  EXPECT(l.eval("location.href") == "\"launcher://ui/index.html\"");
  x_close(window);
  EXPECT(l.until([&] { return l.closes == 1; }));
  EXPECT(l.eval("1 + 1") == "2");  // it is still there: the launcher decides
  const double closing = now();
  l.window.close();
  EXPECT(now() - closing < 2);  // by itself: nothing of the questions is left to wait for
  EXPECT(x("search --onlyvisible --name '^EXAMPLE$'").empty());
  l.nothing_failed();
}
#endif

// ---- <launcher> --check-pages (window/check.h) ----
namespace {
struct Said {
  int code = -1;
  std::vector<std::string> lines;
  bool has(const std::string& what) const { return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(what) != std::string::npos; }); }
  int wrong() const { return static_cast<int>(std::count_if(lines.begin(), lines.end(), [](const std::string& l) { return l.rfind("wrong: ", 0) == 0; })); }
};
Said check_of(const std::string& zip, const std::string& own = kExample) {
  Options o;
  o.program = program(), o.pages = {{std::string(REKIT_SOURCE_DIR) + "/" + own, {}}}, o.data = std::string(REKIT_TEST_TMP) + "/never", o.title = "EXAMPLE", o.app_id = "re-setup-kit.window-test";
  Said s;
  s.code = check_pages({zip}, o, [&](const std::string& l) { s.lines.push_back(l), std::printf("    %s\n", l.substr(0, 200).c_str()); });
  return s;
}
}  // namespace

#if defined(_WIN32)
// The real window, where nobody can see it: only without a screen, as a remote command is.
TEST(window_taskbar_pins_the_launcher) {
  if (windows_are_seen()) return static_cast<void>(std::printf("  not run: somebody would see it\n"));
  Launcher l;
  Options o = l.options(kExample);
  o.hidden = false, o.launcher = "C:\\Rebuilds \xc3\xa9\\example launcher.exe";
  l.window.open(o), l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true");
  const Pin p = pin_of(l.window.handle());
  EXPECT(p.command == "\"" + o.launcher + "\"" && p.name == "EXAMPLE" && p.icon == o.launcher + ",0" && p.id == "re-setup-kit.window-test");
  std::printf("  %s | %s | %s | %s\n", p.command.c_str(), p.name.c_str(), p.icon.c_str(), p.id.c_str());
  l.nothing_failed();
}
#endif

TEST(window_check_of_good_pages) {
  Files files = files_in(fs::path(REKIT_SOURCE_DIR) / kExample);
  // It asks as soon as it is there, and shows what it gets, or that it was refused.
  files["more.js"] = "launcher.ask('store_set', {key: 'seen', value: 1}).then(() => launcher.ask('notes_get', {game: launcher.state.games[0].key}))"
                     ".then(a => { document.title = a.ok ? a.notes[0].lines[0].text : a.error.words; });";
  files["index.html"].insert(files["index.html"].find("</head>"), "<script src='more.js' defer></script>");
  const Said s = check_of(package("good", files).at);
  EXPECT(s.code == 0 && s.wrong() == 0 && s.lines.back() == "good");
  EXPECT(s.has("pages 14 of example, for launcher 3.0.0, interface 1") && s.has("came up, every action done") && s.has("came up, every action refused"));
  EXPECT(s.has("questions: 36 shown, 12 kinds at 3 sizes") && s.has("asked for: notes_get, store_set"));
  EXPECT(!fs::exists(std::string(REKIT_TEST_TMP) + "/never"));
}

TEST(window_check_of_a_question_with_a_picture_behind_its_words) {
  Files files = files_in(fs::path(REKIT_SOURCE_DIR) / kExample);
  files["dark.svg"] = "<svg xmlns='http://www.w3.org/2000/svg' width='8' height='8'><rect width='8' height='8' fill='#181818'/></svg>";
  files["questions.css"] = ".ask { background: url(dark.svg); } .ask-line { color: #101010; }";
  const Said s = check_of(package("picture", files).at);
  EXPECT(s.code == 1 && s.lines.back() == "not good" && s.has("came up, every action refused"));
  EXPECT(s.has("wrong: the question quit at 640x480: \"Harbor Kings: The Long Winter is being i\" can't be seen in what is drawn"));
  EXPECT(s.wrong() == 12 && s.has("questions: 12 shown"));  // every kind has a line; each is said once
}

TEST(window_check_finds_what_is_wrong_with_pages) {
  const std::string head = "<!doctype html><title>x</title>", button = "<button>PLAY</button>";
  const auto page = [&](const char* name, const std::string& js, const std::string& css = "") {
    Files f{{"index.html", head + button + "<script src='a.js'></script>"}, {"a.js", js}};
    if (!css.empty()) f["questions.css"] = css;
    return check_of(package(name, f).at);
  };
  const Said refused_ = page("refused", "launcher.ask('notes_get', {game: 'one'}).then(a => { document.title = a.notes[0].version; });");  // looks at no `ok`
  EXPECT(refused_.code == 1 && refused_.has("came up, every action done") && !refused_.has("came up, every action refused"));
  EXPECT(refused_.has("wrong: with every action refused: a script's error at a.js:1: Cannot read properties of undefined (reading '0')"));
#if !defined(__APPLE__)  // there it is one window a process
  const Said lacks = page("lacks", "launcher.ask('fly', {});");
  EXPECT(lacks.code == 1 && lacks.has("wrong: the page asked for fly: there is no action fly"));
  const Said broken = page("broken", "missing.there();");
  EXPECT(broken.code == 1 && broken.has("wrong: a script's error at a.js:1: ") && !broken.has("came up"));
  const Said hides = page("hides", ";", ".ask-choice[data-danger] { opacity: .1; }");
  EXPECT(hides.code == 1 && hides.has("wrong: the question uninstall at 640x480: the launcher's stylesheet for questions isn't used: ") && !hides.has("the question where"));
#endif
  const std::string none = std::string(REKIT_TEST_TMP) + "/none.zip";
  EXPECT(check_of(none).code == 2);
  std::ofstream(none, std::ios::binary) << "PK";
  EXPECT(check_of(none).code == 1);
  std::vector<std::string> names;
  EXPECT(check_pages({"--names"}, {}, [&](const std::string& l) { names.push_back(l); }) == 0 && std::count(names.begin(), names.end(), "play") == 1 && names.size() > 30);
}

TEST(window_words_seen) {
  const auto drawn = [](int back, int alpha, const std::function<int(int x, int y)>& word) {  // 60 x 10, a word's points or -1
    Drawn d{std::vector<unsigned char>(60 * 10 * 4), 60, 10};
    for (int y = 0; y < 10; ++y)
      for (int x = 0; x < 60; ++x) {
        const int v = word(x, y), at = (y * 60 + x) * 4;
        for (int i = 0; i < 3; ++i) d.bgra[static_cast<size_t>(at + i)] = static_cast<unsigned char>(v >= 0 ? v : back * alpha / 255);
        d.bgra[static_cast<size_t>(at + 3)] = static_cast<unsigned char>(v >= 0 ? 255 : alpha);
      }
    return d;
  };
  const auto none = [](int, int) { return -1; };
  const auto stripes = [](int v) { return [v](int x, int) { return x % 5 == 0 ? v : -1; }; };
  EXPECT(words_seen(drawn(20, 255, stripes(230)), drawn(20, 255, none), 0, 0, 60, 10));
  EXPECT(!words_seen(drawn(20, 255, stripes(30)), drawn(20, 255, none), 0, 0, 60, 10));  // nearly the same color
  EXPECT(!words_seen(drawn(20, 255, none), drawn(20, 255, none), 0, 0, 60, 10));         // a font with no letters
  EXPECT(!words_seen(drawn(20, 255, [](int x, int) { return x < 30 && x % 5 == 0 ? 230 : -1; }), drawn(20, 255, none), 0, 0, 60, 10));  // half of it
  EXPECT(!words_seen(drawn(0, 0, stripes(250)), drawn(0, 0, none), 0, 0, 60, 10));  // nothing behind it: a white page hides it
  EXPECT(!words_seen(drawn(0, 0, stripes(250)), {}, 0, 0, 60, 10) && !words_seen(drawn(20, 255, stripes(230)), drawn(20, 255, none), 70, 0, 90, 10));
}
