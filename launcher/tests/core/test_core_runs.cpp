// The games that run and the day each was last played, with stand-ins for the programs (docs/plan-launcher-core.md,
// step 11): the order of what is said from a start to an end, and what is kept. Real programs are the hub's to test.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/played.h"
#include "core/runs.h"


using namespace sdlfe::core;
namespace fs = std::filesystem;

namespace {
using Said = std::vector<std::string>;
std::string scratch(const std::string& name) {
  const fs::path dir = fs::path(REKIT_TEST_TMP) / name;
  std::error_code ec;
  fs::remove_all(dir, ec), fs::create_directories(dir, ec);
  return dir.string();
}
struct World {
  struct Program {
    bool ended = false;
    int code = 0;
  };
  Said heard;
  RunEnd last;
  uint64_t now = 1000;
  std::string why_not;  // a start fails
  int let_go = 0, waited = 0;
  std::map<int, std::shared_ptr<Program>> up;  // by game
  std::string dir;
  Runs runs{"mw3", programs(), events()};

  explicit World(const std::string& name) : dir(scratch(name)) {}
  Programs programs() {
    Programs p;
    p.start = [this](RunAsk& ask, std::string* why) -> Programs::Program {
      if (!why_not.empty()) return *why = why_not, nullptr;
      heard.push_back("start " + ask.args.front());
      return up[ask.game] = std::shared_ptr<Program>(new Program, [this](Program* x) { ++let_go, delete x; });
    };
    p.ended = [](const Programs::Program& x, int* code) {
      const auto* q = static_cast<const Program*>(x.get());
      return *code = q->code, q->ended;
    };
    p.wait = [this](const Programs::Program& x) { return ++waited, static_cast<const Program*>(x.get())->code; };
    p.let_to_front = [this](const Programs::Program&) { return heard.push_back("front"), true; };
    p.now_ms = [this] { return now; };
    p.slow_ms = [] { return 20000.0; };
    p.exit_words = [](int code) { return "closed with an error (" + std::to_string(code) + ")"; };
    return p;
  }
  RunEvents events() {
    RunEvents on;
    on.said = [this](const std::string& w, bool good) { heard.push_back((good ? "" : "bad: ") + w); };
    on.changed = [this] { heard.push_back("changed"); };
    on.crashed = [this](const RunAsk& a, int code, bool leaving) { heard.push_back("crashed " + a.name + " " + std::to_string(code) + (leaving ? " leaving" : "")); };
    on.ended = [this](const RunEnd& e) { last = e, heard.push_back((e.at_start ? "failed at its start: " : e.again ? "again: " : "ended: ") + e.words); };
    return on;
  }
  RunAsk ask(RunAsk::Kind kind, int game) {
    RunAsk a;
    a.kind = kind, a.game = game, a.key = "g" + std::to_string(game), a.name = "Game", a.args = {"bin" + std::to_string(game)};
    if (kind == RunAsk::kSignals) a.ready_file = dir + "/ready", a.log = dir + "/its.log";
    else a.output = dir + "/out.log";
    return a;
  }
  void end(int game, int code) {
    up[game]->ended = true, up[game]->code = code, up.erase(game);
    runs.look();
  }
  void write(const char* file, const std::string& text) { std::ofstream(dir + "/" + file) << text; }
  Said take() { return std::exchange(heard, {}); }
};
}  // namespace

