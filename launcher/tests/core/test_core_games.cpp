// The games here and what each says of itself, without a program or a window (docs/plan-launcher-core.md, step 4).
#include <chrono>
#include <map>
#include <mutex>
#include <thread>

#include "check.h"
#include "core/games.h"

using sdlfe::core::Answer;
using sdlfe::core::choose_link;
using sdlfe::core::Ending;
using sdlfe::core::FoundCopy;
using sdlfe::core::Game;
using sdlfe::core::Games;
using sdlfe::core::PlayWait;
using sdlfe::core::Question;
using upgrades::update::InstalledGame;

namespace {
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Programs that answer when the test says so: each ask reads its version as it begins, as a real one does.
struct Programs {
  std::mutex m;
  std::map<std::string, std::string> version;  // by program; "" gives no answer
  int begun = 0, stopped = 0;
  std::atomic<bool> held{false}, stuck{false};  // held: none answers yet. stuck: one told to stop goes on running

  Games games{[this](const Question& q, const std::atomic<bool>& stop) {
    Answer a;
    {
      std::lock_guard<std::mutex> g(m);
      ++begun, a.said.version = version[q.bin];
    }
    while (held && !stop) nap(1);
    a.ok = !stop && !a.said.version.empty();
    if (!a.ok) a.why = stop ? "stopped" : "";
    if (stop) {
      std::lock_guard<std::mutex> g(m);
      ++stopped;
      if (stuck) a.see_out = [this] { while (stuck) nap(1); };
    }
    return a;
  }};
  ~Programs() { held = stuck = false, games.close(5000); }

  void runs(const std::string& bin, const std::string& v) {
    std::lock_guard<std::mutex> g(m);
    version[bin] = v;
  }
  int count(int Programs::*n) {
    std::lock_guard<std::mutex> g(m);
    return this->*n;
  }
  void until_begun(int n) {
    for (int k = 0; k < 5000 && count(&Programs::begun) < n; ++k) nap(1);
    EXPECT(count(&Programs::begun) == n);
  }
  std::string answer(int i) {  // the next one, in use
    games.wait(i);
    return games.take(i) && games[i].known ? games[i].status.version : "none";
  }
};
Question about(const std::string& bin) { return {bin, {}, 10, ""}; }
InstalledGame copy(const std::string& tag) { return {"kite", tag, "", "", "github"}; }
}  // namespace

TEST(launcher_core_games_a_late_answer_is_never_another_copys) {
  Programs p;
  Games& g = p.games;
  p.runs("kite", "1.0.0");
  g.set_copies(3, copy("v1.0.0"), "kite", "", "");
  p.held = true, g.ask(3, about("kite")), p.until_begun(1);
  // Updated in place, the same program: what 1.0.0 was saying is not 1.1.0's answer.
  p.runs("kite", "1.1.0"), g.set_installed(3, copy("v1.1.0"), "kite");
  EXPECT(!g.asking(3) && !g[3].known);
  g.ask(3, about("kite")), p.until_begun(2), p.held = false;
  EXPECT(p.answer(3) == "1.1.0" && g[3].fresh && g[3].tag() == "v1.1.0");

  // Its files changed, the same copy: the last answer stays in use until the next.
  p.held = true, g.frame(), g.ask(3, about("kite")), p.until_begun(3);
  g.changed(3);
  EXPECT(!g.asking(3) && g[3].known && !g[3].fresh && g[3].status.version == "1.1.0");
  // Asked twice for the same thing: one program. For another data folder: another.
  g.ask(3, about("kite")), g.ask(3, about("kite")), p.until_begun(4);
  Question moved = about("kite");
  moved.args = {"--write-dir", "elsewhere"};
  g.ask(3, moved), p.until_begun(5);
  // Removed: nothing is known of it, and nothing comes.
  g.set_copies(3, {}, "", "", "");
  p.held = false, nap(20);
  EXPECT(!g.asking(3) && !g.take(3) && !g[3].known && g[3].bin.empty() && g[3].source == Game::kNoCopy);

  g.set_copies(3, copy("v1.1.0"), "kite", "", "");
  Question never = about("kite");
  never.never = "not ours";
  g.ask(3, never);
  EXPECT(p.answer(3) == "none" && g[3].why == "not ours" && p.count(&Programs::begun) == 5);
}

