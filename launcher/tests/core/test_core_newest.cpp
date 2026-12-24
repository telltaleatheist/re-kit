// The newest versions and the list's fetch while open, with nothing asked (docs/plan-launcher-core.md, step 5).
#include <chrono>
#include <map>
#include <mutex>

#include "check.h"
#include "core/newest.h"

using sdlfe::core::CatalogFetch;
using sdlfe::core::Newest;
using sdlfe::core::PerGame;
using Check = upgrades::update::GameCheck;

namespace {
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

Check found(const std::string& tag, const std::string& installed) {
  Check c;
  c.kind = installed == tag ? Check::kUpToDate : Check::kNewer, c.release.tag = tag, c.words = tag + " over " + installed;
  return c;
}
Check failed() {
  Check c;
  c.kind = Check::kFailed, c.words = "no answer";
  return c;
}

struct Homes {
  std::mutex m;
  std::map<int, std::string> newest;  // by game; "" doesn't answer
  std::map<int, std::string> installed;
  int asked = 0;
  std::vector<int> took;
  Newest checks;

  void round(const std::vector<Newest::Ask>& asks) {
    checks.ask(asks, [this](int i, const std::string& tag) {
      std::lock_guard<std::mutex> g(m);
      ++asked;
      return newest[i].empty() ? failed() : found(newest[i], tag);
    });
  }
  bool take() {
    took.clear();
    for (int k = 0; k < 5000; ++k, nap(1))
      if (checks.take([this](int i) { return installed[i]; }, [this](int i, const Check&) { took.push_back(i); })) return true;
    return false;
  }
};
}  // namespace

TEST(launcher_core_newest_judged_against_the_copy_here_now) {
  Homes h;
  h.newest = {{0, "v1.2.0"}, {1, "v2.0.0"}, {14, "v3.0.0"}};
  h.installed = {{0, "v1.1.0"}, {1, "v2.0.0"}};
  h.round({{0, "v1.1.0"}, {1, "v2.0.0"}, {14, ""}, {15, "", false}});
  EXPECT(h.checks.asking());
  h.installed[0] = "v1.2.0";  // updated while it was asked
  EXPECT(h.take() && !h.checks.asking() && h.asked == 3 && h.took == std::vector<int>({0, 1, 14, 15}));
  EXPECT(h.checks[0].kind == Check::kUpToDate && h.checks[1].kind == Check::kUpToDate && h.checks[14].kind == Check::kNewer);
  EXPECT(h.checks[15].kind == Check::kAsking && h.checks[2].kind == Check::kAsking && !h.checks.offline());
  h.checks.installed(1, "v1.9.0");  // an older one put in
  EXPECT(h.checks[1].kind == Check::kNewer);
  h.checks.installed(1, "");
  EXPECT(h.checks[1].kind == Check::kNewer);
}

TEST(launcher_core_newest_no_answer_changes_nothing_known) {
  Homes h;
  h.newest = {{0, ""}, {1, ""}};
  // One not asked is no answer: with none from the others, the computer is offline.
  h.round({{0, "v1.1.0"}, {1, ""}, {2, "", false}});
  EXPECT(h.take() && h.checks.offline() && h.checks[0].kind == Check::kFailed);
  h.newest[0] = "v1.2.0", h.installed[0] = "v1.1.0";
  h.round({{0, "v1.1.0"}, {1, ""}});
  EXPECT(h.take() && !h.checks.offline() && h.checks[0].kind == Check::kNewer && h.checks[1].kind == Check::kFailed);
  h.newest[0] = "";
  h.round({{0, "v1.1.0"}, {1, ""}});
  EXPECT(h.take() && h.took == std::vector<int>({1}) && h.checks[0].kind == Check::kNewer && h.checks[0].release.tag == "v1.2.0" && !h.checks.offline());
  // A coming game's silence says nothing of the connection; its answer does.
  h.round({{1, "", true, false}});
  EXPECT(h.take() && !h.checks.offline());
  h.newest[1] = "v2.0.0";
  h.round({{2, ""}, {1, "", true, false}});
  EXPECT(h.take() && !h.checks.offline());
  h.newest[1] = "";
  h.round({{2, ""}, {3, "", true, false}});
  EXPECT(h.take() && h.checks.offline());
}

TEST(launcher_core_newest_a_newer_list_waits_its_turn) {
  CatalogFetch f;
  std::atomic<bool> go{false};
  bool newer = true;
  const auto fetch = [&] { while (!go) nap(1); return newer; };
  const auto settled = [&] {
    for (int k = 0; k < 5000 && f.asking(); ++k, nap(1)) f.collect();
    return !f.asking();
  };
  f.next_at(100);
  EXPECT(!f.due(99) && f.due(100));
  EXPECT(f.begin(fetch) && !f.begin(fetch) && !f.due(100));  // one at a time
  f.begun_at_start(), f.collect();
  EXPECT(f.asking() && f.start_waits() && !f.pending());
  go = true;
  EXPECT(settled() && f.pending() && f.start_waits());
  EXPECT(f.waits("an install") && !f.waits("an install") && f.waits("another screen") && f.waits("an install"));
  // A later fetch with nothing newer doesn't take away the one that waits.
  newer = false;
  EXPECT(f.begin(fetch) && settled() && f.pending());
  f.used();
  EXPECT(!f.pending() && !f.start_waits() && f.waits("an install"));
  // The start's found nothing newer: the list in use is the one.
  go = false;
  EXPECT(f.begin(fetch));
  f.begun_at_start(), go = true;
  EXPECT(settled() && !f.pending() && !f.start_waits());
}

TEST(launcher_core_newest_something_for_each_game) {
  PerGame<std::string> p;
  std::string& first = p[0];
  first = "kite";
  p[40] = "balloon";
  EXPECT(&first == &p[0] && first == "kite" && p[40] == "balloon" && p[12].empty());
  const PerGame<std::string>& c = p;
  EXPECT(c[500].empty() && std::distance(c.begin(), c.end()) == 41);
}
