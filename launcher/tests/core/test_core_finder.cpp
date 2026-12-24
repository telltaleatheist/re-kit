// The search for the player's own copy of a game's files, called by name with a stand-in for the game's setup
// (docs/plan-launcher-core.md, step 10): what is asked, told and refused in which order; a search given up ends its
// program and its thread and says nothing in the next. What an install leaves on the disk is the hub's to test.
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/finder.h"

using namespace sdlfe::core;
using rekit::SetupMessage;
namespace own = sdlfe::own;

namespace {
using Said = std::vector<std::string>;
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
std::string line(const std::vector<std::string>& v) {
  std::string out;
  for (const std::string& w : v) out += (out.empty() ? "" : " ") + w;
  return out;
}

// Game 0 keeps its files as the first games do, 1 and 2 do not.
struct World {
  Said heard;
  std::vector<std::string> asked;  // of the programs, on their threads
  std::mutex m;
  std::atomic<int> running{0}, ended{0}, stop_seconds{-1};
  std::map<std::string, SetupMessage> answers;  // by verb
  std::vector<SetupMessage> copies;
  std::string hangs;                   // the verb that doesn't answer until it is told to stop
  std::atomic<bool> held{true}, deaf{false};  // until let go; not even when told to stop
  void hang(const std::string& verb) { hangs = verb, held = true; }
  bool room = true, answers_at_all = true;
  std::string claim_error;
  Here here;
  FinderGame g[3];
  Jobs jobs{&games, [](int) {}, [](const Job&, const own::Result&) {}};
  Games games{[](const Question&, const std::atomic<bool>&) { return Answer(); }};
  Finder finder{&jobs, work(), events()};

  World() {
    const char* keys[3] = {"first", "one", "two"};
    for (int i = 0; i < 3; ++i) g[i].key = keys[i], g[i].name = std::string("Game ") + keys[i], g[i].title = "GAME", g[i].bin = keys[i], g[i].describe_seconds = 10;
    g[0].older = g[0].serves = g[0].extras = true, g[0].args = {"--write-dir", "wd"}, g[0].words.find_words = "Its words";
    SetupMessage ok;
    ok.done = ok.ok = true;
    for (const char* v : {"--describe", "--search", "--look", "--install", "--add", "--first-run", "--copies"}) answers[v] = ok;
    answers["--describe"].find_words = "Show us your disc.";
    answers["--search"].path = "found", answers["--look"].words = "A copy.", answers["--install"].where = "in", answers["--install"].summary = "Copied.";
    answers["--add"].summary = "Added.", answers["--first-run"].summary = "Converted.";
  }
  SetupWork work() {
    SetupWork w;
    w.setup = [this](const std::string& bin, const SetupWork::Args& args, int, const std::function<bool(const SetupMessage&)>& progress, SetupMessage* out,
                     const std::function<void(const SetupMessage&)>& each, int stop) {
      {
        std::lock_guard<std::mutex> l(m);
        asked.push_back(bin + ": " + line(args));
      }
      const bool hang = hangs == args[0];
      SetupMessage said = answers[args[0]];
      bool go = true;
      stop_seconds = stop, ++running;  // from here on the test may change what the next is told
      do go = progress(SetupMessage()), nap(1);
      while ((go && hang && held) || deaf);
      if (args[0] == "--copies" && each)
        for (const SetupMessage& c : copies) each(c);
      if (go) *out = said;
      else out->cancelled = true, out->summary = "Stopped.";
      --running, ++ended;
      return go && answers_at_all;
    };
    w.claim = [this](const std::string& f, upgrades::update::Game, std::string* e) { return heard.push_back("claim " + f), *e = claim_error, claim_error.empty(); };
    w.expect = [this](const std::string& f) { heard.push_back("expect " + f); };
    w.keep = [this](const std::string& f) { kept = "keep " + f; };
    w.undo = [this](const std::string& f) { kept = "undo " + f; };
    return w;
  }
  std::string kept;  // on the job's thread; read once it is over
  FinderEvents events() {
    FinderEvents on;
    const auto say = [this](const std::string& what, int i) { heard.push_back(what + " " + std::to_string(i)); };
    on.about = [this](int i) { return g[i]; };
    on.here = [this](int) { return here; };
    on.make_room = [this] { return room; };
    on.opened = [say](int i, bool play) { say(play ? "opened to play" : "opened", i); };
    on.not_opened = [say](int i, const Refused& r) { say("not opened (" + r.code + ": " + r.words + ")", i); };
    on.work_begins = [this] { heard.push_back("work"); };
    on.listed = [say](int i) { say("listed", i); };
    on.nothing_found = [say](int i) { say("nothing found", i); };
    on.refused = [say](int i, const Refused& r) { say("refused (" + r.code + ": " + r.words + ")", i); };
    on.offered = [say](int i, const std::string& p, const std::string& w) { say("offered " + p + " (" + w + ")", i); };
    on.in_place = [say](int i, const SetupMessage& s, const std::string&, bool play) { say("in place at " + s.where + (play ? ", to play" : ""), i); };
    on.installed = [say](int i, const Job::Ended& e, bool play) { say((e.r.ok ? "installed" : "not installed") + std::string(play ? ", to play" : "") + (e.closing ? ", closing" : ""), i); };
    on.added = [say](int i, const Job::Ended& e, const std::vector<std::string>& lacked) { say("added (" + e.r.summary + ") to what lacked " + line(lacked), i); };
    return on;
  }
  void run() {  // until nothing is asked or at work
    for (int k = 0; k < 3000 && (finder.searching() || jobs.now() || k < 3); ++k) finder.frame(), jobs.finish(), nap(1);
  }
  bool until(const std::function<bool()>& f) {
    for (int k = 0; k < 3000 && !f(); ++k) finder.frame(), jobs.finish(), nap(1);
    return f();
  }
  Said take() { return std::exchange(heard, {}); }
  bool opened(int i, bool play = false) {
    if (finder.open(i, play)) return false;
    finder.wait();
    return finder.game() == i;
  }
};
std::string code(const std::optional<Refused>& r) { return r ? r->code : ""; }
}  // namespace