TEST(launcher_core_games_no_ask_runs_while_work_changes_a_copy) {
  Programs p;
  Games& g = p.games;
  p.runs("kite", "1.0.0"), p.runs("glider", "2.0.0");
  g.set_copies(0, copy("v1.0.0"), "kite", "", ""), g.set_copies(1, copy("v2.0.0"), "glider", "", "");
  p.held = true, g.ask(0, about("kite")), g.ask(1, about("glider")), p.until_begun(2);
  EXPECT(g.hold(0).wait(5000) && p.count(&Programs::stopped) == 1);  // the other game's goes on
  EXPECT(g.held(0) && !g.held(1) && g.asking(1) && g.owed(0));
  g.ask(0, about("kite")), nap(20);
  EXPECT(p.count(&Programs::begun) == 2 && g.asking(0) && !g.answered(0));
  // A background update's hold and a file's of any game at once: free after both.
  EXPECT(g.hold(-1).wait(5000) && g.held(1) && g.held(7));
  g.release(0);
  EXPECT(g.held(0));
  g.release(-1);
  EXPECT(!g.held(0) && !g.held(1) && g.owed(0) && g.owed(1));
  p.held = false, g.ask(0, about("kite"));
  EXPECT(p.answer(0) == "1.0.0" && !g.owed(0) && !g.asking(0));

  // One that will not end: the work is told so, for as long as it runs.
  p.held = p.stuck = true, g.ask(0, about("kite")), p.until_begun(3);
  EXPECT(!g.hold(0).wait(50));
  g.release(0), g.changed(0);
  EXPECT(!g.hold(0).wait(50));
  p.stuck = false;
  EXPECT(g.hold(0).wait(5000));
}

TEST(launcher_core_games_a_waiting_play_is_seen_and_can_be_left) {
  PlayWait w;
  EXPECT(!w.on() && !w.pressed(7) && !w.may_start(0, true));
  w.begin(2, 150, 1000);
  EXPECT(w.on() && w.game() == 2 && !w.pressed(150) && w.on());  // PLAY again: still waits
  EXPECT(w.may_start(1000 + PlayWait::kUnseenMs, false) && !w.may_start(1001 + PlayWait::kUnseenMs, false));
  EXPECT(w.may_start(60000, true));  // its button in sight all along
  EXPECT(w.pressed(7) && !w.on() && !w.may_start(1001, true));
  w.begin(2, 0, 0);  // a press that starts nothing
  EXPECT(!w.may_start(1, true) && w.pressed(150) && !w.on());
}

TEST(launcher_core_games_which_copy_plays) {
  Programs p;
  Games& g = p.games;
  const auto plays = [&](const std::string& own, const std::string& linked) {
    g.set_copies(0, copy(own), own.empty() ? "" : "ours", linked.empty() ? "" : "theirs", linked);
    return g[0].bin;
  };
  EXPECT(plays("v1.2.0", "v1.10.0") == "theirs" && g[0].source == Game::kLinked && g[0].tag() == "v1.10.0" && g[0].has_own);
  EXPECT(plays("v1.10.0", "v1.10.0") == "ours" && g[0].source == Game::kOwnCopy);  // a tie
  EXPECT(plays("", "v1.0.0") == "theirs" && plays("", "").empty() && g[0].source == Game::kNoCopy);
  g.set_beside(0, "beside");
  EXPECT(plays("v9.0.0", "v9.1.0") == "beside" && g[0].source == Game::kBeside && g[0].tag().empty());
  g.set_installed(0, copy("v9.2.0"), "ours");
  EXPECT(g[0].bin == "beside" && g[0].has_own);

  const FoundCopy kept{"kept", "v1.1.0"}, none;
  const std::vector<FoundCopy> found{{"old", "v1.0.0"}, {"new", "v1.2.0"}, {"newest", "v1.10.0"}};
  EXPECT(choose_link(kept, {found[0]}, "").program == "kept" && choose_link(kept, found, "").program == "newest");
  EXPECT(choose_link(kept, found, "newest").program == "new" && choose_link(none, found, "old").program == "new");
  EXPECT(choose_link(none, found, "").program == "old" && choose_link(none, {}, "").program.empty());
}

TEST(launcher_core_games_more_than_ten) {
  Programs p;
  for (int i = 0; i < 40; ++i) {
    const std::string n = std::to_string(i);
    p.runs("game" + n, n + ".0.0"), p.games.set_copies(i, copy("v" + n + ".0.0"), "game" + n, "", "");
    p.games.ask(i, about("game" + n));
  }
  EXPECT(p.games.any_asking());
  for (int i = 0; i < 40; ++i) EXPECT(p.answer(i) == std::to_string(i) + ".0.0");
  EXPECT(!p.games.any_asking() && p.games[400].bin.empty() && p.games[-1].bin.empty());
}
