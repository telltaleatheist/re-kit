// The launcher's counts without a window, a network or a family (docs/plan-launcher-core.md, step 3): a stand-in sender
// and a clock the test moves.
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <mutex>

#include "check.h"
#include "core/counts.h"

using namespace sdlfe::core;
namespace report = sdlfe::report;

namespace {
struct Sent {
  std::string url;
  int seconds = 0;
};
// What was asked, from any thread; `works` false: every ask fails.
struct Site {
  std::mutex mu;
  std::condition_variable cv;
  std::vector<Sent> asked;
  bool works = true, held = false;
  Counts::Send send() {
    return [this](const std::string& url, int seconds, std::string* error) {
      std::unique_lock<std::mutex> lock(mu);
      cv.wait(lock, [&] { return !held; });
      asked.push_back({url, seconds});
      if (!works) *error = "no answer";
      return works;
    };
  }
  // The one ask made since the last take(), "" for none; more than one fails.
  std::string take(int seconds) {
    std::lock_guard<std::mutex> lock(mu);
    EXPECT(asked.size() <= 1);
    const std::string url = asked.empty() ? "" : asked[0].url;
    EXPECT(asked.empty() || asked[0].seconds == seconds);
    return asked.clear(), url;
  }
};
std::string flags_in(const std::string& url) {
  const auto one = [&](const char* k) { const size_t at = url.find(k); return at == std::string::npos ? std::string("?") : url.substr(at + 3, 1); };
  return one("&d=") + one("&w=") + one("&m=");
}
bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }
}  // namespace

TEST(launcher_core_counts_go_where_the_catalog_says) {
  const std::string dir = std::string(REKIT_TEST_TMP) + "/core_counts";
  std::filesystem::create_directories(dir);
  Site site;
  Counts counts("kites", "2.7.0", {[] { return uint64_t{0}; }, [] { return report::Date{2026, 12, 24}; }}, site.send());
  CountsTo to;
  to.counts = "https://site.invalid/hit", to.dir = dir;
  const Count update{"update", "kite", "1.0.0", "1.1.0", "github"};
  const auto sent = [&](const CountsTo& where) { return counts.update(where, update), counts.stop(), site.take(3); };
  EXPECT(sent(to) == "https://site.invalid/hit?f=kites&kind=update&game=kite&from=1.0.0&to=1.1.0&launcher=2.7.0&via=launcher&src=github");
  CountsTo off = to, nowhere = to, check = to;
  off.on = false, off.counts_stand_in = "http://127.0.0.1:9/hit";
  EXPECT(sent(off).empty());
  nowhere.counts.clear(), nowhere.counts_stand_in = "http://127.0.0.1:9/hit";  // a stand-in takes only what a player's would send
  EXPECT(sent(nowhere).empty());
  check.check_run = true;
  EXPECT(sent(check).empty());
  check.counts_stand_in = "http://127.0.0.1:9/hit";
  EXPECT(sent(check).rfind("http://127.0.0.1:9/hit?f=kites&kind=update&", 0) == 0);
}

TEST(launcher_core_start_waits_for_an_address) {
  const std::string dir = std::string(REKIT_TEST_TMP) + "/core_start";
  std::filesystem::create_directories(dir);
  Site site;
  Counts counts("kites", "2.7.0", {[] { return uint64_t{0}; }, [] { return report::Date{2026, 12, 24}; }}, site.send());
  counts.own({"install", "launcher", "", "2.7.0", "none"});
  const std::vector<report::Game> games{{"kite", "1.1.0"}, {"glider", "0.3.0"}};
  CountsTo to;
  to.dir = dir;
  counts.start(to, games, false), counts.stop();
  EXPECT(site.take(0).empty() && counts.start_waits());  // the catalog being fetched may name both
  to.counts = "https://site.invalid/hit";
  counts.start(to, games, false), counts.stop();
  EXPECT(has(site.take(3), "?f=kites&kind=install&game=launcher&from=&to=2.7.0&") && counts.start_waits());  // the report still waits
  to.report = "https://site.invalid/report";
  counts.start(to, games, false), counts.stop();
  const std::string url = site.take(5);
  EXPECT(has(url, "https://site.invalid/report?r=2&f=kites&e=start&launcher=2.7.0&") && has(url, "&g=kite.1.1.0.000,glider.0.3.0.000"));
  EXPECT(!counts.start_waits());
  counts.start(to, games, true), counts.stop();
  EXPECT(site.take(0).empty());  // once
  // No catalog names an address by the end: nothing is sent, and nothing waits any longer.
  Counts none("kites", "2.7.0", {[] { return uint64_t{0}; }, [] { return report::Date{2026, 12, 24}; }}, site.send());
  none.own({"install", "launcher", "", "2.7.0", "none"});
  CountsTo nowhere;
  nowhere.dir = dir;
  none.start(nowhere, games, true), none.stop();
  EXPECT(site.take(0).empty() && !none.start_waits());
}

