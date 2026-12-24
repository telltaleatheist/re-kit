// The jobs of one press (docs/plan-launcher-core.md, step 9).
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/group.h"

using sdlfe::core::Group;

namespace {
std::string told(const Group& g) {
  std::string out;
  for (const Group::Item& i : g.items())
    out += (out.empty() ? "" : ", ") + std::to_string(i.game) + " " + Group::name(i.state) + (i.words.empty() ? "" : ": " + i.words);
  return out;
}
int next(Group& g) {
  const Group::Item* i = g.next();
  return i ? i->game : -9;
}
constexpr int kNone = -9;
}  // namespace

TEST(launcher_core_group_goes_in_order_one_at_a_time) {
  Group g(Group::kEach, {Group::kLauncher, 2, 0});  // the launcher last, wherever it was
  EXPECT(told(g) == "2 waiting, 0 waiting, -1 waiting" && !g.over() && !g.at_work());
  EXPECT(next(g) == 2 && next(g) == kNone && g.at_work()->game == 2);
  g.done();
  EXPECT(told(g) == "2 done, 0 waiting, -1 waiting" && g.waiting() == (std::vector<int>{0, -1}));
  EXPECT(next(g) == 0);
  g.skipped("already up to date");
  EXPECT(next(g) == -1 && !g.over());
  g.done();
  EXPECT(g.over() && next(g) == kNone && told(g) == "2 done, 0 skipped: already up to date, -1 done");
  EXPECT(Group().over() && !Group().next());
}

TEST(launcher_core_group_a_failure_stops_only_what_needs_it) {
  Group all(Group::kEach, {0, 1, Group::kLauncher});
  next(all), all.failed("no space");
  EXPECT(next(all) == 1);
  all.done();
  EXPECT(all.over() && next(all) == kNone && told(all) == "0 failed: no space, 1 done, -1 waiting");  // the launcher waits for a press
  all.launcher_go();
  EXPECT(!all.over() && next(all) == -1);

  Group needed(Group::kNeeded, {0, 1, 2});
  next(needed), needed.done(), next(needed), needed.failed("offline");
  EXPECT(needed.over() && told(needed) == "0 done, 1 failed: offline, 2 skipped: a game it needs could not be installed");
}

TEST(launcher_core_group_cancel_keeps_what_is_done) {
  Group g(Group::kEach, {0, 1, 2, Group::kLauncher});
  next(g), g.done(), next(g), g.canceled();
  EXPECT(g.over() && told(g) == "0 done, 1 canceled, 2 canceled, -1 canceled" && g.any(Group::kCanceled) && !g.any(Group::kFailed));
  Group between(Group::kEach, {0, 1});  // CANCEL once a job is done, before the next
  next(between), between.done(), between.canceled();
  EXPECT(between.over() && told(between) == "0 done, 1 canceled");
}

TEST(launcher_core_group_one_that_waited_in_vain_has_its_turn_again) {
  Group g(Group::kEach, {0, 1});
  next(g), g.again();  // the background's update of it failed: the group does it itself
  EXPECT(!g.at_work() && told(g) == "0 waiting, 1 waiting" && next(g) == 0);
}

// ---- a press's group at work ----

namespace {
using sdlfe::core::GroupRun;
struct Run {
  std::vector<std::string> said;
  std::string runs, coming, held, no_start;  // the games of which that is true, a digit each
  std::string in;
  static bool of(const std::string& s, int g) { return s.find(static_cast<char>('0' + g)) != std::string::npos; }
  GroupRun g{{[this](int i) { return std::string(of(runs, i) ? "it's running" : ""); },
              [this](int i) { return of(held, i) ? GroupRun::kHeld : of(coming, i) ? GroupRun::kNow : GroupRun::kNo; },
              [this](int i) {
                if (i >= 0 && of(no_start, i)) return false;
                said.push_back("start " + std::to_string(i));
                return true;
              },
              [this](int i) { return of(in, i); }, [](const Group::Item&) {}, [this] { said.push_back("over"); }}};
  std::string all() {
    std::string out;
    for (const std::string& s : std::exchange(said, {})) out += (out.empty() ? "" : ", ") + s;
    return out;
  }
};
constexpr int kLauncher = Group::kLauncher;
}  // namespace

