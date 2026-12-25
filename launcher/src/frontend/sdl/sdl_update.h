#pragma once
// Ours: the launcher's CHECK FOR UPDATES, the fetching part (docs/launcher.md, Updates). The system's curl, run as
// a child with no shell, its arguments an array and a time limit: macOS and Linux have it, Windows 10 1803 and later
// ship curl.exe, so no HTTP library is linked and HTTPS is the system's own.
#include <SDL3/SDL_process.h>

#include <filesystem>
#include <functional>
#include <atomic>
#include <string>
#include <vector>

#include "upgrades/update/games.h"
#include "upgrades/update/update.h"

namespace sdlfe {

// `url`'s body into `out` (HTTPS only; file:// as well when `allow_file`, for checks); false with `error` in plain
// words (curl's own reason, or that curl is missing or timed out).
// `fresh`: "Cache-Control: no-cache" and "Pragma: no-cache" sent, so a proxy between serves no stale copy (the
// catalog and its .sig: the site's server marks its static files as good for years).
// `stop`: set by another thread, this curl is stopped at once and the call fails ("not waited for"): the catalog's
// other addresses once one has answered well enough (BT-96).
// `most` (BT-258): a body of more bytes is stopped as it comes, and the call fails; 0 no limit.
bool curl_get(const std::string& url, int seconds, std::string* out, std::string* error, bool allow_file = false, bool fresh = false,
              const std::atomic<bool>* stop = nullptr, uint64_t most = 0);
// For pages::Fetch, on its own thread: curl_get, and what SDL keeps for a thread that isn't one of its own given back.
bool curl_get_pages(const std::string& url, int seconds, uint64_t most, const std::atomic<bool>* stop, std::string* out, std::string* error);

// MW3_LIVE_CHECK=1: a check run (hidden, a shot) asks the real addresses, the catalog's, the games' and the
// launcher's own releases, as a player's start does, so a release is checked without a window. Only that rule is
// lifted: the run still reads only folders it is given, opens no picker and touches no trash (docs/launcher.md).
bool live_check();

// Windows: "/CURRENTUSER" or "/ALLUSERS" when this program's folder is the launcher's own Setup-registered install
// (its AppId's InstallLocation; MW3_LAUNCHER_APP_ID names a twin's stand-in), else nullptr. Elsewhere always nullptr.
const char* registered_scope();

// The launcher closing (lead 2026-11-23: a quit never waits on the network): every curl_get or curl_download running
// is stopped at once (curl killed, the call failing with "the launcher is closing") and any later one fails at once,
// so the checks' threads end and are joined in moments. `false` asks again: each Launcher's start (a process may
// show the launcher's screens more than once, mw3's setup screen after another).
void stop_asking(bool stop = true);

// A helper program (curl, a game's --status) started with no console window (2026-11-23: consoles flashing at
// the launcher's start look like an attack; none may show, not even for a moment). On Windows that is SDL's
// background flag (CREATE_NO_WINDOW), which reports every exit as 0, so wait_quiet reads the real code from our own
// handle on the process (SDL's open handle keeps its id from being reused). Elsewhere, SDL's own calls.
SDL_Process* start_quiet(SDL_PropertiesID props);
// Every program the launcher starts is started here (FIX (bug), 2026-11-30; docs/launcher.md, Starting programs): one
// at a time, and tried again (up to 4 times) when the spawn itself failed. SDL's POSIX spawn asks the child to close
// each descriptor open without close-on-exec; one another thread closes in between (another start's own pipe end, a
// file read meanwhile) fails it on macOS with EBADF, which once left a game's status unasked for a whole session.
// On Windows the start goes through the kit's (rekit/sdl/child.h): the child inherits none of the launcher's open
// files (FIX (bug), 2026-12-01). SDL hands a child every inheritable handle, and one started while the portable
// self-update wrote a staged file held it, so its rename failed "used by another process".
// Every file the launcher has open marked close-on-exec (BT-131, docs/launcher.md, Starting programs); how many were
// not. Windows: 0 (the kit's stop_inheriting clears inheritance there).
int keep_files_from_children();
// How many starts create_process has tried again in this process (checks).
int start_retries();
SDL_Process* create_process(SDL_PropertiesID props);
bool wait_quiet(SDL_Process* p, bool block, int* code);

// A repo's releases lists in every home, in the order they are asked (2026-11-22; the homes from the catalog in use
// since 2026-11-26): each of the catalog's homes' (Forgejo, `limit`; built in, git.owenmorgan.com) then GitHub's
// (`per_page`, download_first: a download comes from it first). `env` replaces them
// in checks (MW3_UPDATE_API, MW3_GAMES_API; {repo} in it becomes `repo`): one list, taken as GitHub's, or two
// as "BACKUP|GITHUB".
struct ReleaseList {
  std::string url;
  bool download_first = false;
  bool unsigned_sums = false;  // its releases' unsigned SHA256SUMS taken (sources.json's unsigned_sums)
};
std::vector<ReleaseList> release_lists(const char* env, const std::string& repo, int github_per_page);
// The same for a given list of homes (release_lists passes the catalog in use's, active_homes).
std::vector<ReleaseList> home_lists(const std::vector<upgrades::update::CatalogHome>& homes, const std::string& repo, int github_per_page);
// Each list asked in turn (`seconds` each), its answer logged as "launcher: <log> at <url>: answered".
std::vector<upgrades::update::Answer> ask_lists(const std::vector<ReleaseList>& lists, int seconds, bool allow_file, const std::string& log);

// The package's releases lists (both repos, both homes; MW3_UPDATE_API names others, file:// JSON in checks)
// judged against `current`.
upgrades::update::Verdict check_for_updates(const std::string& current);

// A download's progress (2026-11-27, the launcher's one bar): the fraction of its size, the bytes in, and `checking`
// once they are all in and its SHA-256 is taken. False stops it.
using DownloadFn = std::function<bool(double fraction, uint64_t got, bool checking)>;

// `url` into the file `to` (written as `to`.part, renamed once complete), `progress` told the fraction of `size`
// bytes (0 when unknown) and the bytes in, and stopping it with false; no overall time limit, but a minute without
// data ends it. A dropped connection is tried again after 5 s from where it stopped (2026-11-27: while each try gets
// further, at most 5; a server that will not resume starts it over once). `kept` (BT-206): the part's own file, gone on
// with where it ends and left there when stopped or failed (but by a full disk); the caller checks the whole file.
bool curl_download(const std::string& url, const std::string& to, uint64_t size, const DownloadFn& progress,
                   std::string* error, bool* cancelled, bool allow_file = false, const std::string& kept = "");

// A release's file `name` into `path`, from its homes in order (2026-11-22): `r.assets` (GitHub's when it has
// it), then each of `r.other_homes` (git.owenmorgan.com) only when the one before failed, so the other home carries
// only what GitHub cannot. Each home's file is checked against that home's SHA256SUMS line, or, when that home has
// none (no SHA256SUMS, not fetched, no line), against the other homes' when they agree. Nothing is left at `path`
// unless `ok`. `why` is the first home's failure (the one a player would have met with one home); `error` its
// reason (curl's words), `want`/`got` a mismatch's sums. `log` heads the log's lines ("update", "games").
struct Fetched {
  enum Why { kOk, kCancelled, kNoSums, kSumsFailed, kNoLine, kStopped, kMismatch, kUnsigned } why = kStopped;
  std::string sha256, error, want, got;
  bool github = false;  // ok: the file came from GitHub (r.assets, r.first_home), not another home (2.1.0, counts)
};
// `keep` (BT-206; "" none): the folder a stopped download's part stays in, <name>.part, with its file's sum and size
// (<name>.part.txt). Gone on with only for the same ones; a whole file that then has another sum is got once more from
// its start.
Fetched download_checked(const upgrades::update::Release& r, const std::string& name, const std::string& path,
                         const DownloadFn& progress, bool allow_file, const char* log, const std::string& keep = "");

// Player's words (2026-11-28, the lead: no host, timing, checksum name or exit code in what a player reads; they go to
// the log): a failed fetch's (`name` the file, for the log), any failure's details, a program's exit code.
std::string fetched_words(const Fetched& f, const std::string& name);
std::string failure_words(const std::string& detail);
std::string exit_words(int code);

// Sitting 3: the release's package for this platform and its SHA256SUMS into `dir`, the package checked against its
// line (download_checked: GitHub first, git.owenmorgan.com when it fails). `path` the checked file; on any failure
// nothing is left in `dir` and `words` say why in plain words. The free space is looked at first (no_room). `data`, the
// launcher's data folder: a stopped download's part is kept there (download_checked's `keep`) until forget_download.
// A copy the release has a small package for gets that and what it makes with this copy's Chromium (small_update.h): a
// whole file, or on the Mac a whole app. Whatever goes wrong with it, the whole package follows in the same call.
struct Downloaded {
  bool ok = false, cancelled = false, damaged = false;  // damaged: whole, but not its sum's
  std::string path, words, detail;  // detail: what went wrong, for the log and checks (never on screen)
  bool github = false;  // Fetched's
};
Downloaded download_update(const upgrades::update::Release& r, const std::string& dir, const DownloadFn& progress, const std::string& data = "");
void forget_download(const std::string& data);
// Bytes wanted in each folder (one there yet or not): "", or what to tell the player when a disk lacks the room for
// all of its folders' together and the kit's spare. MW3_FREE_SPACE (checks): the bytes free on every disk. `what`: what
// there isn't room for, as the sentence names it. What every Room still holds on those disks counts too.
using Wants = std::vector<std::pair<std::filesystem::path, uint64_t>>;
std::string no_room(const Wants& wants, const std::string& what = "this update");
// The room one download takes, held while this lives: another one meanwhile (the background's beside the player's) counts
// what this one has yet to write.
class Room {
 public:
  Room() = default;
  ~Room();
  Room(const Room&) = delete;
  Room& operator=(const Room&) = delete;
  std::string take(const Wants& wants, const std::string& what = "this update");  // no_room; "": held
  void wrote(size_t want, uint64_t bytes);  // so much of take's nth is on the disk by now
  void wrote_all();                         // nothing more to write
};
// The interface's name for a full disk (docs/plan-launcher-pages.md, 2.3), and whether `detail`, what went wrong, is one.
constexpr const char* kDiskFull = "disk_full";
bool says_full(const std::string& detail);
// The catalog's "next" taken back (BT-206). `id` (next_id): what the newest signed catalog fetched names, noted by
// catalog::fetch on its thread; a release offered from another one is withdrawn: its download stops, nothing of it is
// installed, and a copy of it already staged is thrown away (apply_stage_at_start, apply_stage_at_exit).
void note_next(const std::string& id);
bool next_withdrawn(const upgrades::update::Release& r);
// A next one this system is too old for, said once a release (<dir>/launcher-too-old.txt), or whenever `asked`; "" not now.
std::string too_old_said(const std::string& dir, const upgrades::update::Verdict& v, bool asked);

// Sitting 4: the checked download installed the platform's normal way. Windows: the new Setup started (it upgrades
// in place; the launcher then quits). The Mac: the DMG attached read-only, its app swapped in for the running one
// (upgrades::update::swap_in), the DMG detached. Linux: the AppImage swapped in for $APPIMAGE. Only a target that is
// our program is replaced (an .app with Contents/MacOS/mw3launcher; a file *.AppImage); MW3_UPDATE_TARGET names it
// in checks. `restart` what to start next (empty: nothing). Never a settings folder.
struct Installed {
  bool ok = false;
  std::string words, restart;
};
// `dir`: the settings folder, whose "kept files" takes what the player put in the old Mac app (BT-193).
// `sum_checked`: the download's SHA-256 matched sums the launcher trusts (download_update), so hdiutil's own check is skipped.
Installed install_update(const std::string& download, bool sum_checked, const std::string& dir = "");
// hdiutil attach's arguments for a disk image, read-only and unseen (BT-98, docs/launcher.md, Installing a game):
// -noverify only for a file whose SHA-256 the launcher checked against sums it trusts.
std::vector<std::string> dmg_attach_args(const std::string& mount, const std::string& file, bool sum_checked);
// A portable copy (2026-11-28, launcher item 4): the launcher unpacked from its zip, no uninstaller (unins*.exe)
// beside it, so no Setup of its own. It updates from the release's zip, in place (install_update of a .zip).
// MW3_UPDATE_PORTABLE=<folder> (checks, any system): that folder taken as such a copy.
bool portable_copy();
// The same asked of a given folder (the running program's, in portable_copy): on Windows a folder with no unins*.exe.
bool portable_copy_in(const std::string& dir);
// The release's file this copy updates from: a portable copy's zip, else the platform's (platform_asset).
const upgrades::update::Asset* self_asset(const upgrades::update::Release& r);
// The bytes it downloads: the small package's (small_update.h) when this copy looks fit for it and none has failed
// since the launcher started, else that file's. 0: not known.
uint64_t self_size(const upgrades::update::Release& r, const std::string& data = "");
// The same for a copy in dir, MW3_UPDATE_PORTABLE aside (checks).
const upgrades::update::Asset* self_asset_in(const upgrades::update::Release& r, const std::string& dir);
// A portable copy's files replaced from a checked zip: each one there moved aside (*.update-old: Windows lets a running
// program be renamed, never deleted), the new one moved in, everything undone on any failure. The launcher is started
// again from the same place; what the old files left is removed at the next start (clear_update_leftovers).
Installed install_portable(const std::string& zip, const std::string& dir);
void clear_update_leftovers(const std::string& dir = "");
// The new launcher (or the new Setup) started on its own (no stdio of ours), with `args`; false when it could not be.
bool start_detached(const std::string& program, const std::vector<std::string>& args = {});
// A program run to its end, its arguments as an array: its exit code (-1 not
// started or past `seconds`), its output and errors in `said`; `ran` says which. `quits` (a game's --status): stopped
// as the launcher closes (stop_asking), as the curls are.
enum class Ran { kEnded, kNotStarted, kTimedOut };

// This launcher's version without its "v" ("2.1.0"; a development build's "2.1.0-dev-g..."), and the User-Agent every
// curl_get sends, "MW3-Rebuild-launcher/2.1.0" (2.1.0: the site counts the launcher's starts by version from the
// catalog fetch's).
std::string own_version();
std::string user_agent();

// Counts (2.1.0, docs/launcher.md, Counts): GitHub's download counts hold updates as well as new
// installs, so each finished update is reported once, and new installs are GitHub's total less the updates fetched
// from it. `base` the catalog's "counts" address; `kind` "update" (a game's) or "self" (the launcher's own, `game`
// "launcher"); the versions as players read them; src "github" or "mirror" (where the package came from).
// Installs too (docs/launcher.md, Counts): `kind` install|update|self, `via` who did it (launcher, or hand: a newer
// launcher put in place by hand), `src` github|mirror (where the package came from) or none (nothing downloaded). An
// install's from= is empty; any other empty value is "unknown". `family` (family.h's report_name) names the launcher
// (BT-218), as in its report.
std::string count_url(const std::string& base, const std::string& family, const std::string& kind, const std::string& game,
                      const std::string& from, const std::string& to, const std::string& via, const std::string& src);
// The launcher's own install or hand update, from its version record in `dir` (kVersionRecord: the highest version
// started here, never lowered), this one's written when higher. kInstall: no record, no launcher ran here before
// (`seen` false) and no self-update note was taken (`noted`); kHand: an older version recorded and no note; `last` the
// recorded one.
constexpr const char* kVersionRecord = "launcher-version.txt";
enum class LauncherStart { kNone, kInstall, kHand };
LauncherStart launcher_start(const std::string& dir, bool seen, bool noted, const std::string& version, std::string* last);
// The launcher's own update reported by the new launcher, at its first start (on Windows the new Setup runs after this
// one quits): the old one leaves this note in its data folder before the restart, the new one takes it (read and
// removed, so never twice) and reports it when `to` is its own version.
constexpr const char* kUpdateNote = "launcher-updated.txt";
void write_update_note(const std::string& dir, const std::string& from, const std::string& to, bool github);
bool take_update_note(const std::string& dir, std::string* from, std::string* to, bool* github);
// `stop` set: ended at once, as past its time. `see_out`: given when it would not end, to wait until it has.
int run_program(const std::vector<std::string>& args, int seconds, std::string* said, Ran* ran = nullptr, bool quits = false,
                const std::atomic<bool>* stop = nullptr, std::function<void()>* see_out = nullptr);

// The AppImage runtime's variables (APPIMAGE, APPDIR, ARGV0, OWD, and any entry of a variable that points into APPDIR,
// as LD_LIBRARY_PATH's or PATH's) kept from every program the launcher starts (2026-11-28: a game that trusts
// APPIMAGE took itself for the launcher's AppImage, its folder guess and its UPDATE aimed at ours). Taken out of SDL's
// environment, which the programs get; this process's own (getenv) keeps them. Once, at the start; the names it took.
std::string keep_appimage_from_children();
// A program inside this AppImage's own mount (MechWarrior 3 alone's AppImage: mw3 beside this launcher) is that
// AppImage: it gets them back. On `props` while this lives.
// `update_tag` (2026-11-29, a game's start): the newer release this launcher found for it, as RE_UPDATE_AVAILABLE=<tag>
// (re-setup-kit's game_menu.h: the game's corner shows UPDATE AVAILABLE and sends the player here); "" sets none.
constexpr const char* kUpdateAvailableEnv = "RE_UPDATE_AVAILABLE";
// BT-136 (docs/launcher.md, Updates on their own): the launcher's update downloaded in the background, staged, and put
// in place at the next start (Windows' per-user Setup: at exit). kNoWay: this copy keeps the UPDATE button (an
// all-users Setup, a copy the player can't write, a development build).
enum class AutoWay { kNoWay, kMacApp, kAppImage, kPortable, kSetup };
const char* auto_way_name(AutoWay w);
AutoWay auto_way(std::string* why);
// Mac: macOS doesn't let this program change its own app (App Management), and what the player can do; "" it does, or
// another reason stops it. Looked at with access() alone, which writes nothing and asks the player nothing.
std::string mac_forbids();
// The stage's note in the data folder: tag, way, staged, target, program (the file probed and summed) and sha256.
constexpr const char* kStageNote = "launcher-staged.txt";
struct Stage {
  std::string tag, way, staged, target, program, sha256;
  std::string next;      // Release::next: staged only while the catalog names it
  bool started = false;  // Windows: its Setup started at the last exit
  bool small_setup = false;  // Windows: the small Setup (small_update.h)
};
// A release that arrived whole and could not be staged or put in place (BT-199): its tag, the copy it was for, how often
// and when. The same one is downloaded again after 1, 2, 4, then every 7 days; a newer one at once. UPDATE is not held.
constexpr const char* kStageFailed = "launcher-update-failed.txt";
// Windows: the release and the copy a small Setup was last started for. That Setup looks at Chromium's files itself and may
// refuse what this launcher found right, so a launcher still older than the release takes the whole one from then on.
constexpr const char* kSmallStarted = "launcher-update-small.txt";
bool read_stage(const std::string& dir, Stage* s);
void drop_stage(const std::string& dir, const std::string& why);
// On a worker: `r` downloaded and checked, made ready for a rename (the Mac's app copied out of its image by ditto, an
// AppImage beside the running one, a portable zip unpacked in the copy, a Setup kept), its program asked --version;
// false with `words` when anything fails (nothing left staged). `go_on` false stops it.
bool stage_update(const std::string& dir, const upgrades::update::Release& r, const std::function<bool()>& go_on, std::string* words);
// main, before the screen: a stage of a newer release for this copy put in place and started (true: the caller quits),
// or thrown away with a log line. Windows' Setup: while the one started at exit runs, the installed copy leaves a note
// for it to open the launcher at its end and quits (true).
bool apply_stage_at_start(const std::string& dir, int argc, char** argv);
// main, after the window closed: Windows' staged per-user Setup started silently (/AFTEREXIT /REOPENIF=<note>).
void apply_stage_at_exit(const std::string& dir);
// main, once this start goes on: Windows' "Local\<launcher AppId>-running" mutex held until the process ends, which a
// Setup started by a launcher waits on (installer.iss, PrepareToInstall). Elsewhere nothing.
void hold_running_mutex();
// A program of this user's running from `path` (BT-136: a game's update waits for it; the Mac's proc_pidpath, Linux's
// /proc, Windows' process snapshot).
bool program_running(const std::string& path);

struct ChildEnv {
  ChildEnv(SDL_PropertiesID props, const std::string& bin, const std::string& update_tag = std::string());
  ~ChildEnv();
  ChildEnv(const ChildEnv&) = delete;
  ChildEnv& operator=(const ChildEnv&) = delete;
  SDL_Environment* env = nullptr;
};

}  // namespace sdlfe