// A game asked for its words, searched for, offered and copied in, each told in its turn.
TEST(launcher_core_finder_finds_and_installs) {
  World w;
  EXPECT(!w.finder.open(1, true) && w.finder.game() == -1);  // asked on a thread: not open yet
  w.finder.wait();
  EXPECT(w.finder.game() == 1 && w.finder.words().find_words == "Show us your disc." && !w.finder.searched());
  EXPECT(!w.finder.search() && w.finder.searching());
  w.run();
  EXPECT(w.finder.searched() && w.finder.offered() && w.finder.offered()->where == "found");
  w.finder.set_folder("folder");
  EXPECT(!w.finder.install());
  w.run();
  EXPECT((w.take() == Said{"opened to play 1", "work", "offered found (A copy.) 1", "expect folder", "work", "installed, to play 1"}));
  EXPECT((w.asked == Said{"one: --describe", "one: --search", "one: --look found", "one: --install found --folder folder"}));
  EXPECT(w.kept == "keep folder" && w.running == 0);
  // A pick, looked at alone; its own folder's copy is in use where it is.
  w.answers["--look"].in_place = true, w.answers["--look"].where = "there";
  EXPECT(!w.finder.pick("disc.iso"));
  w.run();
  EXPECT((w.take() == Said{"work", "in place at there, to play 1"}) && w.asked.back() == "one: --look disc.iso");
}

// An older game: what the launcher knows of its files comes first; its copies listed, one used, the disc, the movies.
TEST(launcher_core_finder_older_games) {
  World w;
  w.g[0].lacks = {"music"};
  EXPECT(!w.finder.open(0, false) && w.finder.game() == 0 && w.finder.words().find_words == "Its words" && w.asked.empty());
  SetupMessage a, b;
  a.copy = "a", a.copy_in_use = true, b.copy = "b", b.copy_data = "1.2", b.copy_missing = {"music"};
  w.copies = {a, b}, w.here.what = Here::kList;
  EXPECT(!w.finder.search());
  w.run();
  EXPECT(w.finder.copies().size() == 2 && w.finder.copies()[0].version == "unknown" && w.finder.copies()[1].missing == Said{"music"} && w.finder.searched());
  EXPECT(!w.finder.use(0) && !w.jobs.now());  // in use already
  EXPECT(code(w.finder.use(2)) == "bad_input");
  EXPECT(!w.finder.use(1));
  w.run();
  EXPECT(!w.finder.install());  // no folder picked: nothing claimed
  w.run();
  EXPECT(!w.finder.add("disc") );
  w.run();
  std::string then;
  EXPECT(!w.finder.convert(0, [&](const Job::Ended& e) { then = e.r.summary; }));
  w.run();
  EXPECT((w.take() == Said{"opened 0", "listed 0", "work", "offered b (A copy.) 0", "work", "installed 0", "work", "added (Added.) to what lacked music 0", "work"}));
  EXPECT(then == "Converted.");
  EXPECT((w.asked == Said{"first: --copies --write-dir wd", "first: --look b --write-dir wd", "first: --install b --write-dir wd", "first: --add disc --write-dir wd",
                          "first: --first-run movies --write-dir wd"}));
  // Known already: nothing asked. A place to look at: looked at. Neither: its own search, then what that finds.
  w.asked.clear(), w.here.what = Here::kDone;
  EXPECT(!w.finder.search() && !w.jobs.now() && w.asked.empty() && w.take().empty());
  w.here = {Here::kLook, "there"};
  EXPECT(!w.finder.search());
  w.run();
  w.here = {};
  EXPECT(!w.finder.search());
  w.run();
  EXPECT((w.take() == Said{"work", "offered there (A copy.) 0", "work", "offered found (A copy.) 0"}));
  EXPECT((w.asked == Said{"first: --look there --write-dir wd", "first: --search --write-dir wd", "first: --look found --write-dir wd"}));
}