// One that says when its first frame is up: started, its own words, slow, up, closed.
TEST(launcher_core_runs_from_a_start_to_an_end) {
  World w("runs_whole");
  w.write("ready", "an earlier one's");
  EXPECT(w.runs.start(w.ask(RunAsk::kSignals, 0)) && w.runs.running(0) && !w.runs.ready(0) && w.runs.any_starting() && w.runs.name(0) == "Game");
  EXPECT((w.take() == Said{"start bin0", "front", "Starting Game..."}) && !fs::exists(w.dir + "/ready"));
  EXPECT(!w.runs.start(w.ask(RunAsk::kSignals, 0)) && w.heard.empty());  // it runs already
  w.runs.look();
  EXPECT(w.heard.empty());
  w.now += 21000, w.runs.look(), w.now += 300, w.runs.look();
  EXPECT((w.take() == Said{"bad: Game has not shown a picture yet: still waiting (see mw3.log).", "changed"}));  // once
  w.write("ready.status", "Importing 3 of 19\n");
  w.now += 100, w.runs.look();
  EXPECT(w.heard.empty());  // read four times a second
  w.now += 200, w.runs.look(), w.now += 300, w.runs.look();
  EXPECT((w.take() == Said{"Importing 3 of 19", "changed"}));
  w.write("ready", ""), w.runs.look();
  EXPECT((w.take() == Said{"Game is running.", "changed"}) && w.runs.ready(0) && w.runs.any() && !w.runs.any_starting());
  EXPECT(!fs::exists(w.dir + "/ready") && !fs::exists(w.dir + "/ready.status"));
  w.end(0, 0);
  EXPECT((w.take() == Said{"ended: Game closed."}) && !w.runs.any() && w.let_go == 1 && !w.last.at_start);
  // Its own words while it starts: never called slow.
  EXPECT(w.runs.start(w.ask(RunAsk::kSignals, 0)));
  w.write("ready.status", "Importing 1 of 19\n"), w.runs.look(), w.take();
  w.now += 60000, w.runs.look();
  EXPECT(w.heard.empty());
  w.end(0, 0);
  EXPECT((w.take() == Said{"ended: "}) && !fs::exists(w.dir + "/ready.status"));  // closed before its first frame: nothing to say
}

// What is said of one that fails, by when: its last line at its start, its code later.
TEST(launcher_core_runs_say_why_one_failed) {
  World w("runs_failed");
  w.write("its.log", "from an earlier run\n");
  fs::last_write_time(w.dir + "/its.log", fs::file_time_type::clock::now() - std::chrono::hours(1));
  EXPECT(w.runs.start(w.ask(RunAsk::kSignals, 0)));
  w.take(), w.end(0, 1);
  EXPECT((w.take() == Said{"failed at its start: Game closed with an error (1): see mw3.log."}));
  EXPECT(w.runs.start(w.ask(RunAsk::kSignals, 0)));
  std::this_thread::sleep_for(std::chrono::milliseconds(20));  // Linux stamps a file with its last tick's time
  w.take(), w.write("its.log", "one\nNo sound card.  \r\n\n"), w.end(0, 1);
  EXPECT((w.take() == Said{"failed at its start: Game stopped at its start: No sound card."}));
  // One that is running from its start: by the time it took.
  for (const bool soon : {true, false}) {
    EXPECT(w.runs.start(w.ask(RunAsk::kPlain, 1)) && w.runs.ready(1));
    EXPECT((w.take() == Said{"start bin1", "front", "Game is running."}));
    w.write("out.log", std::string(300, 'x') + "\n"), w.now += soon ? 9900 : 10100;
    w.end(1, 2);
    EXPECT(w.last.at_start == soon && w.last.code == 2);
    EXPECT(w.last.words == (soon ? "Game stopped at its start: " + std::string(197, 'x') + "..." : "Game closed with an error (2): see its log."));
    w.take();
  }
  // Its settings: no play, and never a reason to offer its files.
  EXPECT(w.runs.start(w.ask(RunAsk::kConfigure, 1)));
  EXPECT((w.take() == Said{"start bin1", "front", "The settings window is open."}));
  w.end(1, 1);
  EXPECT((w.take() == Said{"ended: Game closed with an error (1): see its log."}));
  EXPECT(w.runs.start(w.ask(RunAsk::kConfigure, 1)));
  w.take(), w.end(1, 0);
  EXPECT((w.take() == Said{"ended: "}));
  // It never started.
  w.why_not = "no such file";
  EXPECT(!w.runs.start(w.ask(RunAsk::kPlain, 1)) && !w.runs.running(1) && (w.take() == Said{"bad: Game did not start: no such file"}));
}

