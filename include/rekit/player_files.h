#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <system_error>
#include <vector>

// The player's own files among a game's (BT-174, BT-193; DESIGN.md, The player's files): only what a list names as the
// game's is deleted; everything else stays where it is, or goes to "kept files".
namespace rekit {

inline constexpr const char* kKeptFolder = "kept files";
// In a game's `install`: the files there that are the player's, a path a line. Never in rebuild-files.sha256.
inline constexpr const char* kPlayerList = "rekit-player-files.txt";
// The original game's files on their way out, beside `install`: finished by finish_install_removals.
inline constexpr const char* kInstallGoing = ".install.removing";

// Checks: called before each change on disk here with what it is ("move", "remove", "folder", "write", "exchange") and
// its path; false makes that change fail, a throw stops there as a power cut would. None in use otherwise.
using DiskStep = bool (*)(const char* what, const std::string& path);
extern DiskStep disk_step;

namespace keep {

bool step(const char* what, const std::filesystem::path& p, std::error_code& ec);
bool there(const std::filesystem::path& p);  // a link counts, whatever it leads to
// Renamed, never over anything there (POSIX would replace a file).
bool move_to(const std::filesystem::path& from, const std::filesystem::path& to, std::error_code& ec);
bool remove_one(const std::filesystem::path& p, std::error_code& ec);  // a file, a link, an empty folder; true: not there now
bool make_folder(const std::filesystem::path& p, std::error_code& ec);
// `rel` as a list names it ('/' between folders); its case left out where the disk leaves it out. "": no list's name.
std::string folded(const std::filesystem::path& rel);
// A path for the log, whatever its name (Windows: one outside the code page has no narrow text).
std::string say(const std::filesystem::path& p);
// Every file and link under `d` and every folder (before what is in it), by its path from `d`; links not followed.
// False: a folder could not be read.
bool walk(const std::filesystem::path& d, std::vector<std::filesystem::path>* files, std::vector<std::filesystem::path>* folders,
          const std::filesystem::path& rel = {});
// The same file twice (or the same link).
bool same_file(const std::filesystem::path& a, const std::filesystem::path& b);
// Every regular file under `p` (or `p` itself, a file) by its relative path and SHA-256; links skipped.
std::map<std::string, std::string> tree_hashes(const std::filesystem::path& p);
// `from` (a file or a folder) copied whole to `to` (missing): beside it first, every file's SHA-256 checked against the
// original's, then renamed in. Nothing half-copied is left. False with why.
bool copy_checked(const std::filesystem::path& from, const std::filesystem::path& to, std::string* why);
inline constexpr const char* kCopying = ".rebuild-copy-";  // its name while it is copied
// A link at d/rel to something else in `d` (lists leave links out).
bool inner_link(const std::filesystem::path& d, const std::filesystem::path& rel);
// The app `rel` is in ("MechWarrior 3.app"), "" when none.
std::filesystem::path app_of(const std::filesystem::path& rel);
// Whether a Mac app's own files (`in`: a path from its Contents) name `in`: the few no seal lists, the program (`program`,
// in MacOS/) and what `seal`, the text of its _CodeSignature/CodeResources, names. A nested bundle is sealed whole.
bool sealed(const std::string& seal, const std::string& program, const std::filesystem::path& in);

// A place for `rel` in `dir`'s "kept files", free. An app's name loses its ".app": the Finder would hide what is in it.
std::filesystem::path kept_place(const std::filesystem::path& dir, const std::filesystem::path& rel);
// A file of the player's put at `at`, else at `kept`; copied and checked where it can't be moved (another disk). One
// already there and the same: the second goes. False: it stays where it is. `who` starts its line in the log.
bool give_back(const std::filesystem::path& from, const std::filesystem::path& at, const std::filesystem::path& kept, const std::string& who);

// The folder `d`, done with, taken away: each file that is not the game's (`own`) given back (`give`), then the game's
// deleted, those of `last` (paths in `d`: what tells whose the rest is) after everything else, so a stop or a failure
// anywhere goes on where it was. True: all gone.
bool drop(const std::filesystem::path& d, const std::function<bool(const std::filesystem::path&)>& own,
          const std::function<bool(const std::filesystem::path&)>& give, const std::vector<std::filesystem::path>& last);

// An old Mac app taken away (`d`: an .app folder, or one holding only its Contents), its program at `marker` in it:
// what its seal names is deleted, what else is in it goes to `kept`'s "kept files", under `name` ("MechWarrior 3.app").
// With no seal, what `now` (the copy in its place) has too is the game's. True: all gone.
bool drop_app(const std::filesystem::path& d, const std::string& marker, const std::filesystem::path& now, const std::filesystem::path& kept,
              const std::filesystem::path& name, const std::string& who);

// A replaced copy of the original game's files taken away: what its rebuild-files.sha256 names goes, unless it was
// changed since; the player's go back to their own places in `out`, the new copy, or to its "kept files" where that is
// taken. With no list only what is the same in the new copy goes, and the rest is kept. `marker`: the setup's own file
// at its top. True: all gone.
bool drop_old_install(const std::filesystem::path& d, const std::filesystem::path& out, const std::string& marker);

}  // namespace keep

// What of an `install` (the original game's files, copied by a setup) is the game's: `listed` false when it has no
// rebuild-files.sha256 that reads; `others`, every file it doesn't name, as text for the player. By name: a file changed
// since is found by remove_install, which reads them all. `marker` here and below: the setup's own file at its top.
struct InstallFiles {
  bool listed = false;
  std::vector<std::string> others;
};
InstallFiles install_files(const std::string& install, const std::string& marker);

// `install` removed at the player's word: renamed aside whole, then as drop_old_install, everything that isn't the
// game's (or was changed) into "kept files" beside it, counted in `kept`. Nothing happens to one with no list. False
// with `why`: it is still there, whole. A stop after the rename is finished by finish_install_removals (`dir`: the
// folder `install` was in).
bool remove_install(const std::string& install, const std::string& marker, int* kept, std::string* why);
void finish_install_removals(const std::string& dir, const std::string& marker);

}  // namespace rekit
