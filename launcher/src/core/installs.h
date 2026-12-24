// What changes a game on this computer, called by name (docs/plan-launcher-core.md, 1.1 and 2.2): install, update,
// uninstall, install_file, locate (a copy linked) and unlink. Each owns what it was asked with, by value, from the press
// to its job's end, so another press, question or games list changes nothing of it. The files themselves are written and
// removed by the code of sdl_games, given here as FileWork. One thread calls all of it.
#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/counts.h"
#include "core/games.h"
#include "core/jobs.h"
#include "core/newest.h"
#include "core/questions.h"
#include "frontend/sdl/game_setup.h"
#include "frontend/sdl/sdl_games.h"

namespace sdlfe::core {

// A release's file for a game's own update or its Setup, downloaded and checked; removed when `keep` goes.
struct Fetched {
  std::string path, words;  // path "": none, `words` why
  bool cancelled = false;
  std::vector<std::string> args;  // for its --update
  std::shared_ptr<void> keep;
};

// The functions that touch the player's files (sdl_games.h, game_setup.h), each as there. All must be set.
struct FileWork {
  using Game = upgrades::update::Game;
  using Release = upgrades::update::Release;
  using Args = std::vector<std::string>;
  using Done = games::Done;
  using Progress = games::Progress;
  std::function<Done(const std::string& root, Game, const Release&, const Progress&, const games::Meter*, bool folder)> install_release;
  // In the game's folder, once `may_put` says so: its files downloaded and checked by then, nothing put in place.
  std::function<Done(const std::string& root, Game, const Release&, const Progress&, const std::function<bool()>& may_put)> install_when;
  std::function<bool(const std::string& root, Game)> installed;  // a copy of the launcher's is there
  std::function<games::FileCheck(const std::string& file)> check_file;
  std::function<Done(const std::string& root, const std::function<std::string(Game)>& folder_of, const std::string& file, const std::string& sha256, const Progress&,
                     const std::string& stage_in)> install_file;
  std::function<Fetched(Game, const Release&, const Progress&, const games::Meter*, bool setup)> fetch_update_file;  // setup: its Setup's file
  std::function<Done(const std::string& bin, Game, const std::string& tag, const Args&, const Progress&, std::atomic<bool>* by_itself)> ask_update;
  std::function<Done(const Fetched&, Game, const std::string& tag, const std::string& bin, const games::SetupCopy&, const Progress&, std::atomic<bool>* by_itself)> run_setup;
  std::function<Done(const std::string& bin, Game, const Args&, const Progress&, std::atomic<bool>* by_itself)> ask_uninstall;
  std::function<bool(const std::string& root, Game, std::string* error)> uninstall;
  std::function<bool(const std::string& install, int* kept, std::string* why)> remove_game_files;
  std::function<bool(const std::string& install)> removable;  // marked as copied in by a setup of ours
  std::function<void(const std::string& folder)> drop_folder_if_bare;
  std::function<games::Moved(const std::string& folder, Game, const std::string& older, const games::Repoint&)> finish_move;
  std::function<std::string(const std::string& place, Game)> copy_dir;
  std::function<bool(const std::string& folder, Game, std::string* why)> can_place;
  std::function<bool(const std::string& bin)> program_running;
  std::function<std::string(const std::string& pick, Game)> program_of_pick;
  std::function<std::string(const std::string& program, Game)> identify;
  std::function<bool(const std::string& program)> launchers_own;
  std::vector<std::string> missing() const;  // the names of those not set
};

// Why an action did not start: the interface's name for it (plan-launcher-pages.md, 2.3), which pages rely on, and
// today's words, "" when today says nothing.
struct Refused {
  std::string code, words;
  bool good = false;  // no error: it comes by itself, or there is nothing to do
};
struct Started {
  int job = 0;  // its id; 0: none
  std::optional<Refused> refused;
  std::string held;  // no job yet: it begins when its game closes, in words
};

// A game as it is when an action starts, copied in.
struct About {
  upgrades::update::Game id{};
  std::string key, name;
  std::string root, place, games_root;  // the folder its copy is in; the one an install goes into, "" none; the older launchers' one
  bool in_place = false;                // the linked copy is in `place`
  games::SetupCopy setup;               // the linked copy is its own Setup's install, and the release has a Setup
  bool newer = false;                   // `release` is one to install or update to
  upgrades::update::Release release;
  std::vector<std::string> args;        // for its program: after --status, --update and --uninstall
  std::string stuck;                    // the words when its program won't stop answering
  std::string saves;                    // what the family calls what the player keeps
  games::Repoint repoint;
};

struct UninstallAsk {
  int game = -1;
  std::string files;  // its original files' folder, removed with it; "" they stay
};

// What the rest of the launcher is told and asked, each named for what it means. All must be set.
struct InstallEvents {
  std::function<About(int)> about;
  std::function<std::optional<std::string>(int)> running;  // while it runs, the name it was started by
  std::function<bool(int)> comes_by_itself;   // an update of it is under way in the background
  std::function<void(int)> answer_needed;     // what its program says of itself is needed now
  // The game's files are about to change (-1: any game's). What else changes them is told to stop; the function given
  // back, run on the job's thread, returns once it has (false: canceled meanwhile). Null: nothing does.
  std::function<std::function<bool(const own::ProgressFn&)>(int)> files_will_change;
  std::function<void(int, bool update)> work_begins;  // before the job starts
  std::function<void(const std::string& key, const std::string& value)> keep;  // a setting
  std::function<void(const std::string& key)> keep_entry;                      // its entry in the games list
  std::function<void(int)> look_again;        // its copies looked for again
  // An install's end, in this order: it ended; a newer list may be there; counted; the game is in; the rest goes on.
  std::function<void(const own::Result&)> install_ended;
  std::function<void()> list_may_be_newer;
  std::function<void(const Count&)> counted;
  std::function<void(const games::Done&, const std::optional<Where>&, bool from_file, bool closing)> game_is_in;
  std::function<bool(int)> new_game_goes_on;  // a first install: its original files next. False: nothing to do
  std::function<void(const own::Result&)> goes_on;
  std::function<void(const FilePicked&, const games::FileCheck&)> file_checked;
  std::function<void(int)> game_files_gone;   // removed with the game
  std::function<void(int, const own::Result&)> uninstall_ended;
  std::function<void(int, const std::string& version)> updated_by_itself;  // in the background, no work of the player's in its way
  std::vector<std::string> missing() const;
};

class Installs {
 public:
  Installs(Games* games, Jobs* jobs, FileWork files, InstallEvents events);
  // The functions never given, looked for once, here: none in a launcher. With one missing every action is refused
  // ("failed"), so that it is never met half way through one.
  const std::vector<std::string>& missing() const { return missing_; }

