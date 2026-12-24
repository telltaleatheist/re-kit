#pragma once
#include <string>

#include "rekit/status.h"

// A game that is one file (a console dump, a disc image) read where the player keeps it, never copied (BT-197; DESIGN.md,
// A single file read where it is). The kit's setup remembers it (Game::file_in_place, rekit/sdl/setup_screen.h); the
// game asks own_file at each start before it opens it, and in its --status.
//
// Kept in <user folder>/setup-kit-own-file.txt: its path, size and time, the SHA-256 of samples of it (own_file.cpp),
// and the drive it is on, so it is found again under another drive letter or mount name.
namespace rekit {

constexpr const char* kOwnFileName = "setup-kit-own-file.txt";

struct OwnFile {
  enum State {
    kNone,       // none remembered: the game's files are in its install folder, or not set up
    kReady,      // there, and the file the player picked: `path`
    kDriveAway,  // the drive it is on isn't there; ready again by itself once it is
    kGone,       // moved, renamed or deleted
    kReplaced,   // another file has its name, or it was changed
    kCantRead,   // there, but not readable (macOS's privacy settings, rights, a bad disk)
  } state = kNone;
  std::string path;   // where it is now, or was
  std::string words;  // not ready: what is wrong and what to do, for the player
};

// kStatus, for --status: a file with the remembered path, size and time is ready unopened, and nothing is written. kStart:
// its samples are always read, and a new path or time is remembered.
enum class OwnFileLook { kStart, kStatus };

// Only when it isn't at its path are the other drives looked at, which can wait on a slow one.
OwnFile own_file(const std::string& user_folder, OwnFileLook look = OwnFileLook::kStart);

// Fills the status's `files` for a remembered file: ready with `where` and `in_place`, or missing with a note that says
// where it was. kNone: left as it is.
void own_file_status(const OwnFile& f, Status* s);

// The setup's: `path` remembered in place of an earlier one (false and `why` when it can't be read or written down), or
// none any more. Neither touches a game file.
bool remember_own_file(const std::string& user_folder, const std::string& path, std::string* why);
void forget_own_file(const std::string& user_folder);
// The remembered path as it was written down, "" none; nothing is looked at.
std::string own_file_path(const std::string& user_folder);

}  // namespace rekit
