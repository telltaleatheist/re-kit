#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "rekit/cue_audio.h"  // CueOther

// Where a game is in whatever a player points setup at (from mw3-re): an
// installed copy (its folder or its program), the disc or its drive, a disc
// image (.iso, a Nero .nrg, or a .cue with its .bin tracks), or any of those inside
// archives at any depth. The kit knows no game: the recipe names its clue
// files and judges their bytes; the walk finds them, reading archives
// forward once and a disc image inside one only up to its clue.
namespace rekit {

// One way into the next container, from the picked path: an archive entry
// opened as an archive, or as a disc image (raw 2352-byte sectors or 2048), or
// (kDump, always last) the file a module's reader found the game in: a path
// under the picked folder, or an archive entry a consumer copies to a temporary
// file before reading it (a reader seeks).
struct Step {
  enum Kind { kArchive, kImage, kRawImage, kDump } kind = kArchive;
  std::string entry;     // the entry's path in the container before it
  int raw_offset = 16;   // kRawImage: the user data's place in a sector (MODE1 16, MODE2 24)
  uint64_t skip = 0;     // an .nrg's: the bytes before its data track, as sniffed (rekit/nrg.h)
};

// A recipe's verdict on a clue file's bytes.
struct Identity {
  std::string game;     // the recipe's name for what it is; "" when not the game
  std::string version;  // "" unknown
  int rank = 0;         // which wins when a source holds several (an install gets +1 over a disc)
  std::string why;      // when not the game, why (for the log)
};

// A file that shows where a game is.
struct Clue {
  enum Kind { kInstall, kDisc } kind = kInstall;
  // Relative to the game's folder, lower case, '/'-separated ("zbd/reader.zbd",
  // "data1.hdr"). A disc clue inside a disc image is looked for in the
  // image's top folder only, so its path has no '/'.
  std::string path;
  size_t limit = 8u << 20;  // read at most this many bytes of it
  std::function<Identity(const std::vector<uint8_t>& bytes)> judge;
};

struct Found;
struct SourceRules;

// A reader a module adds (rekit::ds::register_ds_dump): given a plain file on disk, it either finds the game in it (true,
// `out` filled, kind kDisc, on_disk) or says nothing (false). `refused`, when set, is a plain message for the player
// (an encrypted dump). The walk knows no format; the module owns it.
using SourceReader = std::function<bool(const std::string& path, const SourceRules& rules, Found* out, std::string* refused)>;

struct SourceRules {
  std::vector<SourceReader> readers;
  // File name endings (lower case, with the dot) that the readers read inside a picked folder's files and inside
  // archives. An archive entry with one is copied to a temporary file first (a reader seeks), after checking the free
  // space, offered to the readers and deleted, or kept while the game is found in it (Found::unpacked); a picked folder's files (and those in the folders under it, two deep) are
  // offered as they are. A dump picked itself is the only one looked at (Found::path the file, no steps). A module that adds a reader (register_ds_dump) names its endings here; no endings, no cost.
  std::vector<std::string> reader_extensions;
  std::string temp_dir;                // where an archive entry is copied; "" the system's temporary folder
  uint64_t temp_margin = 64ull << 20;  // free space that must be left after the copy
  std::function<uint64_t()> temp_random;  // the copy's random name part (a test's); null: std::random_device
  std::function<uint64_t()> temp_space;   // the free space there (a test's); null: the disk's
  std::function<bool()> temp_hold;       // asked before the copy is held (a test's: false, it can't be); null: held
  std::vector<Clue> clues;
  std::vector<std::string> programs;  // file names (lower case) whose pick means their folder ("mech3.exe")
};

// An archive's entry unpacked to a temporary file by the look (BT-238), so an install doesn't unpack it again. The file
// goes with the last Found holding it; one a crash left goes with clear_unpacked. Held (a lock; on Windows an open
// handle) so that no other program's clear_unpacked takes it. Read only: any number may read it at once.
class Unpacked {
 public:
  Unpacked() = default;
  ~Unpacked();
  Unpacked(const Unpacked&) = delete;
  Unpacked& operator=(const Unpacked&) = delete;
  const std::string& path() const { return path_; }

  struct Maker;  // the walk's own

 private:
  std::string path_;
  int held_ = -1;
};

// Removes what programs that crashed left of Unpacked in `temp_dir` ("" the system's temporary folder): files with the
// walk's names that nothing holds. The setup calls it as it starts (the screen and the served one, for a game with
// reader_extensions), and StartUpdateCheck at every start of a game, for the system's folder; a game with a temp_dir of
// its own or without that check calls it at its start. How many went.
int clear_unpacked(const std::string& temp_dir = {});

struct Found {
  enum Kind { kNothing, kInstall, kDisc } kind = kNothing;
  std::string game;            // the recipe's Identity::game
  int rank = 0;
  std::string path;            // what was picked
  std::vector<Step> steps;     // from it to the container holding the game
  std::string root;            // the game's folder in that container ("" its top, else ending '/')
  bool on_disk = false;        // the game is in a plain folder or image file: no archive to stream
  std::string version;
  std::string label;           // a disc image's volume label
  std::vector<std::string> audio;    // a cue's AUDIO tracks' entries (or files), in track order
  std::vector<int> audio_track;      // their track numbers
  std::vector<int64_t> audio_start;  // their INDEX 01, in bytes into their file (the pregap left out)
  std::vector<int64_t> audio_end;    // where each ends: the next track's start in the same file, or the sound's end; -1 the file's end
  std::vector<int> audio_order;      // the cue's word on their samples: 1 high byte first, 0 low; -1 a WAV's, never in doubt
  std::vector<CueOther> audio_other;  // its AUDIO tracks that aren't raw sound: never to be copied as samples (cue_copied, cue_left_words)
  std::string data_track;      // a cue's data track's entry (or file)
  int raw_offset = 16;         // the data track's sectors (2352: 16 or 24; 2048: 0)
  bool raw = false;
  std::string detail;          // what was read, for the log
  bool cancelled = false;      // the look was stopped (SourceProgress)
  std::string refused;         // a plain message for the player: a dump the kit may not read (encrypted), or no room to look inside an archive
  std::string reader;          // the module's reader that found it ("" the walk's own)
  // The last step's entry (kDump) as a plain file, ready to read or copy: an install takes it instead of unpacking the
  // archive again. Null when the find is no such entry, the disk had no room for it beside a copy of the same size
  // (SourceRules::temp_margin left over) or it could not be held: then the archive is read again, by `steps`.
  std::shared_ptr<const Unpacked> unpacked;
};

// The share of the picked file read so far (0..1, an archive's) and the
// entry being looked at; false stops the look (`cancelled` set).
using SourceProgress = std::function<bool(double fraction, const std::string& entry)>;

// What the player is told about a file a module reads when this game has not registered that module (a disc image on
// rekit_core without rekit_disc, a 3DS dump without rekit_3ds): Found::refused.
inline constexpr const char* kCantReadMessage = "This game can't read that kind of file.";

// Walks `path` (a folder, a file, an archive) for the rules' clues and gives
// the best-ranked find.
Found find_source(const std::string& path, const SourceRules& rules, const SourceProgress& progress = nullptr);

// `rel` ('/'-separated) under `dir` in any case, as it is on disk; "" when absent.
std::string any_case_path(const std::string& dir, const std::string& rel);

}  // namespace rekit
