#pragma once
#include <cstdint>
// What the setup screen and the served setup (setup_serve.h) do alike: the search, a look at a pick, the words.
#include <string>

#include "file_list.h"
#include "rekit/sdl/setup_screen.h"

namespace rekit::sdl::detail {

std::string what_to_pick(const Game& g);
// A size for a player: "625 MB", "1.4 MB", "332 KB" (1,000,000 bytes to the megabyte).
std::string megabytes(uint64_t bytes);
std::string find_sub(const Game& g);    // FIND THE GAME's second line
std::string find_words(const Game& g);  // the find screen's sentences
std::string own_words(const Game& g);   // USE MY OWN COPY's sentence
// Whether the recipe names a download of the game's files at all (whatever a catalog answers now).
bool offers_download(const Game& g);
std::string found_words(const Game& g, const Found& f);

// Whether the automatic search looks in Downloads (and on Windows and Linux the Desktop and Documents): only when it
// could find something there, a disc clue, known files an archive reader opens (BT-103) or the game's own endings.
bool looks_in_downloads(const Game& g);

// What the kit's own file list shows (Game::file_list): `folder` a folder is picked; `need` for another game's files.
ListFilter list_filter(const Game& g, bool folder, bool need);

// The automatic search: a copy found on this computer, or "".
// The remembered single file first (`user_folder`, own_file.h). `found`, when given: what the search saw in it, only when
// that holds an unpacked file (Found::unpacked), for the look that follows.
std::string search_copy(const Game& g, const std::string& program_dir, const std::string& user_folder = "", Found* found = nullptr);

// What a pick is looked at as: an image, an archive or a module's dump as it is; a folder as it is; any other file for its folder
// (`file` the file itself when the game's find hook may know it).
void pick_source(const Game& g, const std::string& path, std::string* source, std::string* file);

// The look itself: `found` set; ok when it is a copy of the game, else the summary says why not.
InstallResult look(const Game& g, const std::string& path, const std::string& file, Found* found, const ProgressFn& progress);

// The game's files for an install: `folder`/install for a picked game folder, else `default_out`.
std::string out_dir(const std::string& folder, const std::string& default_out);

// Where `found` is played from where it is (Game::in_place; the game's own copy, default_out, always), or "" when it
// is copied: always "" for a download's find (`downloaded`) or when the player picked `folder` to copy into.
std::string in_place_dir(const Game& g, const Found& found, const std::string& folder, const SetupOptions& o, bool downloaded = false);

// The one plain file `found` is ("" when it is anything else, or Game::file_in_place is off).
std::string single_file(const Game& g, const Found& found);
// What becomes of a pick, after found_words, for a game with file_in_place: `own` in_place_dir's answer. "" for others.
std::string file_words(const Game& g, const Found& found, const std::string& own);
// The files in use are now `dir`: a single file remembered (own_file.h), anything else forgets an earlier one. False and
// `why` when it can't be. Nothing without file_in_place.
bool settle_own_file(const Game& g, const std::string& dir, const SetupOptions& o, std::string* why);

// Installs `found` (the folder claimed for the game first when one was picked); a copy read in place (in_place_dir)
// is used as it is: nothing copied, claimed or recorded.
InstallResult install(const Game& g, const Found& found, const std::string& folder, const SetupOptions& o, const ProgressFn& progress,
                      bool downloaded = false);
// Another family game's install made from one of `lists`' sources, copied and checked into the install folder
// (`folder`/install, claimed first, else the default; rekit/shared_original.h), the game's rules asked of the copy.
// summary: "copied from <install>", or why not ("" when no other game holds them).
InstallResult shared_copy(const Game& g, const std::vector<SourceFiles>& lists, const std::string& folder,
                          const SetupOptions& o, const ProgressFn& progress);
// This game's own folders, never a source to copy from: the files in use, the user folder's install/, `out`.
std::vector<std::string> shared_exclude(const SetupOptions& o, const std::string& out);

}  // namespace rekit::sdl::detail