TEST(launcher_core_group_run_update_all) {
  Run r;
  r.runs = "1", r.no_start = "3";
  r.g.begin(Group::kEach, {0, 1, 2, 3, kLauncher});
  EXPECT(r.all() == "start 0");
  r.g.ended(true, false, "Game X 0.2.0 is installed.");
  EXPECT(r.all() == "start 2");
  r.g.ended(false, false, "No space left. ");
  EXPECT(r.all() == "over");  // the launcher, which restarts, waits for a press
  EXPECT(told(r.g.group()) == "0 done, 1 skipped: it's running, 2 failed: no space left, 3 failed: it could not start, -1 waiting");
  r.g.launcher_go();
  EXPECT(r.all() == "start -1");
  r.g.ended(true, false, "");
  EXPECT(r.all() == "over" && r.g.group().over());
  r.g.ended(true, false, ""), r.g.look();  // other work's end is none of its business
  EXPECT(r.all().empty());
}

TEST(launcher_core_group_run_canceled) {
  for (const bool late : {false, true}) {  // late: its job was done, or too far on to stop
    Run r;
    r.g.begin(Group::kEach, {0, 1, 2, kLauncher});
    r.g.ended(true, false, "");
    EXPECT(!r.g.cancel() && r.all() == "start 0, start 1" && r.g.group().any(Group::kWorking));  // until its job has ended
    r.g.ended(late, !late, "");
    EXPECT(r.all() == "over" && told(r.g.group()) == std::string("0 done, 1 ") + (late ? "done" : "canceled") + ", 2 canceled, -1 canceled");
    r.g.begin(Group::kEach, {2, 3});  // the next press starts afresh
    r.g.ended(true, false, "");
    EXPECT(r.all() == "start 2, start 3");
  }
}

TEST(launcher_core_group_run_waits_for_the_background) {
  Run r;
  r.coming = "01", r.held = "2";
  r.g.begin(Group::kEach, {0, 1, 2, 3});
  EXPECT(r.g.background() && r.said.empty() && told(r.g.group()) == "0 working, 1 waiting, 2 waiting, 3 waiting");
  r.g.look();
  EXPECT(r.g.background());
  r.coming = "1", r.in = "0";  // it went in
  r.g.look();
  EXPECT(r.g.background() && r.said.empty() && told(r.g.group()) == "0 done, 1 working, 2 waiting, 3 waiting");
  r.coming = "";  // it failed: done as its own UPDATE would
  r.g.look();
  EXPECT(!r.g.background() && r.all() == "start 1");
  r.g.ended(true, false, "");
  EXPECT(r.all() == "start 3" && told(r.g.group()) == "0 done, 1 done, 2 skipped: it updates once it's closed, 3 working");
  Run c;  // CANCEL while it waits: only the waiting ends
  c.coming = "0", c.g.begin(Group::kEach, {0, 1});
  EXPECT(c.g.cancel() && c.all() == "over" && !c.g.background() && told(c.g.group()) == "0 canceled, 1 canceled");
}

TEST(launcher_core_group_run_needed_games) {
  Run r;
  r.g.begin(Group::kNeeded, {1, 2, 0});
  EXPECT(r.g.needs_wait());
  r.g.ended(true, false, "");
  EXPECT(r.all() == "start 1, start 2");
  r.g.ended(false, false, "The download failed.");
  EXPECT(r.all() == "over" && !r.g.needs_wait() && told(r.g.group()) == "1 done, 2 failed: the download failed, 0 skipped: a game it needs could not be installed");
  Run last;
  last.g.begin(Group::kNeeded, {1, 0}), last.g.ended(true, false, "");
  EXPECT(!last.g.needs_wait() && last.all() == "start 1, start 0");
  last.g.clear();
  EXPECT(last.g.group().items().empty());
}
