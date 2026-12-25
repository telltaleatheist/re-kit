// Installing, updating, uninstalling, a picked file and a linked copy, called by name with stand-ins for the file code
// (docs/plan-launcher-core.md, step 8): order, refusals, stops and what each action owns. What is then on the disk is the
// hub's to test, with the real file code.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "core/installs.h"
#include "rekit/folder_update.h"

using sdlfe::core::About;
using sdlfe::core::Answer;
using sdlfe::core::Fetched;
using sdlfe::core::FilePicked;
using sdlfe::core::FileWork;
using sdlfe::core::Game;
using sdlfe::core::Games;
using sdlfe::core::InstallEvents;
using sdlfe::core::Installs;
using sdlfe::core::Job;
using sdlfe::core::Jobs;
using sdlfe::core::PerGame;
using sdlfe::core::Question;
using sdlfe::core::LockGot;
using sdlfe::core::Locks;
using sdlfe::core::Refused;
using sdlfe::core::Started;
using sdlfe::core::Where;
using sdlfe::games::Done;
namespace own = sdlfe::own;
namespace games_ns = sdlfe::games;
namespace u = upgrades::update;

namespace {
using Said = std::vector<std::string>;
void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct World {
  Said did;    // by the file code, on the job's thread; read once the job is over
  Said heard;  // by the rest of the launcher
  std::atomic<bool> held{false}, at_it{false};  // the file code waits half way; it is there
  bool ok = true;                               // how it ends
  PerGame<About> games_now;
  std::atomic<bool> held_in{false}, putting{false}, gone{false}, outside{false};  // the background's files going in; a copy started elsewhere
  std::optional<std::string> runs;  // the name of a game that runs
  bool coming = false;    // an update of it in the background
  bool hands_over = false;  // a copy that updates itself leaves the rest to its helper
  bool stops_update = true, has_background = false;
  std::atomic<int> cancel_late{0};
  bool full = false;  // no room for a release's file
  Games games{[](const Question&, const std::atomic<bool>&) { return Answer(); }};
  Jobs jobs{&games, [](int) {}, [](const Job&, const own::Result&) {}};

  Done work(const std::string& what, u::Game g, const std::function<bool(double, const std::string&)>& progress) {
    did.push_back(what);
    Done d;
    d.game = g, at_it = true;
    do {
      if (!progress(0.5, "At it")) return d.cancelled = true, d.words = "Canceled.", d;
      nap(1);
    } while (held);
    d.ok = ok, d.words = ok ? "Done." : "Not done.";
    return d;
  }
  FileWork files() {
    FileWork w;
    w.install_release = [this](const std::string& root, u::Game g, const u::Release& r, const games_ns::Progress& p, const games_ns::Meter* m, bool folder, const std::function<bool()>& may_put) {
      if (m) {  // the player's
        Done d = work("install " + r.tag + " into " + root + (folder ? "" : " (games folder)"), g, p);
        if (d.ok && !may_put()) return d.ok = false, d.cancelled = true, d.words = "Not put in.", d;
        for (putting = true; held_in; nap(1)) {}
        return putting = false, d;
      }
      Done d = work("download " + r.tag, g, p);
      if (!d.ok) return d;
      if (!may_put()) return d.ok = false, d.cancelled = true, d.words = "Not put in.", d;
      did.push_back("put into " + root), putting = true;
      while (held_in) nap(1);
      return putting = false, d;
    };
    w.installed = [this](const std::string&, u::Game) { return !gone; };
    w.check_file = [this](const std::string& f) {
      did.push_back("check " + f);
      games_ns::FileCheck c;
      c.kind = games_ns::FileCheck::kMatches, c.sha256 = "sum of " + f, c.words = "it is the release's file";
      return c;
    };
    w.install_file = [this](const std::string& root, const std::function<std::string(u::Game)>& folder_of, const std::string& file, const std::string& sha,
                            const games_ns::Progress& p, const std::string& stage, const std::function<std::string(u::Game)>& may_put) {
      if (const std::string no = may_put(u::Game{1}); !no.empty()) {
        Done d;
        return d.words = no, d;
      }
      return work("file " + file + " (" + sha + ") into " + folder_of(u::Game{1}) + " by " + (stage.empty() ? root : stage), u::Game{1}, p);
    };
    w.fetch_update_file = [this](u::Game, const u::Release& r, const games_ns::Progress& p, const games_ns::Meter*, bool setup, const std::string& into) {
      did.push_back(std::string("fetch ") + (setup ? "setup " : "") + r.tag);
      Fetched f;
      if (full) EXPECT(into == "Family/In");
      if (full) return f.words = "No room. ", f.code = "disk_full", f;
      f.cancelled = !p(0.5, "Downloading"), f.path = "file", f.args = {"--from", "file"};
      return f;
    };
    w.ask_update = [this](const std::string& bin, u::Game g, const std::string& tag, const std::vector<std::string>& more, const games_ns::Progress& p, std::atomic<bool>* by_itself) {
      if (hands_over && by_itself) *by_itself = true;
      std::string all;
      for (const std::string& a : more) all += " " + a;
      return work(bin + " updates itself to " + tag + all, g, p);
    };
    w.run_setup = [this](const Fetched& f, u::Game g, const std::string& tag, const std::string&, const games_ns::SetupCopy& c, const games_ns::Progress& p, std::atomic<bool>*) {
      return work("setup " + f.path + " " + tag + " into " + c.dir, g, p);
    };
    w.ask_uninstall = [this](const std::string& bin, u::Game g, const std::vector<std::string>&, const games_ns::Progress& p, std::atomic<bool>*) {
      return work(bin + " removes itself", g, p);
    };
    w.uninstall = [this](const std::string& root, u::Game, std::string* error) {
      did.push_back("remove " + root), *error = "it is in use";
      return ok;
    };
    w.remove_game_files = [this](const std::string& dir, int*, std::string*) { return did.push_back("remove files " + dir), true; };
    w.removable = [](const std::string& dir) { return dir.find("theirs") == std::string::npos; };
    w.drop_folder_if_bare = [this](const std::string& dir) { did.push_back("tidy " + dir); };
    w.finish_move = [this](const std::string& folder, u::Game, const std::string& older, const games_ns::Repoint&) {
      did.push_back("move " + older + " into " + folder);
      return games_ns::Moved();
    };
    w.copy_dir = [](const std::string& place, u::Game) { return place; };
    w.can_place = [](const std::string& folder, u::Game, std::string* why) { return folder.find("theirs") == std::string::npos || (*why = "it holds other files", false); };
    w.program_running = [this](const std::string& bin) {
      if (cancel_late && (at_it || cancel_late == 2)) jobs.now()->stop();  // CANCEL just before the files go in
      return bin == "open" || outside;
    };
    w.program_of_pick = [](const std::string& pick, u::Game) { return pick; };
    w.identify = [](const std::string& program, u::Game) { return program == "letter" ? std::string() : std::string("k-v3.0.0"); };
    w.launchers_own = [](const std::string& program) { return program == "ours"; };
    return w;
  }
  InstallEvents events() {
    InstallEvents on;
    on.about = [this](int i) {
      About a = i < 0 ? About() : games_now[i];
      a.stuck = "stuck", a.saves = "saves", a.games_root = "games";
      return a;
    };
    on.running = [this](int) { return runs; };
    on.comes_by_itself = [this](int i) { return coming || jobs.updating(i); };
    on.answer_needed = [this](int i) { heard.push_back("asked " + std::to_string(i)), games.set_status(i, {}); };
    on.files_will_change = [this](int i) -> std::function<bool(const own::ProgressFn&)> {
      heard.push_back("files of " + std::to_string(i) + " will change");
      if (const auto bg = jobs.take(i)) return [bg](const own::ProgressFn& f) { return bg->end_first(f); };
      if (!has_background) return nullptr;
      return [this](const own::ProgressFn&) { return stops_update; };
    };
    on.work_begins = [this](int i, bool update) { heard.push_back((update ? "update of " : "install of ") + std::to_string(i) + " begins"); };
    on.keep = [this](const std::string& k, const std::string& v) { heard.push_back(k + "=" + v); };
    on.keep_entry = [this](const std::string& k) { heard.push_back("entry of " + k + " kept"); };
    on.look_again = [this](int i) { heard.push_back("look again at " + std::to_string(i)); };
    on.install_ended = [this](const own::Result& r) { heard.push_back("ended: " + r.summary); };
    on.list_may_be_newer = [this] { heard.push_back("list"); };
    on.counted = [this](const sdlfe::core::Count& c) { heard.push_back("count " + c.kind + " " + c.game + " " + c.from + ">" + c.to + " " + c.src); };
    on.game_is_in = [this](const Done& d, const std::optional<Where>& w, bool from_file, bool closing) {
      const int i = static_cast<int>(d.game);
      heard.push_back("in: " + std::to_string(i) + (w ? " at " + w->folder : "") + (from_file ? " from a file" : "") + (closing ? " closing" : ""));
      games.set_installed(i, {"", "k-v2.0.0", "", "", ""}, "new");
    };
    on.new_game_goes_on = [this](int i) { return heard.push_back("files of new " + std::to_string(i)), false; };
    on.goes_on = [this](const own::Result& r) { heard.push_back(r.ok ? "goes on" : "goes on after a failure"); };
    on.file_checked = [this](const FilePicked& f, const games_ns::FileCheck&) { heard.push_back("checked " + f.path + " for " + std::to_string(f.game) + ": " + f.sha256); };
    on.game_files_gone = [this](int i) { heard.push_back("game files of " + std::to_string(i) + " gone"); };
    on.uninstall_ended = [this](int i, const own::Result& r) { heard.push_back("uninstall of " + std::to_string(i) + ": " + r.summary); };
    on.ended_by_itself = [this](int i, bool ok, const std::string& from, const std::string& to, const own::Result& r) {
      heard.push_back(std::to_string(i) + (ok ? " is updated from " + from + " to " + to : " is not updated to " + to + ": " + r.summary + r.code));
    };
    return on;
  }
  Installs installs{&games, &jobs, files(), events()};

  World() {
    for (int i = 0; i < 2; ++i) {
      About& a = games_now[i];
      a.id = u::Game{i}, a.key = i ? "kite" : "otter", a.name = i ? "Kite" : "Otter";
      a.root = a.place = i ? "Family/Kite" : "Family/Otter", a.newer = true, a.release.tag = "k-v2.0.0";
      games.set_family(i, a.place, "");
    }
  }
  void have(int i, const std::string& bin, int update = 0, int uninstall = 0) {  // the launcher's copy, 1.0.0
    games.set_installed(i, {"", "k-v1.0.0", "", "", ""}, bin);
    rekit::Status s;
    s.update = update, s.uninstall = uninstall;
    games.set_status(i, s);
  }
  void link(int i, const std::string& bin, int update) {
    games.set_copies(i, {}, "", bin, "k-v1.0.0");
    rekit::Status s;
    s.update = update;
    games.set_status(i, s);
  }
  void half_way() {
    for (int k = 0; k < 5000 && !at_it; ++k) nap(1);
    EXPECT(at_it);
  }
  void finish() {
    if (!jobs.now() || !jobs.now()->cancel) held = false;  // a stopped one ends by itself
    for (int k = 0; k < 5000 && jobs.now(); ++k, nap(1)) jobs.finish();
    EXPECT(!jobs.now());
  }
  bool until(const std::function<bool()>& f, int ms = 5000) {  // the launcher's loop, for the background
    for (int k = 0; k < ms; ++k, nap(1)) {
      jobs.give([this](int) { return runs.has_value(); }, [](int) { return false; });
      if (f()) return true;
    }
    return false;
  }
  bool finish_bg() {
    return until([this] { return jobs.finish(Job::kBackground); });
  }
  void clear() { did.clear(), heard.clear(), at_it = false; }
};
Where to(int game, const std::string& folder) {
  Where w;
  w.game = game, w.folder = folder;
  return w;
}
std::string code(const Started& s) { return s.refused ? s.refused->code : s.job ? "started" : s.held.empty() ? "neither" : "held"; }
}  // namespace