// It started itself again: not an end, not an error, no longer watched. Another's same code is an error.
TEST(launcher_core_runs_know_one_that_started_itself_again) {
  World w("runs_again");
  EXPECT(w.runs.start(w.ask(RunAsk::kSignals, 0)) && w.runs.start(w.ask(RunAsk::kPlain, 1)));
  w.now += 20000, w.take(), w.end(0, 93);
  EXPECT((w.take() == Said{"again: Game started itself again: it runs on, but its panel can't follow it."}) && !w.runs.running(0) && w.runs.running(1));
  w.end(1, 93);
  EXPECT((w.take() == Said{"ended: Game closed with an error (93): see its log."}));
}

// One that runs from our own mount: a crash said here, and waited for when the launcher ends; the others go on alone.
TEST(launcher_core_runs_wait_for_one_in_our_mount) {
  World w("runs_mount");
  RunAsk in = w.ask(RunAsk::kSignals, 0);
  in.in_our_mount = true;
  EXPECT(w.runs.start(in) && w.runs.start(w.ask(RunAsk::kPlain, 1)));
  w.take(), w.end(0, -11), w.end(1, -11);
  EXPECT((w.take() == Said{"crashed Game -11", "failed at its start: Game closed with an error (-11): see mw3.log.", "failed at its start: Game closed with an error (-11): see its log."}));
  EXPECT(w.runs.start(in) && w.runs.start(w.ask(RunAsk::kPlain, 1)));
  w.take(), w.up[0]->code = -6, w.up.clear();
  w.runs.leave([&] { w.heard.push_back("hidden"); });
  EXPECT((w.take() == Said{"hidden", "crashed Game -6 leaving"}) && w.waited == 1 && !w.runs.any() && w.let_go == 4);
}

// The day a game was last played: kept, read by the next launcher; missing, damaged or in the future is never.
TEST(launcher_core_played_keeps_the_day) {
  const std::string dir = scratch("played"), file = dir + "/" + Played::kFile;
  const auto put = [&](const std::string& text) { std::ofstream(file, std::ios::binary | std::ios::trunc) << text; };
  const auto last = [&](const std::string& game, const std::string& today) { return Played().last(dir, game, today); };
  Played p;
  EXPECT(p.last(dir, "mw3", "2026-12-24").empty() && !fs::exists(file));  // asking writes nothing
  p.mark(dir, "mw3", "2026-12-24"), p.mark(dir, "chi", "2026-12-25");
  EXPECT(p.last(dir, "mw3", "2026-12-25") == "2026-12-24" && last("chi", "2026-12-25") == "2026-12-25" && last("mw1", "2026-12-25").empty());
  EXPECT(last("chi", "2026-12-24").empty() && last("mw3", "2026-12-24") == "2026-12-24");  // the clock was wrong: never played, not tomorrow
  p.mark(dir, "chi", "2026-12-24");
  EXPECT(last("chi", "2026-12-24") == "2026-12-24" && !fs::exists(file + ".part"));
  // Another launcher's days stay when this one writes.
  Played other;
  other.mark(dir, "mw1", "2026-12-20"), p.mark(dir, "mw3", "2026-12-26");
  EXPECT(last("mw1", "2026-12-26") == "2026-12-20" && last("mw3", "2026-12-26") == "2026-12-26");
  put("mw3\nmw1\t2026-13-01\nchi\t2026-2-3\nchr\t2026-02-30\n\t2026-01-01\nmcg\t2026-01-01x\nretro\t2024-02-29\r\n\xff\xfe");
  for (const char* g : {"mw3", "mw1", "chi", "chr", "mcg", ""}) EXPECT(last(g, "2026-12-24").empty());
  EXPECT(last("retro", "2026-12-24") == "2024-02-29");
  // The data folder was moved: the new one's own.
  const std::string moved = scratch("played_moved");
  EXPECT(p.last(moved, "mw3", "2026-12-30").empty() && p.last(dir, "retro", "2026-12-30") == "2024-02-29");
  p.mark("", "mw3", "2026-12-24"), p.mark(dir, "mw3", "soon");
  EXPECT(last("mw3", "2026-12-24").empty());
}
