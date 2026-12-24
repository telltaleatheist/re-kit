// The player's data folder moved to another place (docs/plan-launcher-core.md, step 12): looked into, copied and checked
// by the kit (rekit/data_folder.h), and the old copy kept or removed, as the player says. One thread calls all of it.
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/installs.h"
#include "core/jobs.h"
#include "core/questions.h"
#include "rekit/data_folder.h"

namespace sdlfe::core {

struct DataFolder {
  std::string at, usual;  // where it is now; where it would be if it had never been moved
  std::string name;       // its game's
  bool running = false;   // a game that writes into it runs
  std::string stuck;      // the words when its program won't stop answering
};

struct DataMoved {
  int game = -1;
  std::string from, to, words;
};

struct DataMoveEvents {
  std::function<DataFolder(int game)> about;
  // What asks the game about its files is told to stop: the function, on the work's thread, returns once it has (false:
  // canceled). Null: nothing asks.
  std::function<std::function<bool(const own::ProgressFn&)>(int game)> files_will_change;
  std::function<void()> work_begins;
  std::function<void(int game, const own::Result&)> not_moved;  // everything is where it was
  // The folder is the new one from here on. `closing`: only what the next start needs is written, nothing said or asked.
  std::function<void(const DataMoved&, bool closing)> moved;
  std::function<void(const own::Result&)> removed;
  std::vector<std::string> missing() const;
};

class DataMove {
 public:
  DataMove(Games* games, Jobs* jobs, const rekit::data_folder::Game& data, DataMoveEvents events)
      : games_(games), jobs_(jobs), data_(data), on_(std::move(events)), missing_(on_.missing()) {}
  const std::vector<std::string>& missing() const { return missing_; }

  // Whether it can go there; what there is to ask the player first.
  std::optional<Refused> look(int game, const std::string& to, MoveData* question) const;
  std::optional<Refused> move(int game, const std::string& to);
  const std::string& old() const { return old_.from; }  // the last move's old copy, "" none
  std::optional<Refused> remove_old();                  // only what was copied, and only while the new one has all of it

 private:
  std::optional<Refused> unfit(int game) const;
  Games* games_;
  Jobs* jobs_;
  const rekit::data_folder::Game& data_;
  DataMoveEvents on_;
  std::vector<std::string> missing_;
  DataMoved old_;
  std::vector<std::string> copied_;
};

}  // namespace sdlfe::core
