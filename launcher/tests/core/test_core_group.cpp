// The jobs of one press (docs/plan-launcher-core.md, step 9).
#include <string>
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
