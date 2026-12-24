// The search for the player's own copy of a game's files, called by name (docs/plan-launcher-core.md, 1.1 and 1.3): open
// and close, search, pick, use one it found, install what it offers, add from a disc, convert the movies. One game at a
// time. The game's own program does all of it (`--setup`, rekit/status.h), given here as SetupWork. One thread calls it.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/installs.h"
#include "core/jobs.h"
#include "rekit/status.h"

namespace sdlfe::core {

// The functions that run a game's setup and claim a folder for it (sdl_games.h), each as there. All must be set.
struct SetupWork {
  using Message = rekit::SetupMessage;
  using Args = std::vector<std::string>;
  // `stop_seconds`: how long a stopped one has to end; 0 the usual time, as it may be half way through a file.
  std::function<bool(const std::string& bin, const Args&, int seconds, const std::function<bool(const Message&)>& progress, Message* out,
                     const std::function<void(const Message&)>& each, int stop_seconds)> setup;
  std::function<bool(const std::string& folder, upgrades::update::Game, std::string* error)> claim;
  std::function<void(const std::string& folder)> expect, keep, undo;
  std::vector<std::string> missing() const;
};

// A game as it is when it is asked, copied in.
struct FinderGame {
  upgrades::update::Game id{};
  std::string key, name, bin;
  std::string title;              // as an install of its files names it
  std::string place;              // the folder its program was put in, if the player was asked; its files go there too
  std::vector<std::string> args;  // for its program, after what it is asked
  // One of the first games: the launcher keeps where its files are (Here) and has the words of its search.
  bool older = false;
  bool serves = false, extras = false;  // its setup answers; it also lists its copies, adds from a disc and converts
  bool asked_again = false;             // older: its status is wanted after an install that failed too
  rekit::SetupMessage words;            // older: as --describe says them
  std::vector<std::string> lacks;       // what a disc could add to the files in use
  int describe_seconds = 0, search_seconds = 0;
};

// What the launcher itself knows of an older game's files, before its program searches.
struct Here {
  enum { kNothing, kLook, kList, kDone } what = kNothing;  // kLook: at `path`; kList: its copies; kDone: found and in use
  std::string path;
};

struct Copy {
  std::string path, version;
  bool in_use = false;
  std::vector<std::string> missing;
};

// What the rest of the launcher is told and asked, each named for what it means. All must be set.
struct FinderEvents {
  std::function<FinderGame(int)> about;
  std::function<Here(int)> here;    // older games alone
  std::function<bool()> make_room;  // the player's other work ends for this. False: it goes on, and this is refused
  std::function<void(int, bool play)> opened;
  std::function<void(int, const Refused&)> not_opened;
  std::function<void()> work_begins;  // a job of the search's has started
  std::function<void(int)> listed;    // its copies are in
  std::function<void(int)> nothing_found;
  std::function<void(int, const Refused&)> refused;  // the pick, or the install: `good` for one the player stopped
  std::function<void(int, const std::string& path, const std::string& words)> offered;  // to be copied in, or not
  std::function<void(int, const rekit::SetupMessage&, const std::string& words, bool play)> in_place;  // in use where it is
  // The ends below may come while the launcher closes (Job::Ended::closing), after a job that ended well.
  std::function<void(int, const Job::Ended&, bool play)> installed;
  std::function<void(int, const Job::Ended&, const std::vector<std::string>& lacked)> added;
  std::vector<std::string> missing() const;
};

class Finder {
 public:
  Finder(Jobs* jobs, SetupWork work, FinderEvents events);
  ~Finder() { end(); }
  const std::vector<std::string>& missing() const { return missing_; }  // as Installs': any, and every action is refused

  // `play`: the game starts once its files are in. A game that isn't an older one is asked for its words first.
  std::optional<Refused> open(int game, bool play);
  void set_game(int game);  // an older one's, whose words the launcher has: open at once, with nothing said
  // Left. What only looks is given up: its program is told to stop, its thread ends by itself and nothing follows it.
  // An install goes on, and nothing is started after it.
  void close();

