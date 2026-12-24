#pragma once
// The kit's own file list (DESIGN.md, The kit's own file list; BT-191), without its drawing: where it is, its rows, and
// what a press does. Every read of a disk is on a thread of its own that nothing waits for, so a drive that doesn't
// answer never holds the screen; one that never does is left behind.
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "rekit/places.h"

namespace rekit::sdl::detail {

struct ListRow {
  enum Kind { kPlace, kUse, kFolder, kFile } kind = kFolder;  // kUse: USE THIS FOLDER, the first row when one is picked
  std::string name;                                           // UTF-8
  std::filesystem::path path;
  uint64_t size = 0;  // a file's
  bool operator==(const ListRow&) const = default;
};

// Which files are shown: by the end of their name (".iso") or their whole name, in lower case; both empty: every file.
struct ListFilter {
  bool folders_only = false;  // a folder is picked: no files, and USE THIS FOLDER in each
  std::vector<std::string> endings, names;
};
bool shown(const ListFilter& f, const std::string& name);

// Checks: called on the reading thread before a folder is read, to stand in for a drive that doesn't answer.
inline std::function<void(const std::filesystem::path&)>& before_read() {
  static std::function<void(const std::filesystem::path&)> f;
  return f;
}

class FileList {
 public:
  using Clock = std::chrono::steady_clock;
  using Ask = std::function<std::vector<Place>(bool drives)>;
  // The list opened at its places, or where it last was with that kind of pick. `places`: list_places, or a check's.
  void open(const ListFilter& filter, Ask places = list_places);
  void close();  // its reads left behind
  // Called every frame; true when what is shown changed.
  bool tick(Clock::time_point now = Clock::now());

  const std::vector<ListRow>& rows() const { return rows_; }
  int at() const { return at_; }
  void move(int by);  // to the ends and no further
  void select(int row);
  // The row opened: a folder is gone into; a file or USE THIS FOLDER is the pick, true with it in `path`.
  bool press(std::filesystem::path* path);
  bool back();  // out of the folder; false: at the places, the list closes
  std::string where() const;  // the folder's path, "" at the places
  bool waiting() const { return reading_ || (levels_.empty() && asked_ && rows_.empty()); }  // nothing to show yet, or more to come
  // One sentence about the list itself: a folder that can't be opened, a drive taken out, one that doesn't answer.
  const std::string& says() const { return says_; }

 private:
  struct Read;
  struct Asked;
  struct Level {
    ListRow from;                     // the place or folder
    std::filesystem::path real;       // with its links followed, once read
    std::filesystem::path at;         // the row it was left on
    std::vector<ListRow> rows;
    bool whole = false;               // `rows` are all of it
  };
  void start(bool again);
  void ask_places();
  void show(std::vector<ListRow> rows);
  void show_places();
  void leave_drive(const std::string& says);
  bool take_read();
  ListFilter filter_;
  Ask ask_;
  std::vector<Place> places_;
  std::vector<Level> levels_;
  std::vector<ListRow> rows_;
  int at_ = 0;
  std::string says_;
  bool reading_ = false;  // the folder just gone into has not been read yet
  bool slow_said_ = false;
  std::shared_ptr<Read> read_;
  std::shared_ptr<Asked> asked_;
  Clock::time_point read_at_{}, places_at_{};
  Clock::duration took_{};
};

// A picked file still being copied or downloaded, waited for: until its size and time have stood still for `quiet` and
// (Windows) no program has it open for writing; one not touched for `old` isn't waited for at all. `go_on` is called
// with its size so far, false stops: then false. Gone or a folder: true at once, its look says what is wrong.
struct Settle {
  std::chrono::milliseconds quiet{3000}, old{10000}, held{30000};  // held: open for writing, yet nothing written
};
bool wait_settled(const std::filesystem::path& file, const std::function<bool(uint64_t size)>& go_on, const Settle& s = {});
// The files a pick is made of: itself, and beside a .cue the others of its name (the .bin).
std::vector<std::filesystem::path> picked_files(const std::filesystem::path& file);
// Its size and time as one text, to tell whether it changed ("": not there).
std::string stamp(const std::filesystem::path& file);

}  // namespace rekit::sdl::detail
