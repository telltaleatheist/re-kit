// What the launcher asks the player (docs/plan-launcher-core.md, 1.1; plan-launcher-pages.md, 2.4): each question a type
// of its own, with what it was asked about. One is open at a time; `quit` alone comes over it. question_of gives any of
// them as the data every way of asking shows: today's screens, a page's dialog, a terminal.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "frontend/sdl/launcher_state.h"

namespace sdlfe::core {

// use_files: a copy of the game found (or picked), to be copied in.
struct UseFiles {
  std::string name, more;  // the find, and the line under it
  std::string words, into;
};
struct MoveData {
  std::string to;
  int files = 0;
  uint64_t bytes = 0, free = 0;
};
struct RemoveOldData {
  std::string moved, from;  // how the move ended; where the old copy is
};
// A release's file the player picked, with what its check found. `game`: whose page it was picked on, -1 none.
struct FilePicked {
  std::string path, sha256;
  int game = -1;
};
struct UncheckedFile {
  std::string words;
  FilePicked file;
};
// where: the folder an install goes into.
struct Where {
  enum What { kGame, kFromFile, kFiles };  // its newest release, a release's file the player picked, its original files
  What what = kGame;
  int game = -1;
  std::string folder;              // "" the usual one
  // Its words'.
  std::string name, version;       // kGame, kFromFile; kFiles: what the files are called
  std::string file;                // kFromFile: its name
  FilePicked picked;               // ... and the file
  std::string usual, usual_why;    // the usual folder, and why it isn't the one it would be
  std::string saves;               // what the family calls what the player keeps
  const std::string& goes_into() const { return folder.empty() ? usual : folder; }
};
struct NoMusic {
  std::string said;  // what came of the disc
};
// needs: the games this one needs that are not here.
struct Need {
  enum State { kAsking, kReady, kCannot };
  int game = -1;
  std::string name;
  State state = kAsking;  // its newest release: being asked for, there, not to be had now (`why`)
  std::string why;
};
struct Needs {
  int game = -1;
  std::string name;
  bool play = false;         // PLAY's way on: the game itself is here, only its needs are installed
  std::vector<int> missing;  // to install, in order
  std::string names;         // ... in words
  std::string cannot, why;   // the ones not to be had now, and the first one's reason
  std::string waits;         // the ones whose answer is still to come: ask again then
  std::string words;         // needs_words
  bool none() const { return missing.empty() && cannot.empty() && waits.empty(); }
};
Needs needs_of(int game, const std::string& name, bool play, const std::vector<Need>& lacking);
std::string needs_words(const Needs& n, const std::string& up_to);  // up_to: how much may be downloaded

// Not a question on a page (it is the error `graphics` there): what the computer lacks to draw a game. Today's screens
// show it as one.
struct Graphics {
  std::string game, words;
};

using Open = std::variant<std::monostate, UseFiles, MoveData, RemoveOldData, UncheckedFile, Where, NoMusic, Needs, Graphics>;

// Asked in a place of their own: before a start, on a game's page, over everything.
struct BeforePlay {
  std::vector<std::string> notes;
  std::string add;  // what ADD FROM MY DISC would bring; "" nothing is lacking
};
struct Uninstall {
  std::string name, folder;
  std::string files;              // its original files, "" none the launcher put there
  bool listed = false;            // a list says which files there are the game's
  std::string files_of;           // a game here that plays them too: they stay
  bool files_elsewhere = false;   // they are the player's own
  bool other_copy = false;        // a linked copy stays
  std::string saves, kept;        // what stays; what stays when its files go too
};
struct Quit {
  std::string words;
  bool by_itself = false;  // what is under way ends well without the launcher
};

// A line that names a folder, which a narrow screen shortens and never the words.
struct PathLine {
  std::string words, path;
};
std::vector<PathLine> lines_of(const Uninstall& u);

std::optional<state::Question> question_of(const Open& o);  // none: nothing is open
state::Question question_of(const BeforePlay& b);
state::Question question_of(const Uninstall& u);
state::Question question_of(const Quit& q);

// "A", "A and B", "A, B and C".
std::string and_list(const std::vector<std::string>& names);

}  // namespace sdlfe::core
