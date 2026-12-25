#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "rekit/sources.h"

// Where an old game may be installed (from mw3-re): its installer's registry
// values, its default folders, the usual hand-picked ones, the Wine, Proton
// and Lutris prefixes and the Mac's CrossOver and Whisky bottles, and the
// program's own folder. The recipe names its keys and folders; folders only
// come back, the caller checks which game each holds.
namespace rekit {

struct SearchHints {
  // Under HKLM\SOFTWARE (32- and 64-bit views) and the user's VirtualStore
  // copy: "<key>" "<value>", e.g. {"<Studio>\\<Game>\\1.0", "Program"}.
  struct RegistryValue {
    std::string key, value;
  };
  std::vector<RegistryValue> registry;
  // App Paths entries (the program's file name, "mech3.exe"): their "Path" and default values.
  std::vector<std::string> app_paths;
  // The installer's default folders, '/'-separated, under Program Files (and a prefix's), and the
  // system drive's top: "<Studio>/<Game>".
  std::vector<std::string> installer_folders;
  // Hand-picked places, under the system drive's top (a prefix's drive_c) and the home folder:
  // "Games/MechWarrior 3", "MW3".
  std::vector<std::string> other_folders;
  // A player's own drop-in: the folders one level inside the program's places (its folder, the one above,
  // beside the Mac's .app or Linux's AppImage), so "put your game's folder next to this program" works
  // whatever the folder is called. The caller still checks which game each holds.
  bool drop_in = true;
  // The files the game is known to come as, for the search of Downloads, the Desktop and Documents: a file name
  // (any case) or a size in bytes, either alone fits. `name` "" or `size` 0 is not used. With none given only disc
  // images (.iso .cue .bin .img .nrg) are looked at, which is cheap; an archive is looked at only when a known name or
  // size fits it.
  struct KnownFile {
    std::string name;
    uint64_t size = 0;
  };
  std::vector<KnownFile> known_files;
  // File name endings this game's own files have (any case, the dot may be left out: ".3ds"): a file with one is looked
  // at whatever its name and size, so name only files that are quick to judge. An archive's (".zip") would have every
  // archive there opened. None named: the search looks as it does without (BT-238).
  std::vector<std::string> endings;
  bool scan_downloads = true;  // search_copy's look in the home folder's Downloads, Desktop and Documents
  bool scan_drives = true;     // and in mounted disc drives
  // Also on USB drives, after those (Game::file_list turns it on). Never on the Mac: reading one makes macOS ask.
  bool scan_usb = false;
  // The Mac's one look in ~/Downloads (macOS asks the player once). false for a game that downloads its own files
  // when no copy is found: on the Mac it reads no protected folder at all. Windows and Linux ignore it.
  bool mac_downloads = true;
  // How long a place (Downloads, a USB drive) may take to read, its folders with it; then what was read is what is
  // judged, said on stderr. On the Mac from its opening on, as macOS may be asking the player.
  int place_ms = 5000;
};

// The folders in order, each once: the registry's, the installer's defaults,
// the hand-picked ones (on Linux and the Mac those of every Windows prefix
// found, then the home folder's), then the program's places: `program_dir`,
// the folder above it, beside the Mac's .app and the folder holding $APPIMAGE,
// each followed by its subfolders (drop_in, up to 200 a place: those with a name from the hints first, then by name).
// Windows-only parts are skipped elsewhere.
std::vector<std::string> install_candidates(const SearchHints& hints, const std::string& program_dir);

// Files that may be the game's, in the home folder's Downloads, Desktop and Documents (`home` "": the real ones, or
// under RE_KIT_TEST the folder REKIT_SEARCH_HOME names; on Windows the known folders, a Desktop or Documents moved
// to OneDrive too): each folder's own files and those of its
// folders one level down (every entry, no links, no hidden folders; hints.place_ms a place, BT-251). Those that fit a
// known file by name and size come first, then those by one of the two, then the rest; each in the places' order, by name. A file is named when its
// extension is a disc image's or an archive's (.zip .7z) and it fits `hints.known_files` by name or size (see there),
// or when it has one of `hints.endings`, from the directory's entry alone: nothing is opened. A .cue is named when a .bin beside it fits, and its .bin not
// again; a .bin alone is named as an image. Read-only. With `hints.scan_usb` and no `home` given, then the USB drives
// (usb_places, rekit/places.h), looked at the same way. On the Mac only Downloads, and only with
// `hints.mac_downloads`: macOS asks the player for each protected folder read, and one question is the most the
// search may cause (BT-103). The Desktop, Documents and the rest go through the picker (a folder picked is granted).
std::vector<std::string> download_candidates(const SearchHints& hints, const std::string& home = {});

// The first of download_candidates(hints) that `accept` takes (the caller's check of what the file holds), else "".
// Nothing is looked at without `hints.scan_downloads`, nor when every known file is an archive (.zip .7z), this
// build reads none and `hints.endings` names no other: on the Mac listing Downloads is what asks the player. A place `accept` throws on is skipped, said
// on stderr. For a game with its own search (Game::search), which skips the setup's look in Downloads (BT-103).
std::string find_download(const SearchHints& hints, const std::function<bool(const std::string&)>& accept);

// The disc drives with something in them, and on the Mac and Linux the mounted volumes (/Volumes, /media/$USER,
// /run/media/$USER, /media, /mnt; links skipped). REKIT_DISC_DRIVES names a folder whose subfolders stand in for them
// (checks). The caller checks which game each holds. On the Mac none unless REKIT_DISC_DRIVES is set: a removable
// volume under /Volumes makes macOS ask for access.
// Only the folders holding them are listed, each for `place_ms` at most: a drive itself is not asked here.
std::vector<std::string> disc_drive_candidates(int place_ms = 5000);

// The first of disc_drive_candidates() with `game` in it: its files (`rules`' clues) at its top, else in one of its
// folders, one level down ("" none). Each is asked by its own thread for `place_ms`, a disc (its file system, or a disc
// drive on Windows) four times that as it may have to spin up; one that doesn't answer by then is left behind, said on
// stderr (DESIGN.md, A drive that is huge or doesn't answer). `rules.readers` are not used: a drive's dumps aren't
// looked for.
std::string find_on_drives(const SourceRules& rules, const std::string& game, int place_ms = 5000);

// The first of `places` (install_candidates) that holds `game`. One that doesn't answer in `place_ms` is passed over, and
// with it the other folders beside it.
std::string find_in_places(const std::vector<std::string>& places, const SourceRules& rules, const std::string& game,
                           int place_ms = 5000);

// install_candidates, waited for four times `hints.place_ms` at most (then none).
std::vector<std::string> install_candidates_in_time(const SearchHints& hints, const std::string& program_dir);

// The folder an installer's value names: a folder, or a program's full path
// (InstallShield's App Paths default), quotes and spaces trimmed.
std::string install_of_program_value(std::string value);

}  // namespace rekit