TEST(launcher_core_installs_nothing_starts_with_a_function_missing) {
  World w;
  EXPECT(w.installs.missing().empty());
  FileWork files = w.files();
  InstallEvents on = w.events();
  files.uninstall = nullptr, on.counted = nullptr;
  Installs broken(&w.games, &w.jobs, files, on);
  EXPECT(broken.missing() == (Said{"uninstall", "counted"}));
  w.have(0, "otter"), w.link(1, "kite", 0);
  EXPECT(code(broken.install(0, {})) == "failed" && code(broken.update(0)) == "failed" && code(broken.uninstall({0, ""})) == "failed");
  EXPECT(code(broken.check_file({"f", "", -1})) == "failed" && code(broken.install_file({"f", "", -1}, {}, "games", {})) == "failed");
  EXPECT(broken.locate(0, "theirs", nullptr)->code == "failed" && broken.unlink(1)->code == "failed");
  EXPECT(!w.jobs.now() && w.did.empty() && w.heard.empty());
  EXPECT(FileWork().missing().size() == 19 && InstallEvents().missing().size() == 19);
}

// Everything an action was asked with is its own: the next question, another game and a new list change nothing of it.
TEST(launcher_core_installs_an_action_owns_what_it_was_asked_with) {
  World w;
  w.held = true;
  Where asked = to(0, "Drive/Otter");
  EXPECT(code(w.installs.install(0, asked)) == "started");
  w.half_way();
  asked = to(1, "Drive/Kite");                       // the other game asked about meanwhile
  EXPECT(code(w.installs.install(1, asked)) == "busy");
  w.games_now[0].release.tag = "k-v9.0.0", w.games_now[0].root = w.games_now[0].place = "Elsewhere";  // a new list
  w.games.set_family(0, "Elsewhere", "");
  w.finish();
  EXPECT(w.did == Said{"install k-v2.0.0 into Drive/Otter"});
  EXPECT(w.heard == (Said{"install of 0 begins", "ended: Done.", "list", "count install otter >2.0.0 mirror", "in: 0 at Drive/Otter", "files of new 0", "goes on"}));
  w.clear();
  EXPECT(code(w.installs.install(1, asked)) == "started");
  w.finish();
  EXPECT(w.did == Said{"install k-v2.0.0 into Drive/Kite"} && w.heard[4] == "in: 1 at Drive/Kite");
  // Another game's answer is not this one's.
  w.clear(), w.games_now[1].release.tag = "k-v3.0.0";
  EXPECT(code(w.installs.install(1, to(0, "Drive/Otter"))) == "started");
  w.finish();
  EXPECT(w.did == Said{"install k-v3.0.0 into Family/Kite"} && w.heard[4] == "in: 1");
}

