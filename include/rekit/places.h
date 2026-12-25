#pragma once
#include <filesystem>
#include <string>
#include <vector>

// Where a player's own files may be, for the kit's own file list and the search of USB drives (DESIGN.md, The kit's own
// file list). Named from what the system says is there: nothing in a place is read here, so on the Mac no protected
// folder is touched and macOS asks nothing.
//
// REKIT_PLACES=<folder> (checks) stands in for all of it: its "home" and "downloads", and each folder in its "drives", a
// drive "plugged in" by making the folder. A test run (RE_KIT_TEST) without it has no places.
namespace rekit {

struct Place {
  std::string name;            // UTF-8, for the player: "Downloads", "STICK (E:)"
  std::filesystem::path path;
  bool drive = false;          // can go away while the list is open
  bool usb = false;            // a USB drive (the search's: usb_places)
};

// Home, Downloads, then the drives, USB ones first. With `drives` it may wait on one: called from a worker thread.
std::vector<Place> list_places(bool drives = true);

// The USB drives alone, for the search before anyone is asked. None on the Mac, where reading one makes macOS ask.
std::vector<std::string> usb_places();

// Checks: the mounts under /media, /run/media and /mnt that `mountinfo` (the text of /proc/self/mountinfo) names, the
// system's own (tmpfs, overlay) and those inside another left out; `usb` for those on a disk of this computer's
// (/dev/...), not a network's.
std::vector<Place> mounted_places(const std::string& mountinfo);

// `folder` is where `mountinfo` says a disc's file system (iso9660, udf, or an image a fuse program mounted) is mounted.
bool disc_mounted(const std::string& mountinfo, const std::string& folder);

}  // namespace rekit
