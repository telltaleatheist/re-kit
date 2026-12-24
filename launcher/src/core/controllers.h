// A game's buttons set up on a controller or the keyboard, called by name (docs/plan-launcher-core.md, 1.1): open and
// close, start one device, cancel. The game's program says which buttons it has (--controls, rekit/controls.h); the kit's
// Capture asks for each and what was pressed goes in the game's own settings file. Inputs come in by name: what a
// controller is, and its events, are the caller's. One thread calls it.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/installs.h"
#include "core/jobs.h"
#include "rekit/controls.h"

namespace sdlfe::core {

struct Controller {
  std::string guid, name;
  bool known = false;  // its buttons have names; else its layout is asked first
};

// What a game's program answered to --controls.
struct Recipe {
  enum How { kRead, kNoAnswer, kFailed } how = kFailed;  // kNoAnswer: not in its time, and ended
  rekit::Controls controls;
  std::string file, why;
};

// All must be set.
struct ControllersWork {
  std::function<Recipe(const std::string& bin, const std::atomic<bool>& stop)> recipe;  // on a thread of its own
  std::function<std::string(const std::string& path)> read;
  std::function<bool(const std::string& path, const std::string& text)> write;
  std::vector<std::string> missing() const;
};

struct ControllersGame {
  std::string key, name, bin;
  bool serves = false;  // its program answers --controls
  bool running = false;
};

// What the rest of the launcher is told and asked, each named for what it means. All must be set.
struct ControllersEvents {
  enum Learnt { kRefused, kStillUnknown, kKnown };
  enum End { kSaved, kNotSaved, kNoLayout, kStopped };  // kNoLayout: the controller stays unknown
  std::function<ControllersGame(int)> about;
  std::function<void(int, const rekit::Toml& settings)> opened;  // set_controllers is called from here
  std::function<void(int, const Refused&)> not_opened;
  std::function<void(int device)> starts;  // nothing is held on it yet
  // The nth controller's own buttons were asked: `mapping` makes it one that is known.
  std::function<Learnt(size_t n, const std::string& mapping)> learn;
  std::function<void()> asks;            // the next button, how far a held one is, or words about the last
  std::function<void(int device, End, const std::string& words)> ended;
  std::vector<std::string> missing() const;
};

class Controllers {
 public:
  Controllers(Jobs* jobs, ControllersWork work, ControllersEvents events);
  ~Controllers() { end(); }
  const std::vector<std::string>& missing() const { return missing_; }  // any, and every action is refused

  // too_old: its program doesn't answer this. busy: an update of it is being put in place. What comes of the asking is
  // told: opened, or not_opened (no_answer, failed).
  std::optional<Refused> open(int game);
  void close();  // left: one being set up is stopped, and a program still asked is told to stop

  // 0 the keyboard, n the nth controller. Refused: bad_input, running, busy (one is being set up).
  std::optional<Refused> start(int device);
  void cancel(const std::string& why);  // `why`: for the log

  // Inputs of the device being set up, by the names the settings file has.
  void input(const rekit::Input& in, bool down, uint64_t now);
  // One held is skipped once its time is up. The last one's skip is saved when it is let go: held on, its repeats would
  // press what comes on screen after.
  void tick(uint64_t now);
  void set_controllers(std::vector<Controller> c);

  void frame();  // what has answered is told
  void wait();   // for the answer, then told
  void leave();  // the launcher closes: everything asked is told to stop
  void end();    // and waited for
  bool at_work(int game) const;  // its program is asked now, given up or not: no update of it goes in meanwhile

  bool asking() const { return ask_ != nullptr; }  // its program, for its controls
  int game() const { return game_; }  // whose setup is open; -1 none
  const rekit::Toml& settings() const { return toml_; }
  const std::string& file() const { return file_; }
  size_t entries() const { return controls_.entries.size(); }
  const std::vector<Controller>& controllers() const { return pads_; }
  int device() const { return device_; }           // being set up; -1 none
  bool layout() const { return layout_; }          // an unknown controller's own buttons are asked first
  const rekit::Capture* capture() const { return cap_.get(); }
  const std::string& said() const { return said_; }  // of the last press
  bool said_bad() const { return said_bad_; }

 private:
  struct Ask {
    int game = -1;
    ControllersGame about;
    std::thread th;
    std::atomic<bool> stop{false}, done{false};
    Recipe got;
    ~Ask() {
      stop = true;
      if (th.joinable()) th.join();
    }
  };
  void drop_ask();
  void tell();
  void begin(int device);
  void after(const std::string& said);
  void step();
  void finish(ControllersEvents::End how, const std::string& words);

  Jobs* jobs_;
  ControllersWork work_;
  ControllersEvents on_;
  std::vector<std::string> missing_;
  std::unique_ptr<Ask> ask_;
  std::vector<std::unique_ptr<Ask>> given_up_;
  int game_ = -1;
  rekit::Controls controls_;
  rekit::Toml toml_;
  std::string file_;
  std::vector<Controller> pads_;
  std::unique_ptr<rekit::Capture> cap_;
  int device_ = -1;
  bool layout_ = false, said_bad_ = false;
  std::string said_, asked_;
};

}  // namespace sdlfe::core
