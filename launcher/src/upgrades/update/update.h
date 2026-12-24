#pragma once
// Ours, not the original's: the launcher's CHECK FOR UPDATES (docs/launcher.md, Updates; 2026-11-09, no
// signing). This part is the logic only: GitHub's releases list read, the newest package release picked, versions
// compared, what to say. The fetching (the system's curl) is the front end's (frontend/sdl/sdl_update.h).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "rekit/update.h"

namespace upgrades::update {

using Asset = rekit::ReleaseFile;  // assets[]: name, browser_download_url, size (the kit's, BT-95)
struct Release {
  std::string tag;    // tag_name: "v1.2.0"
  std::string notes;  // body: the release's notes (markdown)
  bool draft = false, prerelease = false;
  std::vector<Asset> assets;
  // The same release in the other home (2026-11-22: GitHub and its copy at git.owenmorgan.com): that home's
  // assets, tried by a download after `assets` fails. Empty when only one home has it (with_homes).
  std::vector<std::vector<Asset>> other_homes;
  // Whether its home's unsigned SHA256SUMS is taken (sources.json's unsigned_sums: GitHub's, from before signing);
  // a signed one (SHA256SUMS.sig) is taken from any home. `other_unsigned_sums` parallel to other_homes.
  bool unsigned_sums = false;
  std::vector<bool> other_unsigned_sums;
  std::string next;  // the catalog's "next" (BT-206, next_id), whose files have the new names; "" any other release
  bool first_home = false;  // `assets` are GitHub's (the list a download asks first); false: another home's (2.1.0, counts)
};

// A release's notes (2.2.0, WHAT'S NEW; whats_new.h).
struct Notes {
  std::string tag;   // "pm-v1.2.3", "v2.2.0"
  std::string text;  // its release's body (Markdown)
};

// GitHub's JSON for the releases list (an array of releases), read by the kit's rekit::parse_releases (BT-95): false
// with `error` when it is not one.
bool parse_releases(const std::string& json, std::vector<Release>* out, std::string* error);

// A package release's tag: a bare vX.Y.Z (pm-v*, v1.2.0-rc1 and the like are not); the kit's release_tag("v", tag).
bool package_tag(const std::string& tag);

// The newest package release: not a draft or a prerelease, the highest package_tag, holding the platform's bundle
// (platform_asset): a game's own release (mech3-re's MW3-alone downloads, 2026-11-21: each game released on its
// own repo, the launcher's bundle on mw3-re's) is never taken. Null when none.
enum class Platform { kWindows, kMac, kLinux };
const Release* newest_package(const std::vector<Release>& releases, Platform p);

// Two versions by their numbers part by part ("v1.2.0" < "v1.10.0"); a build between releases
// ("v1.0.5-264-gHASH-dirty") counts as the release it follows. <0, 0, >0; a version without numbers is lowest.
// Not the kit's compare_versions (BT-95): that reads after a tag's last "v" ("v1.2.0-dev" has none after it).
int compare_versions(const std::string& a, const std::string& b);
std::vector<long> numbers(const std::string& v);  // a version's: "v1.0.5-264-gHASH" gives 1, 0, 5

// The check's verdict, in words for the launcher's status line.
struct Verdict {
  enum Kind { kNewer, kUpToDate, kFailed } kind = kFailed;
  Release release;
  std::string words;
  std::string too_old;  // the words for a next one this system is too old for (BT-206); "" none
  std::vector<Notes> notes;  // every package release's notes, newest first (2.2.0: the UPDATE box's versions between)
};
// From what the fetch gave: `json` (empty when it failed, `fetch_error` saying why) against `current` (REKIT_LAUNCHER_VERSION).
Verdict judge(const std::string& current, const std::string& json, const std::string& fetch_error);
// (Both judges look for this platform's bundle; the forms with `p`, for checks, another platform's.)
// The same over several repos' lists (2026-11-21: the hub mw3-re and the game's own mech3-re, whichever has the
// newest package): every list that reads counts; failed only when none does, saying the first one's reason.
// Each repo is asked in both homes (2026-11-22): git.owenmorgan.com (Forgejo, a read-only copy of every family
// repo and its releases, synced from GitHub) and GitHub; the newest release on either wins, so one forgotten or
// gone leaves the other. `download_first` marks GitHub's answers: a release both have is downloaded from GitHub,
// the other home only when that fails.
struct Answer {
  std::string json, fetch_error;
  bool download_first = false;
  bool unsigned_sums = false;  // its releases' unsigned SHA256SUMS taken (Release::unsigned_sums)
};
Verdict judge(const std::string& current, const std::vector<Answer>& answers);
Verdict judge(const std::string& current, const std::vector<Answer>& answers, Platform p);

// Every answer's releases in one list (`first`: from a download_first answer, parallel). `read` counts the answers
// that read; `failed` is the first that did not, `parse_error` set when it answered but could not be read.
struct Homes {
  std::vector<Release> releases;
  std::vector<bool> first;
  int read = 0;
  const Answer* failed = nullptr;
  std::string parse_error;
};
Homes read_homes(const std::vector<Answer>& answers);
// `tag` as the homes have it: the release from the first home in download order (download_first ones, then the
// rest in the answers' order) that `usable` accepts, the others with that tag as its other_homes. Drafts and
// prereleases never count. A release with an empty tag when no home's is usable.
Release with_homes(const Homes& h, const std::string& tag, const std::function<bool(const Release&)>& usable);

// A release's notes (markdown) as plain lines for the launcher's screen: headings without their #, "- " and "* "
// items as "• ", **bold**, *italic* and `code` marks dropped, [text](url) as its text, blank runs as one.
std::vector<std::string> notes_lines(const std::string& markdown);

// The package each platform installs (docs/release.md, the packages' names): Windows' BattleTech-Launcher-Setup-<v>.exe,
// the Mac's BattleTech-Launcher-<v>-mac.dmg, Linux's BattleTech-Launcher-<v>-x86_64.AppImage; MW3-Rebuild-... before
// 2.3.0, taken when a release has no new name. The games' own downloads on the same release are other names, never taken.
// The catalog's "next" (Release::next, BT-206) has other names, which no released launcher looks for, taken whole:
// BattleTech-Launcher-<v>-windows-setup.exe, -windows.zip (a portable copy's), -mac-arm64.dmg, -mac-intel.dmg, -linux.AppImage.
Platform this_platform();
bool mac_arm64();  // Apple silicon, also from a program Rosetta runs; MW3_MAC_CPU (checks): "arm64" or "intel"
// This system's version as the catalog's "needs" names one: macOS' ("13.0"), Windows' ("10.0.19045"), Linux's glibc
// ("2.35"); "" unknown. MW3_SYSTEM_VERSION: checks.
std::string system_version();
enum class Fits { kYes, kTooOld, kUnknown };  // kUnknown: a side that isn't numbers and dots, never offered
Fits system_fits(const std::string& needs, const std::string& here);
std::string too_old_words(const std::string& version, const std::string& needs, const std::string& here, Platform p);
const Asset* platform_asset(const Release& r, Platform p);
// The Windows zip of the launcher's bundle (BattleTech-Launcher-<v>-win64.zip, MW3-Rebuild- before): what a portable copy updates from (2026-11-28,
// a copy unpacked from the zip, no Setup beside it: sdl_update.h portable_copy). Null when the release has none.
const Asset* portable_zip(const Release& r);
const char* platform_package_words(Platform p);  // "the Windows Setup", for the words when it is missing

// The kit's (rekit/update.h, BT-95): the SHA-256 SHA256SUMS gives a file.
using rekit::sums_line;

// The kit's rekit::swap_in (BT-95), a leftover .new or .old folder counted ours when it holds the family's Mac app
// program (Contents/MacOS/<program>). `kept`: where what the player put in the old app goes, "kept files" in it.
bool swap_in(const std::string& fresh, const std::string& target, std::string* error, const std::string& kept = "");

// The version as a player reads it: "1.2.0" from "v1.2.0".
std::string plain_version(const std::string& tag);

}  // namespace upgrades::update