// Every refusal has its name, and nothing is asked or begun for one.
TEST(launcher_core_finder_refuses_with_a_name) {
  World w;
  EXPECT(code(w.finder.search()) == "bad_input" && code(w.finder.pick("x")) == "bad_input" && code(w.finder.install()) == "bad_input" && code(w.finder.add("x")) == "bad_input");
  EXPECT(code(w.finder.open(-1, false)) == "bad_input" && w.asked.empty());
  w.g[0].serves = w.g[0].extras = false;
  EXPECT(code(w.finder.open(0, false)) == "too_old");
  w.finder.set_game(0);
  EXPECT(code(w.finder.pick("x")) == "too_old" && code(w.finder.add("x")) == "too_old" && code(w.finder.convert(0, nullptr)) == "too_old" && w.asked.empty());
  EXPECT(w.opened(1) && (w.take() == Said{"opened 1"}));
  w.room = false;
  EXPECT(code(w.finder.search()) == "busy" && !w.jobs.now());
  w.room = true;
  // The pick is no good: kept to show, until the next. One the player stopped is no fault of the pick.
  w.answers["--look"].ok = false, w.answers["--look"].summary = "No game in it.";
  EXPECT(!w.finder.pick("x"));
  w.run();
  EXPECT(code(w.finder.refused()) == "failed" && w.finder.refused()->words == "No game in it." && !w.finder.offered());
  w.hang("--look");
  EXPECT(!w.finder.pick("y") && !w.finder.refused() && w.until([&] { return w.running == 1; }));
  w.jobs.now()->stop();
  w.run();
  EXPECT(!w.finder.refused() && (w.take() == Said{"work", "refused (failed: No game in it.) 1", "work", "refused (canceled: Stopped.) 1"}));
  // Nothing on this computer.
  w.hangs.clear(), w.answers["--search"].path.clear();
  EXPECT(!w.finder.search());
  w.run();
  EXPECT((w.take() == Said{"work", "nothing found 1"}) && w.finder.searched());
  // A folder that can't be the game's.
  w.g[0].serves = true, w.answers["--look"] = SetupMessage(), w.answers["--look"].ok = true;
  w.finder.set_game(0);
  EXPECT(!w.finder.pick("x"));
  w.run(), w.asked.clear();
  w.finder.set_folder("theirs"), w.claim_error = "it holds other files";
  const auto no = w.finder.install();
  EXPECT(code(no) == "no_write" && no->words == "Nothing was copied: it holds other files." && w.asked.empty() && !w.jobs.now());
}

// No answer to --describe, or one that says no: told once, no search open.
TEST(launcher_core_finder_says_when_a_game_gives_no_words) {
  World w;
  w.answers_at_all = false;
  EXPECT(!w.opened(1) && (w.take() == Said{"not opened (no_answer: Game one: its setup did not answer.) 1"}));
  w.answers_at_all = true, w.answers["--describe"].ok = false, w.answers["--describe"].summary = "It is broken.";
  EXPECT(!w.opened(1) && (w.take() == Said{"not opened (failed: Game one: It is broken.) 1"}));
}