TEST(launcher_core_installs_an_update_goes_the_copys_own_way) {
  World w;
  w.have(0, "otter");
  EXPECT(code(w.installs.update(0)) == "started");
  w.finish();
  EXPECT(w.did == Said{"install k-v2.0.0 into Family/Otter"});
  EXPECT(w.heard == (Said{"update of 0 begins", "ended: Done.", "list", "count update otter 1.0.0>2.0.0 mirror", "in: 0", "goes on"}));
  // One that updates itself counts itself, and is looked at again.
  w.clear(), w.have(0, "otter", 2), w.games_now[0].args = {"--with", "x"};
  w.installs.update(0), w.finish();
  EXPECT(w.did == (Said{"fetch k-v2.0.0", "otter updates itself to k-v2.0.0 --with x --from file"}));
  EXPECT(w.heard == (Said{"update of 0 begins", "ended: Done.", "list", "look again at 0", "goes on"}));
  // The launcher's own copy is handed over only to a game that takes those; a linked one to any that updates itself.
  w.clear(), w.have(0, "otter", 1), w.installs.update(0), w.finish();
  EXPECT(w.did == Said{"install k-v2.0.0 into Family/Otter"});
  w.clear(), w.link(1, "kite", 1), w.installs.update(1), w.finish();
  EXPECT(w.did.size() == 2 && w.did[1] == "kite updates itself to k-v2.0.0 --from file");
  // Its own Setup's copy: its new Setup.
  w.clear(), w.link(1, "kite", 0), w.games_now[1].setup.dir = "C:/Kite", w.installs.update(1), w.finish();
  EXPECT(w.did == (Said{"fetch setup k-v2.0.0", "setup file k-v2.0.0 into C:/Kite"}));
  // An older launcher's copy moves into the game's folder, and stays where it is when that can't take it.
  w.clear(), w.have(0, "otter"), w.games_now[0].root = "Old/Otter", w.installs.update(0), w.finish();
  EXPECT(w.did == (Said{"install k-v2.0.0 into Family/Otter", "move Old/Otter into Family/Otter"}));
  w.clear(), w.have(0, "otter"), w.games_now[0].place = "theirs", w.installs.update(0), w.finish();
  EXPECT(w.did == Said{"install k-v2.0.0 into Old/Otter"});
  // A copy put there by hand is never written over.
  w.clear(), w.link(1, "kite", 0), w.games_now[1].setup = {}, w.games_now[1].in_place = true, w.games_now[1].place = "theirs", w.installs.update(1), w.finish();
  EXPECT(w.did.empty() && w.heard[1].rfind("ended: Nothing was changed: the launcher didn't install this copy of Kite.", 0) == 0 && w.heard.size() == 3);
}