TEST(launcher_core_reports_follow_the_clock) {
  namespace fs = std::filesystem;
  const std::string dir = std::string(REKIT_TEST_TMP) + "/core_reports", moved = dir + "_moved";
  fs::create_directories(dir), fs::create_directories(moved);
  Site site;
  report::Date today{2026, 12, 31};  // a Thursday
  Counts counts("kites", "2.7.0", {[] { return uint64_t{0}; }, [&] { return today; }}, site.send());
  CountsTo to;
  to.report = "https://site.invalid/report", to.dir = dir;
  const auto play = [&](const char* key) { return counts.play(to, {key, "1.1.0"}), counts.stop(), site.take(5); };
  const std::string first = play("kite");
  EXPECT(flags_in(first) == "111" && has(first, "&e=play&") && has(first, "&g=kite.1.1.0.000"));
  EXPECT(flags_in(play("kite")) == "000");
  EXPECT(flags_in(play("glider")) == "111");  // each game's own date
  today = {2027, 1, 1};
  site.works = false;
  EXPECT(flags_in(play("kite")) == "101" && report::last_sent(dir, "game.kite") == "2026-12-31");  // not sent: not that day's first yet
  site.works = true;
  EXPECT(flags_in(play("kite")) == "101" && report::last_sent(dir, "game.kite") == "2027-01-01");
  // The data folder moved while the launcher is open: the dates go on in the new one.
  fs::copy_file(fs::path(dir) / report::kStateFile, fs::path(moved) / report::kStateFile, fs::copy_options::overwrite_existing);
  today = {2027, 1, 4}, to.dir = moved;
  EXPECT(flags_in(play("kite")) == "110" && report::last_sent(moved, "game.kite") == "2027-01-04" && report::last_sent(dir, "game.kite") == "2027-01-01");
  CountsTo check = to;
  check.check_run = true;
  counts.play(check, {"kite", "1.1.0"}), counts.play(to, {"kite", "1.1 beta"}), counts.stop();
  EXPECT(site.take(5).empty());  // a check run; a version that is no report value
  check.report_stand_in = "http://127.0.0.1:9/report", check.report.clear();
  counts.play(check, {"kite", "1.1.0"}), counts.stop();
  EXPECT(site.take(5).rfind("http://127.0.0.1:9/report?r=2&", 0) == 0);
}

TEST(launcher_core_counts_are_sent_beside_the_launcher) {
  Site site;
  site.held = true;
  Counts counts("kites", "2.7.0", {[] { return uint64_t{0}; }, [] { return report::Date{2026, 12, 24}; }}, site.send());
  CountsTo to;
  to.counts = "https://site.invalid/hit";
  counts.update(to, {"update", "kite", "1.0.0", "1.1.0", "github"});
  counts.update(to, {"update", "glider", "0.2.0", "0.3.0", "mirror"});  // comes back with the first still unanswered
  {
    std::lock_guard<std::mutex> lock(site.mu);
    EXPECT(site.asked.empty());
    site.held = false;
  }
  site.cv.notify_all();
  counts.stop();
  EXPECT(site.asked.size() == 2);  // stop() waited for both
}