// The page left, another game asked, the launcher closed: a search given up is told to stop, isn't waited for, and its
// late answer is nowhere.
TEST(launcher_core_finder_gives_a_search_up) {
  World w;
  const auto quick = [](const std::function<void()>& f) {
    const auto t = std::chrono::steady_clock::now();
    f();
    return std::chrono::steady_clock::now() - t < std::chrono::milliseconds(200);
  };
  // While it is asked for its words, by another game; it takes a while to end.
  w.hang("--describe"), w.deaf = true;
  EXPECT(!w.finder.open(1, true) && w.until([&] { return w.running == 1; }) && w.stop_seconds == Finder::kAskStopSeconds);
  EXPECT(quick([&] { w.finder.open(2, false); }) && w.until([&] { return w.running == 2; }));
  w.hangs.clear(), w.held = false, w.deaf = false;
  EXPECT(w.until([&] { return w.finder.game() == 2; }) && w.until([&] { return w.ended == 2; }) && (w.take() == Said{"opened 2"}));
  // In a look, by leaving; the next game's look begins while the old one still ends.
  w.hang("--look"), w.deaf = true;
  EXPECT(!w.finder.pick("old") && w.until([&] { return w.running == 1; }));
  EXPECT(quick([&] { w.finder.close(); }) && w.finder.game() == -1 && !w.finder.searching() && !w.jobs.now() && w.jobs.given_up(2).size() == 1);
  w.finder.set_game(0);
  EXPECT(quick([&] { w.finder.pick("new"); }) && w.until([&] { return w.running == 2; }));
  w.hangs.clear(), w.held = false, w.deaf = false;
  EXPECT(w.until([&] { return !w.jobs.now(); }) && w.until([&] { return w.ended == 4; }) && w.jobs.given_up(-1).empty());
  EXPECT((w.take() == Said{"work", "work", "offered new (A copy.) 0"}) && w.finder.offered()->where == "new");
  // Just as its look has answered.
  EXPECT(!w.finder.pick("late"));
  for (int k = 0; k < 3000 && !w.jobs.now()->done; ++k) nap(1);
  w.finder.close(), w.finder.set_game(0), w.run();
  EXPECT((w.take() == Said{"work"}) && !w.finder.offered());
  // A look that ends for nothing but being told to.
  w.hang("--look");
  EXPECT(!w.finder.pick("told") && w.until([&] { return w.running == 1; }));
  w.finder.close();
  EXPECT(w.until([&] { return w.running == 0; }) && (w.take() == Said{"work"}));
  w.finder.set_game(0);
  // In an older game's search, by leaving.
  w.hang("--search");
  EXPECT(!w.finder.search() && w.until([&] { return w.running == 1; }));
  w.finder.close(), w.run();
  EXPECT(w.until([&] { return w.running == 0; }) && w.take().empty() && !w.jobs.now());
  // By the launcher closing: ended when that returns.
  w.finder.set_game(0);
  EXPECT(!w.finder.search() && w.until([&] { return w.running == 1; }));
  w.finder.leave(), w.jobs.leave(), w.finder.end(), w.jobs.close();
  EXPECT(w.running == 0 && w.take().empty());
}

// Work that changes a game's files closes its search, and waits on its own thread for what was given up.
TEST(launcher_core_finder_ends_before_files_change) {
  World w;
  EXPECT(!w.finder.ends_first(1) && w.opened(1));
  w.hang("--look"), w.deaf = true;
  EXPECT(!w.finder.pick("x") && w.until([&] { return w.running == 1; }));
  EXPECT(!w.finder.ends_first(2) && w.finder.game() == 1);  // another's
  const auto first = w.finder.ends_first(1);
  EXPECT(first && w.finder.game() == -1);
  if (!first) return;
  EXPECT(!first([](const own::Progress&) { return false; }) && w.running == 1);  // canceled: it doesn't wait
  std::atomic<bool> over{false};
  std::thread work([&] { over = first([](const own::Progress&) { return true; }) && w.running == 0; });
  nap(30);
  EXPECT(!over);
  w.deaf = false;
  work.join();
  EXPECT(over);
}