  // `placed`: the question's answer, its folder claimed already (games::claim_game_folder); none, the game's usual one.
  Started install(int game, const std::optional<Where>& placed);  // its newest release, in the folder it was given
  Started update(int game) { return install(game, std::nullopt); }  // where its copy is
  // The same in the background's line: downloaded at once, put in place when nothing has the game (Jobs::give). The
  // launcher's own copy, in its folder, alone. Its words are the log's.
  Started update_by_itself(int game);
  Started uninstall(const UninstallAsk& ask);
  Started check_file(const FilePicked& file);  // before install_file: InstallEvents::file_checked says how it is
  // `folders`: each game's own, by its place in the list, as the file says which game it is.
  Started install_file(const FilePicked& file, const std::optional<Where>& placed, const std::string& games_root, std::vector<std::string> folders);
  // A copy the player picked, linked; and let go of. No job: done at once, or refused ("not_this_game", "launchers_own").
  // "busy" while a job changes this game's files: looking at its copies then reads a half made one, and may finish an
  // older copy's move under the job.
  std::optional<Refused> locate(int game, const std::string& pick, std::string* version);
  std::optional<Refused> unlink(int game);

  // An UPDATE of a game that runs waits for it to close. It is forgotten when the game's program is gone by then, when
  // the game is uninstalled, another copy linked or its copy unlinked, and when the launcher quits.
  bool waits(int game) const { return waits_[game]; }
  void drop_waiting(int game, const char* why);
  enum Turn { kNotYet, kDropped, kNow };
  Turn turn(int game);  // of its waiting update, once the game has closed

  static constexpr int kAskEndMs = 6000;  // a stopped ask's program, given this long to end (run_program's own 5 s)

 private:
  struct Work {
    int game = -1;                      // -1: from a file, which says whose it is
    bool itself = false;                // the game's own (--update, its Setup): its linked copy updated in place, and read again
    std::string count, from, to;        // counted as "update", "install" (a DOWNLOAD) or "file"; "" not (the game counts itself); its tags
    std::optional<Where> placed;        // the folder it was given
    std::shared_ptr<games::Done> done;
  };
  void ended(const Job::Ended& e, const Work& w);
  bool changing(int game) const;  // by the job at work
  Ending hold(Job& job, int game) { return games_->hold(job.holds = game); }

  Games* games_;
  Jobs* jobs_;
  FileWork files_;
  InstallEvents on_;
  std::vector<std::string> missing_;
  PerGame<bool> waits_;
};

games::Meter meter(Job* j);  // the bytes and stages of its share of the one bar

}  // namespace sdlfe::core