// No room for the file (BT-260): the game isn't asked to download it itself, no Setup runs, and the end has its name.
TEST(launcher_core_installs_without_room_go_no_further) {
  World w;
  w.full = true;
  w.link(1, "Family/In/kite", 1), w.installs.update(1), w.finish();
  EXPECT(w.did == Said{"fetch k-v2.0.0"} && w.heard == (Said{"update of 1 begins", "ended: No room. ", "look again at 1", "goes on after a failure"}));
  w.clear(), w.link(1, "Family/In/kite", 0), w.games_now[1].setup.dir = "C:/Kite", w.installs.update(1), w.finish();
  EXPECT(w.did == Said{"fetch setup k-v2.0.0"} && w.heard.size() == 4 && w.heard[1] == "ended: No room. ");
  World b;
  b.full = true, b.have(1, "Family/In/kite", 2), b.installs.update_by_itself(1);
  EXPECT(b.finish_bg() && b.did == Said{"fetch k-v2.0.0"} && b.heard == Said{"1 is not updated to 2.0.0: No room. disk_full"});
}

// BT-255: a CANCEL works until the files go in; from there they go in to the end, and none is offered.
TEST(launcher_core_installs_a_cancel_until_the_files_go_in) {
  World w;
  w.have(0, "otter"), w.held_in = true, w.installs.update(0);
  EXPECT(w.until([&] { return w.putting.load(); }) && w.jobs.now()->goes_in() && !w.jobs.now()->can_stop());
  w.jobs.now()->stop(), w.held_in = false, w.finish();
  EXPECT(w.heard.size() == 6 && w.heard[1] == "ended: Done." && w.heard[4] == "in: 0");
  World late;
  late.have(0, "otter"), late.cancel_late = 1, late.installs.update(0), late.finish();
  EXPECT(late.heard == (Said{"update of 0 begins", "ended: Canceled. Nothing was installed.", "goes on after a failure"}));
  World file;
  file.have(1, "kite"), file.cancel_late = 2, file.installs.install_file({"k.zip", "sum", 1}, {}, "games", {"Family/Otter", "Family/Kite"}), file.finish();
  EXPECT(file.did.empty() && file.heard.size() == 3 && file.heard[1] == "ended: Canceled. Nothing was installed.");
}