// A game's background update is being put in place: nothing runs its program until that is over, and what was asked then
// goes on (open, search and list are refused). One still downloading is in nobody's way, and doesn't go in while the search is at the game.
TEST(launcher_core_finder_waits_for_an_update_being_put_in) {
  for (const char* verb : {"--describe", "--copies", "--search", "--look", "--install", "--add", "--first-run", "canceled"}) {
    World w;
    const std::string v = verb;
    const int game = v == "--copies" || v == "--search" || v == "--add" || v == "--first-run" ? 0 : 1;
    if (v != "--describe") {
      game ? void(w.opened(1)) : w.finder.set_game(0);
      if (v == "--install") {
        EXPECT(!w.finder.pick("x"));
        w.run();
      }
    }
    std::atomic<bool> putting{false}, over{false}, let{false};
    Job& bg = w.jobs.begin(Job::kGameInstall, game, Job::kBackground);
    Job* b = &bg;
    bg.start("Update", [&, b](const own::ProgressFn&) {
      own::Result r;
      if (b->wait_to_put([] { return Job::kClosed; }, [] {}) != Job::kGo) return r;
      putting = true;
      while (!let) nap(1);
      over = true;
      return r.ok = true, r;
    });
    const auto give = [&] { w.jobs.give([](int) { return false; }, [&](int i) { return w.finder.at_work(i); }); };
    for (int k = 0; k < 3000 && !putting; ++k) give(), nap(1);
    EXPECT(putting);
    w.asked.clear();
    const auto no = v == "--describe" ? w.finder.open(1, false) : v == "--copies" ? w.finder.list() : v == "--search" ? w.finder.search() : v == "--install" ? w.finder.install() : v == "--add" ? w.finder.add("disc")
                    : v == "--first-run" ? w.finder.convert(0, nullptr) : w.finder.pick("x");
    const bool waits = !(v == "--describe" || v == "--copies" || v == "--search");
    EXPECT(waits ? !no : no && no->code == "busy");
    nap(30), w.finder.frame(), w.jobs.finish();
    {
      std::lock_guard<std::mutex> l(w.m);
      EXPECT(w.asked.empty() && !over);
    }
    if (v == "canceled") {
      w.heard.clear(), w.jobs.now()->stop();
      EXPECT(w.until([&] { return !w.jobs.now(); }) && (w.take() == Said{"refused (canceled: Stopped.) 1"}) && w.asked.empty() && !over);
    }
    let = true;
    EXPECT(w.until([&] { return over && !w.finder.at_work(game) && !w.jobs.now(); }));
    EXPECT(v == "canceled" || !waits ? w.asked.empty() : w.asked.size() == 1 && w.asked[0].find(v) != std::string::npos);
  }
  // Asked first: the update waits for it.
  World w;
  w.hang("--describe");
  EXPECT(!w.finder.open(1, false) && w.until([&] { return w.running == 1; }) && w.finder.at_work(1) && !w.finder.at_work(0));
  w.finder.close();
  EXPECT(w.finder.at_work(1) || w.running == 0);  // given up, and not over yet
  EXPECT(w.until([&] { return !w.finder.at_work(1); }) && w.running == 0);
}

// The page left while the files go in: they still do, and nothing is started after it.
TEST(launcher_core_finder_an_install_outlives_its_page) {
  World w;
  EXPECT(w.opened(1, true) && !w.finder.pick("x"));
  w.run(), w.hang("--install");
  EXPECT(!w.finder.install() && w.until([&] { return w.running == 1; }));
  w.finder.close();
  EXPECT(w.jobs.now() && w.jobs.now()->kind == Job::kKitInstall && !w.finder.searching());
  w.hangs.clear(), w.held = false, w.run();
  EXPECT((w.take() == Said{"opened to play 1", "work", "offered x (A copy.) 1", "expect ", "work", "installed 1"}));
  // The launcher closes as it ends well: its end is told, closing.
  EXPECT(w.opened(1, true) && !w.finder.pick("x"));
  w.run(), w.take();
  EXPECT(!w.finder.install() && w.until([&] { return w.jobs.now()->done.load(); }));
  w.finder.leave(), w.jobs.leave(), w.finder.end(), w.jobs.close();
  EXPECT((w.take() == Said{"expect ", "work", "installed, to play, closing 1"}));
}

// A function never given: every action refused, none half way through.
TEST(launcher_core_finder_needs_all_its_functions) {
  World w;
  SetupWork some = w.work();
  some.undo = nullptr;
  FinderEvents on = w.events();
  on.added = nullptr;
  Finder f(&w.jobs, some, on);
  EXPECT((f.missing() == Said{"undo", "added"}) && code(f.open(1, false)) == "failed" && code(f.convert(0, nullptr)) == "failed" && w.asked.empty());
  EXPECT(w.finder.missing().empty());
}
