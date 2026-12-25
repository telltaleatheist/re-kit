// What was updated by itself since the player last looked (BT-266), in <data folder>/updated.txt, so it is still said after
// a restart. The launcher's own is under "": put down when it is prepared, and shown once that version is the one that runs.
// The data folder comes with each call, as it can be moved while the launcher is open.
#pragma once
#include <map>
#include <set>
#include <string>

namespace sdlfe::core {

class CameIn {
 public:
  static constexpr const char* kFile = "updated.txt";
  struct One {
    std::string from, to;
    bool seen = false;  // shown: out of the file, kept here until the launcher closes
  };
  using All = std::map<std::string, One>;
  const All& all(const std::string& dir);
  void add(const std::string& dir, const std::string& key, const std::string& from, const std::string& to);
  bool see(const std::string& dir, const std::string& key);  // true: write() has something to do
  void drop(const std::string& dir, const std::string& key);  // the player closed it
  // The file read again and written with what changed here: another launcher may have added its own.
  void write(const std::string& dir);

 private:
  static All read(const std::string& dir);
  All all_;
  std::set<std::string> added_;              // not in the file yet
  std::map<std::string, std::string> gone_;  // seen or dropped, not taken out of the file yet: the version it came to
  std::string from_;
  bool read_ = false;
};

}  // namespace sdlfe::core
