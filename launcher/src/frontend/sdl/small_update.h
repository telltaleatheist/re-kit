#pragma once
// Ours: an update without the Chromium that is here already (BT-206, docs/launcher-window.md, A small update). The signed
// catalog says of a whole package's file which small one there is, and two sums made from the whole one:
//   keeps   the sum of the list of Chromium's files (kList) a copy must have, and with it of every file in it
//   whole   the sum of the list of all its files as they are installed (tree_list); a Setup's and an AppImage's have none
// The small one is taken only when this copy's list has that sum and its files are the list's; what comes of joining is
// put in place only when it is the whole one. Anything else is a whole download, in the same try.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "rekit/update.h"

namespace sdlfe::small_update {

constexpr const char* kList = "chromium-files.txt";
constexpr const char* kJoined = "joined";  // the folder a join is made in, inside the download's

enum class Kind { kNone, kFolder, kSetup, kApp, kAppImage };
struct Copy {  // the launcher that runs
  Kind kind = Kind::kNone;
  std::filesystem::path files;    // the folder its files are in: the program's, the Mac's .app
  std::filesystem::path package;  // the AppImage
};

// Its list, "<sha256>  <path in the copy>" lines (an AppImage's: one, "<sha256>  <bytes>", of the part of it Chromium is).
struct List {
  std::string text;
  std::vector<std::pair<std::string, std::string>> files;  // path, sum
};
// The list in `copy` whose sum is `keeps`; false when it has none.
bool list_of(const Copy& copy, const std::string& keeps, List* out);

using Going = std::function<bool()>;  // asked between two files; false stops
// Chromium's files in `copy` against its list: "", or why they aren't all as they were, or that something else is there.
std::string wrong_with(const Copy& copy, const List& list, const Going& going);
uint64_t bytes_of(const Copy& copy, const List& list);

// The small package `file` and this copy's Chromium made into what `whole` holds, checked against it. `dir`: made in
// <dir>/joined. "", and `out` what to install: the whole AppImage, the whole app, or for a folder and a Setup the small
// file itself. Else why not, with nothing left in <dir>/joined.
std::string join(const Copy& copy, const List& list, const rekit::ReleaseFile& whole, const std::string& file, const std::filesystem::path& dir, const Going& going,
                 std::string* out);
void clear_joined(const std::filesystem::path& dir);

// "<sha256>  <path>" for each file in `folder`, "*" before the path of one that can be run (the Mac), and of `also`; in
// the paths' order. "" with a link in it.
std::string tree_list(const std::filesystem::path& folder, const std::vector<std::pair<std::string, std::string>>& also, bool modes);

// A portable copy's chromium-* folders but `own` (the one its window is in): an earlier version's, once this one runs.
// Only the files its list names and the window's own; a folder with anything else in it stays with that. Never a link.
void clear_other_chromium(const std::filesystem::path& folder, const std::string& own);

}  // namespace sdlfe::small_update