TEST(launcher_core_installs_an_update_waits_for_its_game_to_close) {
  World w;
  w.have(0, "."), w.runs = "Otter";  // "." is there
  const Started s = w.installs.update(0);
  EXPECT(code(s) == "held" && s.held == "Otter updates when it closes." && w.installs.waits(0) && !w.installs.waits(1));
  EXPECT(w.installs.turn(0) == Installs::kNotYet && w.installs.waits(0));
  w.runs.reset();
  EXPECT(w.installs.turn(0) == Installs::kNow && !w.installs.waits(0) && w.installs.turn(0) == Installs::kNotYet);
  w.runs = "", w.installs.update(0);  // one without a name runs all the same
  EXPECT(w.did.empty() && w.installs.waits(0) && w.installs.turn(0) == Installs::kNotYet);
  w.runs.reset(), w.installs.drop_waiting(0, "the test goes on");
  // Its program gone by then: dropped, never put back.
  w.have(0, "no/such/program"), w.runs = "Otter", w.installs.update(0), w.runs.reset();
  EXPECT(w.installs.turn(0) == Installs::kDropped && !w.installs.waits(0));
  // Another copy linked, its copy unlinked, the game uninstalled: dropped too.
  const auto wait = [&] {
    w.runs = "Otter", w.installs.update(0), w.runs.reset();
    EXPECT(w.installs.waits(0));
  };
  w.have(0, "otter"), wait();
  EXPECT(!w.installs.locate(0, "theirs", nullptr) && !w.installs.waits(0));
  w.link(0, "theirs", 0), wait();
  EXPECT(!w.installs.unlink(0) && !w.installs.waits(0));
  w.have(0, "otter"), wait(), w.ok = false, w.installs.uninstall({0, ""}), w.finish();
  EXPECT(w.installs.waits(0));  // it is still there
  w.ok = true, w.installs.uninstall({0, ""}), w.finish();
  EXPECT(!w.installs.waits(0));
  EXPECT(w.jobs.now() == nullptr);
}

TEST(launcher_core_installs_say_why_they_did_not_start) {
  World w;
  w.have(0, "otter"), w.coming = true;
  const Started s = w.installs.update(0);
  EXPECT(code(s) == "busy" && s.refused->words == "Otter is updating in the background." && s.refused->good && !w.installs.waits(0));
  w.coming = false, w.games_now[0].newer = false;
  EXPECT(code(w.installs.update(0)) == "no_release" && code(w.installs.install(-1, {})) == "bad_input");
  EXPECT(code(w.installs.uninstall({1, ""})) == "no_uninstaller" && code(w.installs.uninstall({-1, ""})) == "bad_input");
  EXPECT(code(w.installs.install_file({"", "", -1}, {}, "games", {})) == "bad_input");
  w.games_now[0].newer = true, w.held = true, w.installs.update(0), w.half_way();
  EXPECT(code(w.installs.uninstall({0, ""})) == "busy" && code(w.installs.install_file({"f", "", -1}, {}, "games", {})) == "busy");
  w.finish();
  EXPECT(w.did.size() == 1);
}

// While a job works: no other begins, and nothing looks at the copies of the game it changes.
TEST(launcher_core_installs_leave_a_game_at_work_alone) {
  World w;
  w.link(0, "theirs", 0), w.link(1, "theirs", 0);
  EXPECT(code(w.installs.check_file({"", "", 0})) == "bad_input" && !w.jobs.now());
  w.held = true, w.installs.update(0), w.half_way();
  const int job = w.jobs.now()->id;
  const Said heard = w.heard;
  const Started s = w.installs.check_file({"kite.zip", "", 1});
  EXPECT(code(s) == "busy" && !s.refused->words.empty());
  EXPECT(w.installs.locate(0, "theirs", nullptr)->code == "busy" && w.installs.unlink(0)->code == "busy");
  EXPECT(w.heard == heard && w.jobs.now() && w.jobs.now()->id == job && !w.jobs.now()->cancel);
  EXPECT(!w.installs.unlink(1) && !w.installs.locate(1, "theirs", nullptr));  // another game's
  w.finish();
  // A picked file may be any game's.
  w.clear(), w.held = true, w.installs.install_file({"f", "s", -1}, {}, "games", {"", "Family/Kite"}), w.half_way();
  EXPECT(w.installs.locate(0, "theirs", nullptr)->code == "busy" && w.installs.locate(1, "theirs", nullptr)->code == "busy");
  w.finish();
  // One only being checked is no game's.
  w.clear(), w.installs.check_file({"f", "", 1});
  EXPECT(!w.installs.locate(0, "theirs", nullptr));
  w.finish();
}

TEST(launcher_core_installs_stopped_half_way_go_no_further) {
  World w;
  const auto stop = [&] { w.half_way(), w.jobs.now()->stop(), w.finish(); };
  w.held = true, w.installs.install(0, to(0, "Drive/Otter")), stop();
  EXPECT(w.heard == (Said{"install of 0 begins", "ended: Canceled.", "goes on after a failure"}));
  w.clear(), w.have(0, "otter"), w.games_now[0].root = "Old/Otter", w.held = true, w.installs.update(0), stop();
  EXPECT(w.did == Said{"install k-v2.0.0 into Family/Otter"});  // the older copy is not moved
  EXPECT(w.heard == (Said{"update of 0 begins", "ended: Canceled.", "goes on after a failure"}));
  // A game that removes itself, with its files: they stay.
  w.clear(), w.have(0, "otter", 0, 1), w.held = true, w.installs.uninstall({0, "Family/Otter/install"}), stop();
  EXPECT(w.did == Said{"otter removes itself"});
  EXPECT(w.heard == (Said{"files of 0 will change", "look again at 0", "uninstall of 0: Nothing was removed: Canceled."}));
  // Canceled while its background update is being stopped: nothing touched.
  w.has_background = true, w.stops_update = false;
  w.clear(), w.have(0, "otter"), w.installs.uninstall({0, ""}), w.finish();
  EXPECT(w.did.empty() && w.heard.back() == "uninstall of 0: Canceled. Nothing was removed.");
  w.clear(), w.installs.install_file({"f", "s", -1}, {}, "games", {}), w.finish();
  EXPECT(w.did.empty() && w.heard == (Said{"files of -1 will change", "ended: Canceled. Nothing was installed.", "goes on after a failure"}));
}

