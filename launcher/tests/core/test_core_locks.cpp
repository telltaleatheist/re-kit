// Two launchers on one data folder (docs/plan-launcher-pages.md, 2.12), the other one a process of its own.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <thread>

#include "check.h"
#include "core/locks.h"

using sdlfe::core::LockGot;
using sdlfe::core::Locks;
namespace fs = std::filesystem;

namespace {
std::string fresh(const char* name) {
  const fs::path dir = fs::path(REKIT_TEST_TMP) / name;
  fs::remove_all(dir), fs::create_directories(dir);
  return dir.string();
}
std::string text_in(const fs::path& at) {
  std::ifstream f(at, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
bool until(const std::function<bool()>& what) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(15);  // well before a child ends by itself
  for (; std::chrono::steady_clock::now() < end; std::this_thread::sleep_for(std::chrono::milliseconds(10)))
    if (what()) return true;
  return false;
}

struct Other {
  std::string dir, what;
  struct Started {};
  Other(const std::string& in, const char* does, Started) : dir(in), what(does) {}  // another one started it
  Other(const std::string& in, const std::string& does, const std::string& more = "") : dir(in), what(does) {
#if defined(_WIN32)
    const std::string line = "start /b \"\" \"" OTHER "\" \"" + dir + "\" " + what + " " + more + " >nul 2>&1";
#else
    const std::string line = "\"" OTHER "\" '" + dir + "' " + what + " " + more + " >/dev/null 2>&1 &";
#endif
    std::fflush(stdout);
    if (std::system(line.c_str()) != 0) std::printf("the other launcher did not start\n");
  }
  std::string said() const {
    until([&] { return !text_in(fs::path(dir) / ("said-" + what)).empty(); });
    return text_in(fs::path(dir) / ("said-" + what));
  }
  void end(const char* how = "well") const {
    const fs::path at = fs::path(dir) / ("end-" + what);
    std::ofstream(at.string() + ".part") << how;
    fs::rename(at.string() + ".part", at);
  }
  ~Other() { end(); }
};
}  // namespace

TEST(launcher_core_locks_keep_two_launchers_apart) {
  const std::string dir = fresh("core_locks");
  Locks locks;
  EXPECT(!locks.change("kite", Locks::kInstalled).hold);  // no data folder yet: no locks, nothing refused
  EXPECT(!locks.change("kite", Locks::kInstalled).refused);
  EXPECT(locks.open(dir));
  Other other(dir, "change", "kite");
  EXPECT(other.said() == "ok");
  LockGot no = locks.change("kite", Locks::kRemoved);
  EXPECT(no.refused && !no.hold && !no.shared && no.doing == Locks::kInstalled);
  std::string doing;
  EXPECT(locks.elsewhere("kite", &doing) && doing == Locks::kInstalled);
  EXPECT(locks.play("kite").refused && locks.mend("kite").refused);
  EXPECT(locks.change("moth", Locks::kInstalled).hold && !locks.elsewhere("moth"));
  EXPECT(locks.download("kite").hold && locks.own_update().hold);
  other.end();
  EXPECT(until([&] { return !locks.look("kite"); }) && !locks.elsewhere("kite"));
  {
    const LockGot mine = locks.change("kite", Locks::kRemoved);
    EXPECT(mine.hold && locks.change("kite", Locks::kInstalled).hold == mine.hold && locks.play("kite").hold == mine.hold);  // the same launcher's
    Locks second;
    EXPECT(second.open(dir) && second.change("kite", Locks::kInstalled).doing == Locks::kRemoved);
  }
  Other plays(dir, "play", "kite");
  EXPECT(plays.said() == "ok" && locks.play("kite").hold);  // it runs in both
  no = locks.change("kite", Locks::kUpdated);
  EXPECT(no.refused && no.shared && !locks.elsewhere("kite"));
  EXPECT(!locks.look("kite"));
  Locks elsewhere;
  EXPECT(elsewhere.open(fresh("core_locks_2")) && elsewhere.change("kite", Locks::kInstalled).hold);  // another data folder's
}

TEST(launcher_core_locks_go_with_a_killed_launcher) {
  const std::string dir = fresh("core_locks_killed");
  Locks locks;
  EXPECT(locks.open(dir));
  Other other(dir, "change", "kite");
  EXPECT(other.said() == "ok" && locks.change("kite", Locks::kInstalled).refused);
  EXPECT(locks.news().empty());  // still at it
  other.end("die");
  EXPECT(until([&] { return !locks.news().empty(); }));  // it said nothing itself: its lock is seen to be free
  EXPECT(!locks.elsewhere("kite") && locks.news().empty());
  EXPECT(text_in(fs::path(dir) / "locks" / "game-kite.lock").find(Locks::kInstalled) != std::string::npos);  // its words left behind mean nothing
  EXPECT(locks.change("kite", Locks::kUpdated).hold);
}

TEST(launcher_core_locks_are_not_a_started_programs) {
  const std::string dir = fresh("core_locks_child");
  Locks locks;
  EXPECT(locks.open(dir));
  Other other(dir, "starts", "kite"), child(dir, "child", Other::Started{});
  EXPECT(other.said() == "ok" && child.said() == "runs" && locks.change("kite", Locks::kInstalled).refused);
  EXPECT(locks.everything().refused);
  other.end();
  EXPECT(until([&] { return locks.change("kite", Locks::kInstalled).hold != nullptr; }));  // though the program it started runs on
  EXPECT(until([&] { return locks.everything().hold != nullptr; }));
}

TEST(launcher_core_locks_tell_an_open_launcher) {
  const std::string dir = fresh("core_locks_news");
  Locks here, other;
  EXPECT(here.open(dir) && other.open(dir) && here.news().empty());
  {
    const LockGot mine = other.change("kite", Locks::kInstalled);
    EXPECT(here.news() == std::vector<std::string>{"kite"} && here.elsewhere("kite") && here.news().empty());
  }
  EXPECT(here.news() == std::vector<std::string>{"kite"} && !here.elsewhere("kite") && here.news().empty());
  EXPECT(other.news().empty());  // its own
  { const LockGot a = here.change("kite", Locks::kUpdated), b = other.change("moth", Locks::kUpdated); }
  EXPECT(here.news() == std::vector<std::string>{"moth"} && other.news() == std::vector<std::string>{"kite"});
  { const LockGot quiet = other.mend("kite"), plays = other.play("moth"), comes = other.download("kite"); }
  EXPECT(here.news().empty());
}

TEST(launcher_core_locks_let_one_move_the_data) {
  const std::string dir = fresh("core_locks_move"), to = fresh("core_locks_moved");
  {
    Locks a, b;
    EXPECT(a.open(dir) && b.open(dir));
    EXPECT(a.everything().refused && b.everything().refused);  // both are open
    EXPECT(a.everything().refused);                            // and still are
  }
  std::atomic<int> in{0}, most{0}, won{0};
  const auto tries = [&] {
    for (int k = 0; k < 40; ++k) {
      Locks l;
      if (!l.open(dir, 0)) continue;
      const LockGot all = l.everything();
      if (all.refused) continue;
      const int now = ++in;
      if (now > most) most = now;
      ++won;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      --in;
    }
  };
  std::thread one(tries), two(tries);
  one.join(), two.join();
  EXPECT(most <= 1 && won > 0);
  Locks a, late;
  EXPECT(a.open(dir));
  {
    const LockGot all = a.everything();
    EXPECT(all.hold && !late.open(dir, 0));  // one that starts meanwhile is told so
    EXPECT(a.open(to));                      // moved
  }
  EXPECT(late.open(dir, 0) && late.everything().hold);  // nobody is in the old one
  Other other(dir, "everything");
  EXPECT(other.said() == "refused");
  { const LockGot all = a.everything(); }
  EXPECT(late.open(to, 0) && a.everything().refused);  // not moved: `a` is open in it as before, and so is the other
  EXPECT(late.everything().refused);
}

TEST(launcher_core_locks_let_one_window_open) {
  const std::string dir = fresh("core_locks_window"), to = fresh("core_locks_window_moved");
  Locks a, b;
  EXPECT(a.open(dir) && b.open(dir) && a.only_window(0) && a.only_window(0));
  EXPECT(!b.only_window(0));  // open there all the same, as a command is
  {
    const auto began = std::chrono::steady_clock::now();
    std::thread goes([&] { std::this_thread::sleep_for(std::chrono::milliseconds(300)), a.open(to); });  // moved: its window with it
    EXPECT(b.only_window(5000) && std::chrono::steady_clock::now() - began < std::chrono::seconds(4));
    goes.join();
  }
  Locks c;
  EXPECT(c.open(to) && !c.only_window(0));
  Other other(dir, "window");  // killed: nothing is left behind
  EXPECT(other.said() == "refused");
  { Locks gone; EXPECT(b.open(to) && gone.open(dir)); }
  Other next(dir, "window2");
  EXPECT(next.said() == "ok" && b.open(dir) && !b.only_window(0));
  next.end("die");
  EXPECT(b.only_window(5000));
}

TEST(launcher_core_locks_a_closed_window_is_free) {
  const std::string dir = fresh("core_locks_window_closed");
  Locks a, b;
  EXPECT(a.open(dir) && b.open(dir) && a.only_window(0) && !b.only_window(0));
  a.window_closed();
  EXPECT(b.only_window(0) && !a.only_window(0));
  EXPECT(b.everything().refused);  // the first is still open in the folder
}

TEST(launcher_core_locks_lose_no_setting) {
  const std::string dir = fresh("core_locks_save");
  Locks locks;
  EXPECT(locks.open(dir));
  std::string did;
  EXPECT(locks.save([&] { did += "a"; }) && did == "a" && !locks.saves_kept());
  Other other(dir, "settings");
  EXPECT(other.said() == "ok");
  EXPECT(!locks.save([&] { did += "b"; }) && !locks.save([&] { did += "c"; }));
  EXPECT(did == "a" && locks.saves_kept() && !locks.write_kept());
  const LockGot kite = locks.change("kite", Locks::kInstalled);  // its count is owed
  EXPECT(kite.hold != nullptr);
  other.end();
  EXPECT(until([&] { return locks.write_kept(); }));
  EXPECT(did == "abc" && !locks.saves_kept() && !locks.write_kept());
  Locks second;
  EXPECT(second.open(dir) && locks.news().empty() && second.news() == std::vector<std::string>{"kite"});
  {  // one that never lets go: written all the same at the end
    const std::string stuck = fresh("core_locks_stuck");
    Locks closes;
    Other holds(stuck, "settings");
    EXPECT(holds.said() == "ok" && closes.open(stuck));
    EXPECT(!closes.save([&] { did += "d"; }));
    closes.write_kept_at_end();
    EXPECT(did == "abcd" && !closes.saves_kept());
  }
  std::ofstream(fs::path(dir) / "number") << 0;
  Other adds(dir, "adds");
  EXPECT(adds.said() == "ok");
  for (int k = 0; k < 200; ++k)
    locks.save([&] {
      int n = 0;
      std::ifstream(fs::path(dir) / "number") >> n;
      std::ofstream(fs::path(dir) / "number") << n + 1;
    });
  EXPECT(until([&] { return locks.write_kept(), std::atoi(text_in(fs::path(dir) / "number").c_str()) == 400; }));
}

TEST(launcher_core_locks_where_there_are_none) {
  const std::string dir = fresh("core_locks_none");
  std::ofstream(fs::path(dir) / "locks") << "a file where the folder would be";
  Locks a, b;
  EXPECT(a.open(dir) && b.open(dir));
  const LockGot one = a.change("kite", Locks::kInstalled), two = b.change("kite", Locks::kInstalled);
  EXPECT(!one.refused && !two.refused && !one.hold);
  bool wrote = false;
  EXPECT(a.save([&] { wrote = true; }) && wrote && a.news().empty() && !b.look("kite") && !a.everything().refused);
  // What an earlier one left, and what anyone may have written there.
  const std::string old = fresh("core_locks_old");
  fs::create_directories(fs::path(old) / "locks");
  std::ofstream(fs::path(old) / "locks" / "game-kite.lock") << "1\tinstalled\n";
  std::ofstream(fs::path(old) / "locks" / "changed") << "kite\tmany\n\tno\nnothing";
  Locks c, d;
  EXPECT(c.open(old) && c.news().empty() && d.open(old));
  const LockGot got = c.change("kite", Locks::kInstalled);
  EXPECT(got.hold && d.news() == std::vector<std::string>{"kite"});
  std::ofstream(fs::path(old) / "locks" / "game-kite.lock", std::ios::in | std::ios::out) << "1\t<b>pwned</b>\n";
  EXPECT(d.change("kite", Locks::kInstalled).refused && d.change("kite", Locks::kInstalled).doing.empty());
}
