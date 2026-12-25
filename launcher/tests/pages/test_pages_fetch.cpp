// Packages fetched by themselves: what is asked, when, and that a quit and the switch end it at once
// (docs/plan-launcher-pages.md, 3.2 and 3.5). The network is a table here; test_pages_addresses.cpp has the real curl.
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

#include "check.h"
#include "pages/fetch.h"
#include "pages_support.h"
#include "rekit/files.h"

using namespace pages_support;
using rekit::LauncherPages;
using rekit::pages::Fetch;

namespace {
struct Net {
  std::map<std::string, std::string> has;  // by address; "hold": it never answers
  std::mutex m;
  std::string asked;  // the last letters of the addresses, in order
  Fetch::Get get() {
    return [this](const std::string& url, int, uint64_t most, const std::atomic<bool>* stop, std::string* bytes, std::string* why) {
      { const std::lock_guard l(m); asked += url.back(); }
      const auto at = has.find(url);
      if (at == has.end()) return *why = "refused", false;
      while (at->second == "hold" && !*stop) std::this_thread::sleep_for(std::chrono::milliseconds(2));
      if (*stop) return *why = "not waited for", false;
      if (at->second.size() > most) return *why = "larger than it should be", false;
      return *bytes = at->second, true;
    };
  }
  std::string so_far() { const std::lock_guard l(m); return asked; }
};
LauncherPages at(LauncherPages e, const std::string& letters) {
  e.urls.clear();
  for (const char c : letters) e.urls.push_back(std::string("https://") + c + ".invalid/" + c);
  return e;
}
std::string url(char c) { return std::string("https://") + c + ".invalid/" + c; }
double seconds_of(const std::function<void()>& f) {
  const auto from = std::chrono::steady_clock::now();
  f();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
}
bool until(const std::function<bool()>& f) {
  for (int i = 0; i < 5000; ++i, std::this_thread::sleep_for(std::chrono::milliseconds(2)))
    if (f()) return true;
  return false;
}
// What the fetch under way comes to: "came", or its lines.
std::string ended(Fetch& f, uint64_t now = 0) {
  std::optional<Fetch::Ended> e;
  if (!until([&] { return (e = f.tick(now)).has_value(); })) return "nothing";
  std::string s;
  for (const std::string& l : e->lines) s += (s.empty() ? "" : "; ") + l;
  return e->came ? "came: " + s : s;
}
}  // namespace

TEST(launcher_pages_fetch_asks_the_addresses_in_order) {
  Place p("fetch_order");
  const std::string z = zip(page_json(14, "3.0.0")), other = zip(page_json(15, "3.0.0"));
  Net net;
  net.has = {{url('b'), other}, {url('c'), z}, {url('d'), z}};
  Keeper k(p.setup);
  k.order(), k.up(0);
  Fetch f(&k, true, net.get());
  EXPECT(!f.tick(0) && !f.asking());  // no list yet
  f.list({at(entry(14, "3.0.0", z), "abcd")});
  EXPECT(ended(f) == "came: pages 14 from a.invalid: refused; pages 14 from b.invalid: not the file the list names; pages 14 from c.invalid: in, for the next start");
  EXPECT(net.so_far() == "abc" && p.files() == "14" && k.state().waiting == 14 && f.offered() == 0);
  // Never a second time, and nothing is left held.
  f.list({at(entry(14, "3.0.0", z), "abcd")});
  EXPECT(!f.tick(~uint64_t{0}) && !f.asking() && net.so_far() == "abc" && p.put(16).empty());

  // One whose signature isn't good is no better at another address; one that is no good at all: the next best.
  Place q("fetch_next_best");
  Keeper l(q.setup);
  l.order(), l.up(0);
  const std::string bad = zip(page_json(18, "3.0.0"), {{"index.html", "\x01"}});
  net.asked.clear(), net.has = {{url('a'), z}, {url('e'), bad}, {url('f'), z}};
  Fetch g(&l, true, net.get());
  g.list({at(entry(14, "3.0.0", z, 2), "af")});
  EXPECT(ended(g).find("its signature is not good") != std::string::npos && net.so_far() == "a");
  net.asked.clear();
  g.list({at(entry(18, "3.0.0", bad), "e"), at(entry(14, "3.0.0", z), "f")});
  EXPECT(ended(g).rfind("came: pages 18 from e.invalid: ", 0) == 0 && net.so_far() == "ef" && q.files() == "14" && l.state().passed.size() == 1);
  // Kept, then damaged: fetched again by itself.
  Keeper next(q.setup);
  Fetch h(&next, true, net.get());
  EXPECT(said(next.order()) == "14 own13");
  h.list({at(entry(14, "3.0.0", z), "f")});
  EXPECT(!h.tick(0) && !h.asking());
  next.passed(0, "damaged", "its file can't be read");
  EXPECT(ended(h) == "came: pages 14 from f.invalid: in, for the next start" && q.files() == "14");
}