TEST(launcher_core_installs_closing_keeps_what_was_done) {
  World w;
  w.held = true, w.installs.install(0, to(0, "Drive/Otter")), w.half_way();
  w.held = false;
  while (!w.jobs.now()->done) nap(1);
  w.jobs.close();
  EXPECT(w.heard == (Said{"install of 0 begins", "in: 0 at Drive/Otter closing"}));
  w.clear(), w.have(0, "otter"), w.installs.uninstall({0, "Family/Otter/install"});
  while (!w.jobs.now()->done) nap(1);
  w.jobs.close();
  EXPECT(w.heard == (Said{"files of 0 will change", "game files of 0 gone"}));
}

TEST(launcher_core_installs_uninstall_only_what_it_may) {
  World w;
  w.have(0, "otter"), w.installs.uninstall({0, "Family/Otter/install"}), w.finish();
  EXPECT(w.did == (Said{"remove Family/Otter", "remove files Family/Otter/install", "tidy Family/Otter"}));
  EXPECT(w.heard == (Said{"files of 0 will change", "game files of 0 gone", "look again at 0",
                          "uninstall of 0: Otter was uninstalled, with its game files. Your saves, settings and mods are kept."}));
  w.clear(), w.have(0, "otter"), w.installs.uninstall({0, "theirs/install"}), w.finish();
  EXPECT(w.did == Said{"remove Family/Otter"} && w.heard.back() == "uninstall of 0: The game was removed; its game files were left alone: theirs/install");
  w.clear(), w.have(0, "open"), w.installs.uninstall({0, ""}), w.finish();
  EXPECT(w.did.empty() && w.heard.back() == "uninstall of 0: Nothing was removed: Otter is running. Close it and try again.");
  w.clear(), w.ok = false, w.have(0, "otter"), w.installs.uninstall({0, "Family/Otter/install"}), w.finish();
  EXPECT(w.did == Said{"remove Family/Otter"} && w.heard.back() == "uninstall of 0: Nothing was removed: it is in use.");
}

TEST(launcher_core_installs_a_picked_file) {
  World w;
  w.installs.check_file({"kite.zip", "", 1}), w.finish();
  EXPECT(w.did == Said{"check kite.zip"} && w.heard == Said{"checked kite.zip for 1: sum of kite.zip"});
  w.clear(), w.installs.install_file({"kite.zip", "sum", 1}, to(1, "Drive/Kite"), "games", {"Family/Otter", "Family/Kite"}), w.finish();
  EXPECT(w.did == Said{"file kite.zip (sum) into Drive/Kite by Drive/Kite"});
  EXPECT(w.heard == (Said{"files of -1 will change", "ended: Done.", "list", "in: 1 at Drive/Kite from a file", "count install kite >2.0.0 none", "goes on"}));
  w.clear(), w.installs.install_file({"kite.zip", "sum", -1}, {}, "games", {"Family/Otter", "Family/Kite"}), w.finish();
  EXPECT(w.did == Said{"file kite.zip (sum) into Family/Kite by games"} && w.heard[3] == "in: 1 from a file");
}

TEST(launcher_core_installs_link_and_unlink) {
  World w;
  std::string version;
  EXPECT(w.installs.locate(0, "letter", &version)->code == "not_this_game" && w.installs.locate(0, "ours", &version)->code == "launchers_own");
  EXPECT(w.heard.empty() && version.empty() && w.installs.unlink(0)->code == "bad_input");
  EXPECT(!w.installs.locate(0, "theirs", &version) && version == "3.0.0");
  EXPECT(w.heard == (Said{"link_otter=theirs", "unlinked_otter=", "entry of otter kept", "look again at 0"}));
  w.clear(), w.link(0, "theirs", 0);
  EXPECT(!w.installs.unlink(0) && w.heard == (Said{"link_otter=", "unlinked_otter=theirs", "look again at 0"}));
  EXPECT(w.did.empty() && !w.jobs.now());
}

