// The player's data folder moved, on real folders of the test's own (docs/plan-launcher-core.md, step 12). The copying
// itself is the kit's to test (data_folder_*).
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "check.h"
#include "core/data_move.h"

using namespace sdlfe::core;
namespace own = sdlfe::own;
namespace fs = std::filesystem;

namespace {
using Said = std::vector<std::string>;
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
struct World {
  Said heard;
  std::string dir, at, usual, to;
  bool running = false;
  std::function<bool(const own::ProgressFn&)> first;
  rekit::data_folder::Game data;
  Games games{[](const Question&, const std::atomic<bool>&) { return Answer{}; }};
  Jobs jobs{&games, [](int) {}, [](const Job&, const own::Result&) {}};
  DataMove move{&games, &jobs, data, events()};

  explicit World(const std::string& name) : dir((fs::path(REKIT_TEST_TMP) / name).string()) {
    std::error_code ec;
    fs::remove_all(dir, ec);
    at = usual = dir + "/usual", to = dir + "/drive";
    fs::create_directories(at + "/saves", ec), fs::create_directories(to, ec);
    for (int i = 0; i < 40; ++i) std::ofstream(at + "/saves/" + std::to_string(i)) << i;
  }
  ~World() {
    std::error_code ec;
    if (!check::failures) fs::remove_all(dir, ec);
  }
  DataMoveEvents events() {
    DataMoveEvents on;
    on.about = [this](int) { return DataFolder{at, usual, "The game", running, "Nothing was changed: it is still answering."}; };
    on.files_will_change = [this](int) { return first; };
    on.work_begins = [this] { heard.push_back("work"); };
    on.not_moved = [this](int, const own::Result& r) { heard.push_back(std::string(r.cancelled ? "stopped: " : "failed: ") + r.summary); };
    on.moved = [this](const DataMoved& m, bool closing) {
      if (m.from == at && m.to == to) heard.push_back(std::string("moved") + (closing ? " closing" : "") + (m.words == "Your data is now in " + to + "." ? "" : m.words));
      at = m.to;
    };
    on.removed = [this](const own::Result& r) { heard.push_back((r.ok ? "removed: " : "not removed: ") + r.summary); };
    return on;
  }
  void run() {
    for (int k = 0; k < 5000 && jobs.now(); ++k) jobs.finish(), nap(1);
  }
  Said take() { return std::exchange(heard, {}); }
};
}  // namespace

// There, then the old copy removed: only what was copied.
TEST(launcher_core_data_move_and_the_old_copy) {
  World w("data_move");
  MoveData q;
  EXPECT(w.move.missing().empty() && !w.move.look(0, w.to, &q) && q.to == w.to && q.files == 40 && q.bytes > 0 && q.free > q.bytes);
  EXPECT(w.move.remove_old()->code == "bad_input" && w.move.old().empty());
  EXPECT(!w.move.move(0, w.to) && w.jobs.changing(0) && w.move.move(0, w.to)->code == "busy");
  w.run();
  EXPECT((w.take() == Said{"work", "moved"}) && w.move.old() == w.usual && fs::exists(w.to + "/saves/39") && fs::exists(w.usual + "/saves/39"));
  EXPECT(rekit::data_folder::resolve(w.usual, w.data).dir == w.to && !w.jobs.changing(0));
  std::ofstream(w.usual + "/mine.txt") << "came later";
  EXPECT(!w.move.remove_old());
  w.run();
  EXPECT((w.take() == Said{"work", "removed: The old copy is removed."}) && !fs::exists(w.usual + "/saves") && fs::exists(w.usual + "/mine.txt"));
}

// Refused with a name before anything begins; stopped half way, everything is where it was.
TEST(launcher_core_data_move_refused_or_stopped) {
  World w("data_move_not");
  MoveData q;
  EXPECT(w.move.look(0, w.usual, &q)->code == "bad_input" && w.move.look(-1, w.to, &q)->code == "bad_input");
  const uint64_t none = 1000;
  rekit::data_folder::free_for_test() = &none;
  EXPECT(w.move.look(0, w.to, &q)->code == "disk_full");
  rekit::data_folder::free_for_test() = nullptr;
  w.running = true;
  EXPECT(w.move.look(0, w.to, &q)->code == "running" && w.move.move(0, w.to)->code == "running" && !w.jobs.now());
  w.running = false;
  // Told to stop while the game's own search is still ending: nothing was begun.
  std::atomic<bool> waits{false};
  w.first = [&](const own::ProgressFn& f) {
    waits = true;
    while (f(own::Progress{"Waiting", 0, ""})) nap(1);
    return false;
  };
  EXPECT(!w.move.move(0, w.to));
  while (!waits) nap(1);
  w.jobs.now()->stop(), w.run();
  EXPECT((w.take() == Said{"work", "stopped: Stopped. Nothing was changed."}) && fs::is_empty(w.to) && w.move.old().empty());
  EXPECT(rekit::data_folder::resolve(w.usual, w.data).dir == w.usual);
  // The launcher closes once it is done: what the next start needs is kept.
  w.first = nullptr;
  EXPECT(!w.move.move(0, w.to));
  while (!w.jobs.now()->done) nap(1);
  w.jobs.leave(), w.jobs.close();
  EXPECT((w.take() == Said{"work", "moved closing"}) && rekit::data_folder::resolve(w.usual, w.data).dir == w.to);
}

TEST(launcher_core_data_move_needs_all_its_functions) {
  World w("data_move_half");
  DataMoveEvents half = w.events();
  half.removed = nullptr;
  DataMove m(&w.games, &w.jobs, w.data, half);
  EXPECT((m.missing() == Said{"removed"}) && m.move(0, w.to)->code == "bad_input" && !w.jobs.now());
}

TEST(launcher_core_data_move_with_another_launcher) {
  World w("data_move_shared");
  Locks mine;
  EXPECT(mine.open(w.at));
  w.jobs.share(&mine, [](int) { return Jobs::Named{"oak", "Oak"}; });
  {
    Locks other;
    EXPECT(other.open(w.at));
    const auto no = w.move.move(0, w.to);
    EXPECT(no && no->code == "busy_elsewhere" && no->words == "Another launcher is open. Close it and try again." && !w.jobs.now());
    EXPECT(other.everything().refused);  // this one is open in it still
  }
  EXPECT(!w.move.move(0, w.to));
  Locks late;
  EXPECT(!late.open(w.usual, 0));  // one that starts while it goes on
  while (w.jobs.now()) {
    if (w.jobs.now()->done) mine.open(w.to);  // as the launcher does once it is moved
    w.jobs.finish(), nap(1);
  }
  EXPECT(w.move.old() == w.usual && fs::exists(w.to + "/saves/39") && !Locks().everything().refused);
  EXPECT(late.open(w.usual, 0) && w.move.remove_old()->code == "busy_elsewhere" && fs::exists(w.usual + "/saves/39"));
  EXPECT(late.open(w.to, 0) && !w.move.remove_old());
  w.run();
  EXPECT(!fs::exists(w.usual + "/saves"));
}