TEST(launcher_pages_fetch_leaves_the_network_alone_when_the_switch_is_off) {
  Place p("fetch_switch");
  const std::string z = zip(page_json(14, "3.0.0"));
  Net net;
  net.has = {{url('a'), "hold"}, {url('b'), z}};
  Keeper k(p.setup);
  k.order(), k.up(0);
  Fetch f(&k, false, net.get());
  EXPECT(!f.ask() && f.offered() == 0);
  f.list({at(entry(14, "3.0.0", z), "a")});
  EXPECT(!f.asking() && !f.tick(~uint64_t{0}) && !f.asking() && f.offered() == 14 && net.so_far().empty() && p.files().empty());
  // Turned on: fetched. Turned off again meanwhile: ended at once, and offered.
  f.by_itself(true);
  EXPECT(f.asking() && f.offered() == 0 && until([&] { return net.so_far() == "a"; }));
  EXPECT(seconds_of([&] { f.by_itself(false); }) < 1 && !f.asking() && f.offered() == 14);
  EXPECT(!f.tick(~uint64_t{0}) && !f.asking());
  // The player asks: it goes on with the switch off, also over the switch and a newer list.
  EXPECT(f.ask() && f.asking() && f.offered() == 0);
  f.by_itself(true), f.by_itself(false);
  EXPECT(f.asking());
  f.list({at(entry(14, "3.0.0", z), "b")});
  EXPECT(ended(f) == "came: pages 14 from b.invalid: in, for the next start" && f.offered() == 0 && !f.ask());
}

TEST(launcher_pages_fetch_tries_again_after_an_hour_and_stops_at_once) {
  Place p("fetch_again");
  const std::string z = zip(page_json(14, "3.0.0")), y = zip(page_json(15, "3.0.0"));
  Net net;
  Keeper k(p.setup);
  k.order(), k.up(0);
  Fetch f(&k, true, net.get());
  f.list({at(entry(14, "3.0.0", z), "ab")});
  EXPECT(ended(f, 1000) == "pages 14 from a.invalid: refused; pages 14 from b.invalid: refused");
  EXPECT(!f.tick(1000 + Fetch::kAgainMs - 1) && !f.asking() && net.so_far() == "ab");
  net.has = {{url('a'), "hold"}};
  EXPECT(!f.tick(1000 + Fetch::kAgainMs) && f.asking());
  EXPECT(until([&] { return net.so_far() == "aba"; }));
  // Stopped, as for a quit or a move: at once, the folder let go of, and a list that comes in now waits.
  EXPECT(seconds_of([&] { f.stop(); }) < 1 && !f.asking() && net.so_far() == "aba");
  net.has = {{url('c'), y}};
  f.list({at(entry(15, "3.0.0", y), "c")}), f.by_itself(false), f.by_itself(true);
  EXPECT(!f.ask() && !f.tick(~uint64_t{0}) && !f.asking() && net.so_far() == "aba");
  const fs::path there = p.root / "moved" / "pages";
  fs::create_directories(there.parent_path()), fs::rename(p.setup.dir, there);  // nothing in it is open
  k.move_to(there.string()), f.go_on();
  EXPECT(ended(f) == "came: pages 15 from c.invalid: in, for the next start" && fs::exists(there / "zephyr-pages-15.zip") && !fs::exists(p.setup.dir));
  // A newer list ends what the one before it began.
  net.has = {{url('a'), "hold"}, {url('d'), zip(page_json(17, "3.0.0"))}};
  f.list({at(entry(16, "3.0.0", z), "a")});
  EXPECT(until([&] { return net.so_far() == "abaca"; }));
  EXPECT(seconds_of([&] { f.list({at(entry(17, "3.0.0", net.has[url('d')]), "d")}); }) < 1);
  EXPECT(ended(f) == "came: pages 17 from d.invalid: in, for the next start");
}

TEST(launcher_pages_fetch_asks_for_nothing_it_could_not_keep) {
  Place p("fetch_no_place");
  const std::string z = zip(page_json(14, "3.0.0"));
  const auto e = at(entry(14, "3.0.0", z), "a");
  Net net;
  net.has = {{url('a'), z}};
  const auto fetched = [&](Place& at_place) {
    Keeper k(at_place.setup);
    k.order(), k.up(0);
    Fetch f(&k, true, net.get());
    f.list({e});
    return ended(f);
  };
  const uint64_t spare = std::exchange(rekit::space_spare(), uint64_t{1} << 62);
  EXPECT(fetched(p) == "pages 14: not fetched: no room on the disk");
  rekit::space_spare() = spare;
  Place q("fetch_nowhere");
  write((q.root / "data" / "pages").string(), "a file");
  EXPECT(fetched(q).rfind("pages 14: not fetched: the folder can't be written: ", 0) == 0);
  {  // two launchers: the second does without, and takes what the first has fetched
    Keeper first(p.setup), second(p.setup);
    EXPECT(said(second.order()) == "own13" && first.hold(e).empty());
    second.up(0);
    Fetch f(&second, true, net.get());
    f.list({e});
    EXPECT(ended(f) == "pages 14: not fetched: another launcher is at it" && net.so_far().empty());
    EXPECT(first.take(e, z).empty() && second.state().waiting == 0);
    first.let_go();
    EXPECT(!f.tick(Fetch::kAgainMs) && ended(f) == "came: " && net.so_far().empty() && second.state().waiting == 14);
  }
  EXPECT(start(p) == "14 own13");
}