TEST(launcher_core_installs_an_update_by_itself) {
  World w;
  EXPECT(code(w.installs.update_by_itself(0)) == "no_release" && code(w.installs.update_by_itself(-1)) == "bad_input");  // not there
  w.have(0, "otter");
  EXPECT(code(w.installs.update_by_itself(0)) == "started" && code(w.installs.update_by_itself(1)) == "busy" && w.finish_bg());
  EXPECT(w.did == (Said{"download k-v2.0.0", "put into Family/Otter"}));
  EXPECT(w.heard == (Said{"in: 0", "count update otter 1.0.0>2.0.0 mirror", "0 is updated from 1.0.0 to 2.0.0"}));
  World a;  // a copy that takes updates itself does, once closed; it counts itself
  a.have(1, "kite", 2), a.outside = true;
  EXPECT(code(a.installs.update_by_itself(1)) == "started" && a.until([&] { return a.jobs.updating(1)->held.load(); }));
  EXPECT(a.did == Said{"fetch k-v2.0.0"} && code(a.installs.install(1, {})) == "busy");  // an UPDATE: it comes by itself
  a.outside = false;
  EXPECT(a.finish_bg() && a.did == (Said{"fetch k-v2.0.0", "kite updates itself to k-v2.0.0 --from file"}));
  EXPECT(a.heard == (Said{"look again at 1", "1 is updated from 1.0.0 to 2.0.0"}));
  World g;  // its game went meanwhile, or it failed: nothing is heard but by the log
  g.have(0, "otter"), g.gone = true, g.installs.update_by_itself(0);
  EXPECT(g.finish_bg() && g.did == Said{"download k-v2.0.0"} && g.heard.empty());
}

// LOCATE and UNLINK while the background's update of the same game only downloads: allowed. Once it has the game: refused.
TEST(launcher_core_installs_no_link_while_an_update_goes_in) {
  World w;
  w.have(0, "otter"), w.held = true, w.held_in = true;
  w.installs.update_by_itself(0), w.half_way();
  EXPECT(!w.installs.locate(0, "mine", nullptr));
  w.held = false;
  EXPECT(w.until([&] { return w.putting.load(); }));
  std::optional<sdlfe::core::Refused> no = w.installs.locate(0, "mine", nullptr);
  EXPECT(no && no->code == "busy" && !w.installs.locate(1, "mine", nullptr));
  w.link(1, "mine", 0);
  EXPECT(!w.installs.unlink(1));  // another game's
  w.held_in = false;
  EXPECT(w.finish_bg() && !w.installs.locate(0, "mine", nullptr));
}

// Work of the player's that took the background's update over, and then stopped: the update that went in all the same is
// looked at and counted.
TEST(launcher_core_installs_an_update_taken_over_that_went_in) {
  for (const bool cancel : {true, false}) {
    World w;
    w.have(0, "otter"), w.held_in = true, w.installs.update_by_itself(0);
    EXPECT(w.until([&] { return w.putting.load(); }));
    w.clear(), w.ok = false;
    FilePicked f;
    f.path = "k.zip", f.sha256 = "sum";
    EXPECT(code(w.installs.install_file(f, {}, "games", {"", ""})) == "started");
    if (cancel) w.jobs.now()->stop();
    nap(60);
    EXPECT(w.did.empty() && !w.jobs.now()->done);  // it waits for the files to be in
    w.held_in = false;
    w.finish();
    EXPECT(w.did.size() == (cancel ? 0u : 1u) && w.finish_bg());
    EXPECT(w.heard.size() >= 2 && w.heard[w.heard.size() - 2] == "look again at 0" && w.heard.back() == "count update otter 1.0.0>2.0.0 mirror");
  }
  World w;  // it never got to its files: nothing to look at
  w.have(0, "otter"), w.held = true, w.installs.update_by_itself(0), w.half_way();
  EXPECT(code(w.installs.uninstall({0, ""})) == "started");
  w.finish();
  EXPECT(w.finish_bg() && w.did == (Said{"download k-v2.0.0", "remove Family/Otter"}));
  EXPECT(w.heard.size() == 3 && w.heard[1] == "look again at 0" && w.heard[2].rfind("uninstall of 0: ", 0) == 0);  // the uninstall's own look, no other
}

// The same with a copy whose helper goes on without us once CANCEL ends the waiting.
TEST(launcher_core_installs_an_update_taken_over_that_its_helper_finishes) {
  World w;
  w.have(0, "otter", 2), w.held = true, w.hands_over = true, w.installs.update_by_itself(0);
  EXPECT(w.until([&] { return w.at_it.load(); }));
  FilePicked f;
  f.path = "k.zip";
  w.installs.install_file(f, {}, "games", {"", ""});
  w.jobs.now()->stop();
  w.finish();
  EXPECT(w.finish_bg() && w.heard.back() == "look again at 0");
}

// Another launcher on the same data folder (core/locks.h).
namespace {
struct Shared : World {
  std::string dir;
  Locks mine, other;
  explicit Shared(const char* name) : dir((std::filesystem::path(REKIT_TEST_TMP) / name).string()) {
    std::filesystem::remove_all(dir);
    EXPECT(mine.open(dir) && other.open(dir));
    jobs.share(&mine, [this](int i) { return Jobs::Named{games_now[i].key, games_now[i].name}; });
  }
};
const char kBusy[] = "Otter is being updated by another launcher. Try again when it has ended.";
const char kRuns[] = "Otter is running. Close it and try again.";
bool is(const std::optional<Refused>& no, const char* code, const std::string& words) { return no && no->code == code && no->words == words; }
}  // namespace

