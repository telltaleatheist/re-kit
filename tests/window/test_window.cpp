// The web-page window, opened hidden against made-up data (tests/window/main.cpp).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "frontend/sdl/launcher_state.h"
#include "window/lines.h"
#include "window/window.h"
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
  std::string failed, failed_words;
  std::function<void(const Action&)> on_action;
  std::string program = ::program();
  int closes = 0;  // its close button, pressed
  int turns = 0;  // of the loop
  bool ready = false;

  Launcher() : window(Handlers{
        [this](const Action& a) { actions.push_back(a), on_action ? on_action(a) : window.answer(a.id, ok()); },
        [this](const std::string& w) { errors.push_back(w); }, {}, {}, [this] { ++closes; },
        [this](const std::string& code, const std::string& words) { failed = code, failed_words = words; },
        [this](const std::string& l) { log.push_back(l), l.find(": again") == std::string::npos && std::printf("    %s\n", l.substr(0, 300).c_str()); },
        [this](const std::string& r) { answers.push_back(r); }}) {}

  Options options(const std::string& pages) {
    Options o;
    o.program = program, o.pages = std::string(REKIT_SOURCE_DIR) + "/" + pages, o.data = std::string(REKIT_TEST_TMP) + "/data";
    o.title = "EXAMPLE", o.app_id = "re-setup-kit.window-test", o.hidden = true;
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
    window.state("launcher", R"({"name":"Example launcher","title":"EXAMPLE","version":"1.0.0","system":"windows","online":true,"checking":false,"update":null,"data_folders":[],"front":true,"full_screen":false,"quiet":false})");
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
  l.on_action = [&](const Action& a) {
    l.window.state("games", Launcher::games("Changed Game"));
    l.window.state("messages", R"([{"id":1,"kind":"good","code":"x","values":{},"words":"Said."}])");
    l.window.answer(a.id, ok("j1"));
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
  std::string old;
  l.on_action = [&](const Action& a) { old = a.id; };
  l.eval("(launcher.ask('check_updates'), 1)");
  EXPECT(l.until([&] { return !old.empty(); }));
  l.eval("(window.old = true, setTimeout(() => location.reload(), 0), 1)");
  EXPECT(l.until([&] { return l.eval("window.old === undefined && document.readyState === 'complete' && launcher.state.jobs.length") == "1"; }));
  l.window.answer(old, ok());
  EXPECT(l.until([&] { return l.said(l.log, "an answer to a page that is gone"); }));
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
  l.on_action = [](const Action&) {};  // no answer yet
  EXPECT(l.eval("(async () => { const all = Array.from({length: 1000}, () => launcher.ask('check_updates')); const first = await Promise.any(all); window.rest = all; return first.error.code; })()") == "\"too_many\"");
  EXPECT(l.actions.size() == 64);
  EXPECT(l.errors.size() == 1);
  for (const Action& a : l.actions) l.window.answer(a.id, ok());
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
TEST(window_pages_stay_inside) {
  Listener outside(18182);
  EXPECT(outside.ok());
  Launcher l;
  l.window.open(l.options("tests/window/pages/limits"));
  l.give();
  l.window.picture("mw3/cover", std::string(REKIT_SOURCE_DIR) + "/tests/window/pages/limits/cover.png");
  l.window.begin();
  EXPECT(l.ask("ready") == "true");
  EXPECT(l.until([&] { return l.eval("window.done === true") == "true"; }, 40));
  const std::string got = l.eval("Object.entries(tried).filter(([k, v]) => !v.startsWith('refused')).map(([k, v]) => k + ' ' + v).join('; ')");
  if (got != "\"\"") std::printf("  got out: %s\n", got.c_str());
  EXPECT(got == "\"\"");
  EXPECT(l.eval("Object.keys(tried).length") == "34");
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
  EXPECT(why([](Options* o) { o->pages += "/none"; }) == "pages");
#else
  const std::string pages = std::string(REKIT_TEST_TMP) + "/pages";
  fs::create_directories(pages);
  const auto page = [&](const std::string& json) { return std::ofstream(pages + "/page.json") << json, [pages](Options* o) { o->pages = pages; }; };
  EXPECT(why([](Options* o) { o->pages += "/none"; }) == "pages");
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
#if defined(__linux__)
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
  o.icon = REKIT_SOURCE_DIR "/tests/window/pages/limits/cover.png";
  l.window.open(o), l.give(), l.window.begin();
  EXPECT(l.ask("ready") == "true");
  const auto x = [](const std::string& what) { return command_output("xdotool " + what); };
  std::string id;
  EXPECT(l.until([&] { return id = x("search --onlyvisible --name '^EXAMPLE$'"), !id.empty() || (l.window.wait(50), false); }));
  id.erase(id.find_last_not_of("\n") + 1);
  EXPECT(x_class(std::strtoul(id.c_str(), nullptr, 10)) == "re-setup-kit.window-test");
  const std::string at = l.eval("(() => { const r = document.getElementById('next').getBoundingClientRect(); return Math.round(r.x + r.width / 2) + ' ' + Math.round(r.y + r.height / 2); })()");
  x("mousemove --window " + id + " " + at.substr(1, at.size() - 2) + " click 1");
  EXPECT(l.until([&] { return !l.actions.empty(); }) && l.actions[0].name == "play");
  x_close(std::strtoul(id.c_str(), nullptr, 10));
  EXPECT(l.until([&] { return l.closes == 1; }));
  EXPECT(l.eval("1 + 1") == "2");  // it is still there: the launcher decides
  l.window.close();
  EXPECT(x("search --onlyvisible --name '^EXAMPLE$'").empty());
  l.nothing_failed();
}
#endif