  // Each needs a search that is open. A refusal is why nothing began; what comes of the rest is told (FinderEvents).
  // The game's own update being put in place: what has a job waits for it there; open, search and list are `busy`.
  std::optional<Refused> search();
  std::optional<Refused> pick(const std::string& path);
  std::optional<Refused> use(size_t copy);  // one of copies()
  std::optional<Refused> install();         // what was offered, into folder()
  std::optional<Refused> add(const std::string& source);
  std::optional<Refused> convert(int game, std::function<void(const Job::Ended&)> then);  // any game's, open or not
  std::optional<Refused> list();

  void frame();  // what has answered is told
  void wait();   // for what was asked, then told: the older screens, which have no picture of an open question
  void leave();  // the launcher closes: everything asked is told to stop
  void end();    // and waited for

  // `game`'s files are about to change: its search closes. The function, run on the work's thread, returns once every
  // program given up on it has ended (false: canceled meanwhile). Null: none runs.
  std::function<bool(const own::ProgressFn&)> ends_first(int game);

  // A program of its is asked now, given up or not: no update of it goes in meanwhile (Jobs::give).
  bool asking() const { return ask_ != nullptr; }  // its program, for its words, its search or its copies
  bool at_work(int game) const;

  int game() const { return game_; }  // whose search is open; -1 none
  const rekit::SetupMessage& words() const { return words_; }
  const std::vector<Copy>& copies() const { return copies_; }
  const std::optional<rekit::SetupMessage>& offered() const { return offered_; }
  const std::optional<Refused>& refused() const { return refused_; }
  bool searching() const;
  bool searched() const { return searched_; }  // since it was opened, and it has ended
  const std::string& folder() const { return folder_; }  // CHANGE FOLDER's; "" the usual one
  void set_folder(const std::string& dir) { folder_ = dir; }

  static constexpr int kAskStopSeconds = 5;  // one that is only asked

 private:
  struct Ask {  // on a thread of its own, its answer read once `done`
    int game = -1;
    std::thread th;
    std::atomic<bool> stop{false}, done{false};
    bool answered = false;
    rekit::SetupMessage said;
    std::vector<Copy> copies;
    std::function<void(const Ask&)> end;
    ~Ask() {
      stop = true;
      if (th.joinable()) th.join();
    }
  };
  std::optional<Refused> unfit(bool asked_right) const;
  void ask(int game, const FinderGame& g, SetupWork::Args args, int seconds, std::function<void(const Ask&)> end);
  std::optional<Refused> look(const FinderGame& g, const std::string& pick, bool searched);  // "" a search first
  // An older game's work, its steps shown as they come.
  std::optional<Refused> serve(Job::Kind kind, int game, const FinderGame& g, const std::string& title, SetupWork::Args args, const std::string& into,
                               std::function<void(const Job::Ended&, const rekit::SetupMessage&)> then);
  void looked(int game, const FinderGame& g, const std::string& pick, bool searched, const Job::Ended& e, const rekit::SetupMessage& said);
  void not_found(int game);
  void refuse(int game, Refused r);
  void drop_ask();
  void tell();
  using First = std::function<bool(const own::ProgressFn&)>;  // on the work's thread: false once canceled
  First given_up_end(int game);
  // Before a job runs the game's program: an update of it that is being put in place ends (never asked half
  // swapped). `changes`: this work changes its files, so what was given up on it ends too.
  First clear(int game, bool changes);

  Jobs* jobs_;
  SetupWork work_;
  FinderEvents on_;
  std::vector<std::string> missing_;
  int game_ = -1;
  int open_ = 0;  // counts every open and close: work begun in one says nothing in another
  bool play_ = false, searched_ = false;
  rekit::SetupMessage words_;
  std::vector<Copy> copies_;
  std::optional<rekit::SetupMessage> offered_;  // `where`: what its install is given
  std::optional<Refused> refused_;
  std::string folder_;
  std::shared_ptr<Ask> ask_;
  std::vector<std::shared_ptr<Ask>> given_up_;
};

}  // namespace sdlfe::core