TEST(launcher_core_installs_another_launcher_has_the_game) {
  Shared w("core_installs_shared");
  w.have(0, "otter");
  {
    const LockGot theirs = w.other.change("otter", Locks::kUpdated);
    EXPECT(is(w.installs.install(0, {}).refused, "busy_elsewhere", kBusy) && is(w.installs.uninstall({0, ""}).refused, "busy_elsewhere", kBusy));
    EXPECT(is(w.jobs.elsewhere(0), "busy_elsewhere", kBusy) && !w.jobs.elsewhere(1) && !w.jobs.now());
    w.installs.install_file({"kite.zip", "sum", -1}, {}, "games", {"Family/Otter", "Family/Kite"}), w.finish();  // another game's
    EXPECT(w.did.size() == 1 && w.jobs.elsewhere(0));
  }
  {
    const LockGot theirs = w.other.play("otter");
    EXPECT(is(w.installs.install(0, {}).refused, "running", kRuns) && is(w.installs.uninstall({0, ""}).refused, "running", kRuns));
  }
  {
    const LockGot theirs = w.other.download("otter");
    EXPECT(is(w.installs.install(0, {}).refused, "busy_elsewhere", kBusy) && is(w.installs.update_by_itself(0).refused, "busy_elsewhere", kBusy));
  }
  w.clear();
  {  // the file says which game it is once it is unpacked
    const LockGot theirs = w.other.change("kite", Locks::kInstalled);
    w.installs.install_file({"kite.zip", "sum", -1}, {}, "games", {"Family/Otter", "Family/Kite"}), w.finish();
    EXPECT(w.did.empty() && w.heard.back() == "goes on after a failure");
    EXPECT(w.heard[1] == "ended: Nothing was installed: Kite is being installed by another launcher. Try again when it has ended.");
  }
  w.clear(), w.held = true;  // and it is ours the other way round, until its end has run
  EXPECT(w.installs.install(0, {}).job > 0);
  EXPECT(w.other.change("otter", Locks::kUpdated).doing == Locks::kUpdated && w.other.download("otter").refused);
  w.held = false, w.finish();
  EXPECT(w.did == Said{"install k-v2.0.0 into Family/Otter"} && w.other.change("otter", Locks::kUpdated).hold);
}

TEST(launcher_core_installs_a_background_update_waits_for_another_launcher) {
  Shared w("core_installs_waits");
  w.have(0, "otter");
  LockGot theirs = w.other.play("otter");
  EXPECT(w.installs.update_by_itself(0).job > 0);
  const auto turn = [&](const std::function<bool()>& done, int ms) {
    for (int k = 0; k < ms && !done(); ++k) w.jobs.give([](int) { return false; }, [](int) { return false; }), w.jobs.finish(Job::kBackground), nap(1);
    return done();
  };
  EXPECT(turn([&] { const Job* j = w.jobs.now(Job::kBackground); return j && j->held; }, 4000));
  EXPECT(!turn([&] { return w.did.size() > 1; }, 1500) && w.other.change("otter", Locks::kUpdated).hold);  // it runs there; and here nothing has it yet
  theirs = {};
  EXPECT(turn([&] { return !w.jobs.now(Job::kBackground); }, 8000));
  EXPECT(w.did == (Said{"download k-v2.0.0", "put into Family/Otter"}));
}

// A game that runs though no lock says so, and one with an update of its own: neither knows of any lock.
TEST(launcher_core_installs_leave_a_game_that_knows_no_locks) {
  Shared w("core_installs_no_locks");
  const std::string at = w.dir + "/Otter";
  std::filesystem::create_directories(at);
  w.games_now[0].root = w.games_now[0].place = at;
  w.have(0, "open"), w.installs.install(0, {}), w.finish();
  EXPECT(w.did.empty() && w.heard.back() == "goes on after a failure" && w.heard[1] == std::string("ended: Nothing was changed: ") + kRuns);
  w.clear(), w.have(0, "otter"), w.held = true, w.installs.install(0, {});
  while (!w.at_it) nap(1);
  w.outside = true, w.held = false, w.finish();  // started while its update came
  EXPECT(w.did.size() == 1 && w.heard[1] == std::string("ended: Nothing was changed: ") + kRuns);
  w.outside = false, w.clear();
  {
    bool busy = false;
    const auto own = rekit::FolderLock::take(at, &busy);
    EXPECT(own != nullptr);
    w.installs.install(0, {}), w.finish();
    EXPECT(w.did.size() == 1 && w.heard[1] == "ended: Nothing was changed: Otter is putting in an update of its own. Try again in a moment.");
    w.clear(), w.installs.uninstall({0, ""}), w.finish();
    EXPECT(w.did.empty() && w.heard.back() == "uninstall of 0: Nothing was removed: Otter is putting in an update of its own. Try again in a moment.");
  }
  const std::filesystem::path stage = std::filesystem::path(at) / rekit::kUpdateStage;
  std::filesystem::create_directories(stage), std::ofstream(stage / rekit::kUpdateJournal) << "one";
  w.clear(), w.installs.install(0, {}), w.finish();
  EXPECT(w.did.size() == 1 && w.heard[1] == "ended: Nothing was changed: Otter has an update of its own to finish. Try again.");
  std::filesystem::remove_all(stage);
  w.clear(), w.installs.install(0, {}), w.finish();
  EXPECT(w.heard[1] == "ended: Done." && !std::filesystem::exists(std::filesystem::path(at) / rekit::kUpdateLock));
}
