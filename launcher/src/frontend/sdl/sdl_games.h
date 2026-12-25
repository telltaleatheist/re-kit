#pragma once
// Ours: the launcher's games on demand, the doing part (docs/launcher.md, Games on demand; the logic is
// upgrades/update/games.h). Each game lives in a folder of the launcher's own under the games folder, unpacked
// from that game's package for this platform: Windows' zip, the Mac's disk image (its app copied out), Linux's
// AppImage (unpacked with its own --appimage-extract). A folder is replaced or removed only when it holds the
// launcher's record (rebuild-game.txt), and the games folder only holds what the launcher put there.
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "rekit/player_files.h"
#include "rekit/program_record.h"
#include "rekit/slow_watch.h"
#include "rekit/controls.h"
#include "rekit/status.h"
#include "upgrades/update/games.h"

namespace sdlfe::games {

namespace u = upgrades::update;

// Checks only (BT-174), null in the launcher: called before every change an install, an update, a mend or an uninstall
// makes in a game's folder ("move", "remove", "folder", "mark" and its path); false: that change fails.
inline rekit::DiskStep& disk_step = rekit::disk_step;

// The file MechWarrior 3's and Pirate's Moon's setups put at the top of an `install` they made.
inline constexpr const char* kInstallMark = "mw3-install.txt";  // MechWarrior 3's setup writes it; read here only

// The games folder: MW3_GAMES_DIR (checks), else per user: %LOCALAPPDATA%\BattleTech\games,
// ~/Library/Application Support/BattleTech/games, $XDG_DATA_HOME (~/.local/share)/BattleTech/games (
// 2026-11-22: the family's folder, no longer MicroProse/BattleTech). Empty for a check run (own::check_run) without
// MW3_GAMES_DIR, so a check never sees the player's games.
std::string root(bool check);

// The games folder of 1.3.x, <base>/MicroProse/BattleTech/games for `root`'s <base>/BattleTech/games: renamed to
// `root` once in a package (rekit::move_once), the saved paths in `cfg` that named it following, and the empty
// MicroProse/BattleTech left behind removed. Returns the folder to use: `root`, or the old one while it cannot be
// moved (a game running from it) or, in a development build, while it is the one with the games.
std::string root_moved(const std::string& root, const std::string& cfg);

// A game's program inside an unpacked package or an installed folder, wherever its package keeps it (Windows'
// <dir>/mw3.exe, the Mac's <dir>/<name>.app/Contents/MacOS/mw3, Linux's <dir>/squashfs-root/usr/bin/mw3); empty
// when it is not there.
std::string program_in(const std::string& dir, u::Game g);

// The game's folder L (2026-11-28, re-setup-kit's family folder; docs/launcher.md, The game's folder): where a copy
// the launcher installs goes, its program directly in it, as a Setup's or a dmg's copy. MW3_GAMES_DIR/<Game> in the
// checks, none for a check run without it, else rekit::family_root's (the recorded root, else the default; `why` its
// fallback) /<Game>.
std::string family_place(u::Game g, bool check, std::string* why = nullptr);
// The folder every <Game> above is in. Asks nothing of the catalog, so it is safe before one is in use (BT-176).
std::string family_folder(bool check, std::string* why = nullptr);
// A swap or a removal in g's folder L that a stop left part way, mended (only in a folder marked g's, or an older
// launcher's <folder>/<key>): the new copy whole when its record is in, else the old one back; leftovers of ours
// cleared. Only files the copy's own list names are deleted (BT-174; docs/launcher.md, The player's files).
void mend(const std::string& folder, u::Game g);
// The launcher's copy of g at `place` (a games folder, a game's folder L): `place` itself when it holds the
// launcher's record for g, else an older launcher's <place>/<key> when that does, else `place`.
std::string copy_dir(const std::string& place, u::Game g);
// Whether a copy of g can go into `folder` as L: missing or empty; or g's (its mark) holding the launcher's copy of
// g, or nothing but what stays with it (install/, music/, video/, an older launcher's <key>/, the kit's own files).
// False with why (a stranger named: a Setup's copy, someone's files, another game's).
bool can_place(const std::string& folder, u::Game g, std::string* why);

// After an install into `folder` (L): its parent recorded as the family root (battletech-root.txt, by "launcher")
// when rekit::may_record_run allows it; never in a check run.
void record_family_root(const std::string& folder, bool check);
// The launcher's older copy of g (`old`: an older launcher's <games>/<key> or <L>/<key>, put aside in L for the swap)
// once its copy in `folder` (L) is in place (2026-11-28: "remove the old one, transfer old saves over"): removed when
// L's program answers --status for g with its files ready, and only while `old` carries the launcher's record. Its data
// first (install/, music/, video/, anything its manifest doesn't list, or without one anything the new copy lacks)
// copied into L, each checked file by file (SHA-256), never only moved; one that can't be, or that L holds already
// otherwise, and `old` stays whole. The words say what was done or why not; tried again at the next start.
struct Moved {
  bool removed = false;
  std::string words, install_from, install_to;  // install_*: install/ carried (the game's install= to follow)
  std::vector<std::string> carried;
};
// `repoint(from, to)`: install/ carried, called before the older copy is removed (the game's install= follows).
using Repoint = std::function<void(const std::string& from, const std::string& to)>;
// No words: `old` is `folder` itself (by another name, where capitals don't count), nothing to do.
Moved finish_move(const std::string& folder, u::Game g, const std::string& old, const Repoint& repoint = nullptr);

// The game installed under `root` (copy_dir's): its record and program; false when there is none (or no program in it).
bool installed(const std::string& root, u::Game g, u::InstalledGame* record, std::string* program);
// Whether `folder` (L, or a games folder) holds the launcher's record for the game `key`, a stopped swap's included; by
// the key alone, for a game no catalog in use names yet (BT-176).
bool copy_of(const std::string& folder, const std::string& key);

// A program's version as its file holds it ("MW3-PROGRAM-VERSION:pm-v1.2.3"), read, never run. Empty when none.
std::string program_version(const std::string& bin);

// The game's repo's releases (MW3_GAMES_API: a URL with {repo} in it, file:// allowed, for checks), judged against
// the installed tag.
u::GameCheck check(u::Game g, const std::string& installed_tag);
// Every release's notes from the game's releases lists (BT-97: a page's WHAT'S NEW, when the catalog judged the game
// and an update waits): asked in both homes, newest first; empty when none answered.
std::vector<u::Notes> ask_notes(u::Game g);

using Progress = std::function<bool(double, const std::string&)>;  // the fraction, the words; false cancels
// A zip unpacked into `into`, its shared top folder left out, `into` made and marked as being filled (an earlier one
// of ours cleared first; anything else there refused): the launcher's own portable update (sdl_update.cpp).
bool unzip_staged(const std::string& zip, const std::string& into, std::string* error);
// That folder removed, only when it carries the mark (true when it is gone).
bool clear_staged(const std::string& dir);
// The launcher's one bar (2026-11-27, launcher_job.h): a download's bytes as they come, the end of its bytes (its check
// and the rest follow, said through Progress), and the start of the game's own setup. Any may be empty.
struct Meter {
  std::function<void(uint64_t got)> bytes;
  std::function<void()> ended, setup;
};
constexpr double kOriginalSetupFrom = 0.6;  // get_original's Progress: its setup's steps from here to 1
struct Done {
  bool ok = false, cancelled = false;
  std::string words, program;  // program: the installed game's, when ok
  std::string code;            // not ok: the interface's name for why (docs/plan-launcher-pages.md, 2.3); "": the words alone
  std::string where;           // get_original: the folder now holding the game's files, when ok
  std::string from;            // get_original: downloaded, from its source's note or host (BT-112); "" another way
  u::Game game{};  // the first known game
  bool github = false;  // install_release, ok: its package came from GitHub, not another home (2.1.0, counts)
  Moved moved;          // the launcher's work: an older copy's finish_move after an install into L
};

// INSTALL and UPDATE: the release's file for this platform and its SHA256SUMS downloaded, the file checked
// against its line (nothing installed without it), unpacked, and put in place of the game's folder.
// `folder`: `root` is the game's folder L (2026-11-28): the program directly in it, the swap inside it (what stays
// never moves); else an older launcher's games folder, the copy in <root>/<key>.
// `may_put` (BT-136, the background update): asked once the release is unpacked and recorded, just before it is put in
// place; it may wait (for the game to close). False: nothing put in place, the unpacked copy removed.
Done install_release(const std::string& root, u::Game g, const u::Release& r, const Progress& progress, const Meter* meter = nullptr,
                     bool folder = false, const std::function<bool()>& may_put = nullptr);

// INSTALL FROM FILE: what a SHA256SUMS beside the file says of it.
struct FileCheck {
  enum Kind { kMatches, kNoSums, kMismatch } kind = kNoSums;
  std::string sha256, words;
};
FileCheck check_file(const std::string& file);
// The file unpacked; which game it is found from the program inside (one game's package, not the full one), then
// put in place of that game's folder: `folder_of(g)`'s L (2026-11-28), unpacked in `root` and moved there; `root`'s
// <key> only for an older launcher's copy there while L can't take it (or when folder_of names none). `sha256` is the
// file's (check_file's).
// `may_put`: asked once the game is known, before any of its folder is touched: why it can't be now, "" it can.
// `stage_in`: the folder it is unpacked in when not `root` (BT-117: the picked folder, so the move stays on one disk).
Done install_file(const std::string& root, const std::function<std::string(u::Game)>& folder_of, const std::string& file,
                  const std::string& sha256, const Progress& progress, const std::string& stage_in = "",
                  const std::function<std::string(u::Game)>& may_put = {});

// The player's own folder for a game (2026-11-22: "everything can be installed in the same location the user
// picks"): its program (installed under it as under the games folder) and its game files (install/); pilots, saves,
// settings and mods stay in the user folder. A picked folder is the game's when it is empty or already carries this
// game's mark (rebuild-game-folder.txt), else a folder named for the game inside it ("MechWarrior 3", "Pirate's Moon",
// "MechWarrior 1 Remake"), so a drive's top or someone's folder is never filled loose.
std::string game_folder_in(const std::string& picked, u::Game g);
// The game's folder name ("MechWarrior 3", "Pirate's Moon", "Revenge Rebuild"), as the kit's family folder and every
// Setup name it: its catalog "folder", else its catalog name made safe.
std::string game_folder_name(u::Game g);
// `name` as Windows can hold it, the same on every system: a ':' is " -", another character it refuses a '-', dots and
// spaces at the end dropped ("MechWarrior 3: Pirate's Moon" is "MechWarrior 3 - Pirate's Moon").
std::string folder_safe(const std::string& name);
// g's folders directly in `root`: those whose `file` (the game's mark, a program's record) says game=<g's key>, the one
// named game_folder_name first, the others by name. A game renamed in the catalog is found by it (BT-204).
std::vector<std::string> folders_with(const std::string& root, const char* file, u::Game g);
// g's folder in `root`: the marked one holding the launcher's newest copy; none, the first marked one a copy can go in;
// none, <root>/<game_folder_name>. So a copy in a folder of an earlier name is used and updated where it is.
std::string place_in(const std::string& root, u::Game g);
// The folder made the game's before anything goes in: created when missing, marked as the launcher's games folder
// (its program can go in) and as this game's. One holding anything else without the marks is never written to.
bool claim_game_folder(const std::string& dir, u::Game g, std::string* error);
// An install that stops takes its folder's marks away with it (BT-227), whoever wrote them, the launcher or the game's
// own setup: only in a folder that was empty or missing when claim_game_folder or expect_claim saw it, and only while it
// holds nothing else. A missing one goes itself. keep_claim: installed, so they stay.
void expect_claim(const std::string& dir);
void undo_claim(const std::string& dir);
void keep_claim(const std::string& dir);

// A kit game's answer to `bin --status` (re-setup-kit's launcher contract: one JSON object, exit 0, nothing on
// screen; MechWarrior 1 Rebuild first): false when it did not answer in time or its answer is not one.
// more: after --status. False with `why` (for the log: "no answer in 10 s", "exited 1: ...") when it gave none.
bool kit_status(const std::string& bin, rekit::Status* out, const std::vector<std::string>& more = {}, int seconds = 10,
                std::string* why = nullptr, const std::atomic<bool>* stop = nullptr, std::function<void()>* see_out = nullptr);  // run_program's
// A kit game's controller setup (its status says `controls`; rekit/controls.h, BT-164): `bin --controls`, the
// recipe and the settings file it is saved in. False with `why` (for the page: "this game has no controller setup").
// `late`: it didn't answer in its time.
bool kit_controls(const std::string& bin, rekit::Controls* out, std::string* file, int seconds = 10, std::string* why = nullptr,
                  const std::atomic<bool>* stop = nullptr, bool* late = nullptr);
// A game's id in its --status ("mech3", "mech3-pm", ...), "" when the launcher knows none (b5: --with names them).
const char* kit_id(upgrades::update::Game g);

// A kit game's setup on the launcher's screens (its status says `setup`; re-setup-kit's rekit/sdl/setup_serve.h): runs
// `bin --setup <args>` and follows its lines. `seconds` 0: as long as it takes. False: no answer (why in `out`'s
// summary). A stopped one is told to stop and, after a wait, ended. `each` (optional) gets every line before the
// answer, in order: --copies' rows (progress sees only the latest line of a read). `stop_seconds`: a stopped one's wait,
// within `seconds`; 0 the usual 30, which a game half way through a file may need.
bool kit_setup(const std::string& bin, const std::vector<std::string>& args, int seconds,
               const std::function<bool(const rekit::SetupMessage&)>& progress, rekit::SetupMessage* out,
               const std::function<void(const rekit::SetupMessage&)>& each = nullptr, int stop_seconds = 0);

// A copy the launcher did not install (linked: a Setup's, one the player unpacked) whose status says it answers
// `--update` (re-setup-kit's rekit/sdl/update_serve.h, 2026-11-28, G3): `bin --update --to <tag> <more>`, followed
// as kit_setup is; the game checks the tag itself and counts the update itself (the launcher counts nothing). Handed
// over (Windows): waited for, the helper's script up to `wait_seconds`, then its --status. ok: `program` is the game
// at the tag's version. Not ok: `words` for the player (theirs, or "The update did not finish.").
// A game whose status says it answers `--uninstall` (rekit/sdl/uninstall_serve.h, BT-99): `bin --uninstall <more>`
// (its saves kept: nothing extra passed), followed as ask_update is. Handed over (Windows): its helper's script waited
// for up to `wait_seconds`. ok: `bin` is gone. Not ok: `words` for the player (theirs, or "The game was not removed.").
// `by_itself` (both, BT-203): set once a stop no longer stops it: the game puts the update in place, or handed over.
Done ask_uninstall(const std::string& bin, u::Game g, const std::vector<std::string>& more, const Progress& progress, int wait_seconds,
                   std::atomic<bool>* by_itself = nullptr);
Done ask_update(const std::string& bin, u::Game g, const std::string& tag, const std::vector<std::string>& more, const Progress& progress,
                int wait_seconds = 600, std::atomic<bool>* by_itself = nullptr);

// BT-151: the release's file for this platform, downloaded into the launcher's own temp folder and checked against its
// SHA256SUMS line as install_release's is, for the game's `--update --from` (its args()); removed when this goes. No
// file (`path` ""): the game downloads it itself (a game before BT-151 does anyway), `words` why, for the log.
struct UpdateFile {
  std::string path, words, code;  // code: as Done's
  bool github = false, cancelled = false;
  std::vector<std::string> args() const;
  UpdateFile() = default;
  UpdateFile(const UpdateFile&) = delete;
  UpdateFile& operator=(const UpdateFile&) = delete;
  ~UpdateFile();
};
// `file`: another of the release's files (its Setup, game_setup.h) instead; `meter`: the launcher's one bar. `into`: the
// game's folder, where what comes out of it goes: with too little room for both nothing is downloaded (code kDiskFull).
std::unique_ptr<UpdateFile> fetch_update_file(u::Game g, const u::Release& r, const Progress& progress, const u::Asset* file = nullptr,
                                              const Meter* meter = nullptr, const std::string& into = "");

// Ours (2026-11-26, docs/launcher.md, Games on demand): a game's original files from its catalog entry's "original",
// then its "compact" (u::original_sources, 2026-11-27), after its DOWNLOAD, when its status says they are missing. Each source in turn is downloaded into the launcher's own
// marked folder (temp/MW3-Rebuild-originals, kOriginalMark), its size and SHA-256 checked, then handed to the game's
// served setup as a pick (`--setup --look`, then `--install`, `more` after each, `--folder` when given), as PICK A
// FILE does: the game's own import puts its files where it expects them. The file is removed afterwards, whatever
// happened. Not ok: `words` says why (the launcher's fallback is the usual GAME FILES).
constexpr const char* kOriginalMark = "rebuild-original-download.txt";
// The settings' download_switch_* values as re-setup-kit's rule (2.3.1, rekit/slow_watch.h): the same names and
// defaults as a game's own download of its files, so both leave a source alike.
rekit::SlowRule slow_rule();
// Each of `sources` in turn into `dir`/its name, checked (its size, its SHA-256); the first whole and matching one in
// *got. One too slow, or too long at its speed, while a later one is listed (`rule`) is left: its part removed, the
// next started from its first byte, the reason added to *left for the log. The last is never left (only curl's stall
// gives it up). `step(fraction, bytes, words)` false: canceled (words null: a source ended, its answer ignored). "" with *got set, else each source's reason ("; ").
std::string fetch_sources(const std::vector<u::CatalogGame::Original>& sources, const std::string& dir, const rekit::SlowRule& rule,
                          const std::function<bool(double, uint64_t, const char*)>& step, std::string* got, bool* cancelled,
                          std::string* left);
std::string originals_dir();
// `ask_shared`: the game's status says setup >= kServedShared. A game asked a --setup verb it does not serve starts as
// if run on its own (every release before re-setup-kit's --shared did), so the launcher sends only what it advertises.
constexpr int kServedShared = 2;  // rekit::kServedShared, until the kit pinned here has it
Done get_original(const std::string& bin, const std::vector<u::CatalogGame::Original>& sources, const std::vector<std::string>& more,
                  const std::string& folder, const Progress& progress, const Meter* meter = nullptr, int search_seconds = 120,
                  bool ask_shared = false);

// Whether `bin` is inside the AppImage this program runs from ($APPDIR), so goes away with it.
bool in_own_mount(const std::string& bin);

// Mac (2.0.1): a disk image's detach started and not waited for, so an install ends once its app is copied (the first
// detach after macOS sees a new app took 10.6 s while its first look held the volume; repeats under 1 s). A shell
// starts it in the background and ends at once; the detach (tried 3 times, 5 s apart) then removes the empty mount
// folder. Elsewhere it does nothing.
void detach_soon(const std::string& mount);
// Mac, at the launcher's start: a MW3-Rebuild-game-mount-* or -update-mount-* left in the temp folder (a detach that
// failed, or one cut off) detached when still attached, removed when empty (never its contents). Only one from over
// 10 minutes ago or from before a restart of the computer (its name's clock is the system's since it started), so
// another launcher's install now is left alone. Returns how many were cleared.
int clear_old_mounts();

// Ours (2026-11-24, docs/launcher.md, Copies installed without the launcher): a game of ours installed by its own
// Setup, disk image or AppImage is found and linked, and a player can link one by hand (a panel's gear).
// Each of our programs keeps this file in its user folder: where it is and its version (rebuild-program.txt).
using rekit::kProgramRecord;  // "rebuild-program.txt", the kit's (rekit/program_record.h)
// This program's file as a player starts it ($APPIMAGE when it runs from that AppImage's mount, not one it inherited
// from the launcher's); empty when it runs from somewhere that goes
// away (the Mac's App Translocation, a disk image).
std::string self_path();
// Whether `prog` is in a game's folder the launcher made (its rebuild-game.txt in a folder above): never a copy
// installed without it.
bool launchers_own(const std::string& prog);
// The record written (only when it changed) for a released build not the launcher's own copy: a development one never
// links itself, and the launcher's copy never takes the place of one installed without it.
void record_self(const std::string& user_folder, u::Game g, const std::string& version);
// What `prog` is as game g's program: its version from its stamp, else (when `may_run`) from its --status (an
// AppImage's stamp is compressed); empty when it is not g's.
std::string identify(const std::string& prog, u::Game g, bool may_run);
// The program a player picked for g (the program, its folder, a .app, an AppImage); empty when none is there.
std::string program_of_pick(const std::string& pick, u::Game g);
struct Found {
  std::string program, version, how;  // how: "its record", "its Setup", "Applications"
};
// g's released copies installed without the launcher, newest first: the record in `user_folder`; then, only when
// `system` (a check run reads its own folder alone), the family folder's <root>/<Game> (the recorded root, then the
// defaults; marked as g's), Windows' uninstall entry for its Setup, the Mac's Applications folders. Each checked
// (identify): present and g's.
std::vector<Found> found_elsewhere(u::Game g, const std::string& user_folder, bool system);
// The launcher's own copy of g under `root` removed: only a folder carrying the launcher's record. In a game's folder
// L (`root` holding the record), only the copy's own files: install/, music/, video/, an older copy and what the copy's
// list doesn't name stay, and the marks and L go when nothing else is left. False with why, and the copy as it was.
bool uninstall(const std::string& root, u::Game g, std::string* error);
// A game's folder (its mark) holding nothing but the marks: they and the folder removed (after an uninstall took the
// copy, and its game files went after it).
void drop_folder_if_bare(const std::string& folder);
// How a linked copy (not the launcher's) would be uninstalled (2026-11-24): its own Setup's uninstaller (Windows:
// unins*.exe beside it), or its app or AppImage moved to the trash. The launcher only says why not. kNone, with why:
// a program loose in a folder (what else is in there is not ours to say), one whose package holds another game of ours,
// or this launcher.
struct Removal {
  enum How { kNone, kSetup, kTrash } how = kNone;
  std::string path, why;  // the uninstaller; the .app or AppImage
};
Removal removal_of(const std::string& prog, u::Game g);

}  // namespace sdlfe::games
