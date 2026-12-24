#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// The launcher contract (DESIGN.md): `game --status` prints one JSON object
// and exits 0, nothing on screen; `game --setup` opens the setup screen and
// exits kSetupReady, kSetupCancelled or kSetupFailed.
namespace rekit {

constexpr int kStatusVersion = 1;  // "kit" in the JSON: bumped only when a field changes meaning
enum SetupExit { kSetupReady = 0, kSetupCancelled = 1, kSetupFailed = 2 };

struct Status {
  std::string game;     // the recipe's id: "mech3", "mech3-pm", ...
  std::string version;  // the program's ("1.2.2")
  enum State { kMissing, kReady, kIncomplete } state = kMissing;
  std::string where;    // the game's files' folder, when found
  // Optional (BT-197): the files in use are the player's own, read where they are and never copied or written; `where` is
  // their folder, or the file for a game that is one file. Never said to be deletable, nor removed by an uninstall. Left
  // out when false. rekit/own_file.h fills it for a file.
  bool in_place = false;
  std::string data;     // their version ("1.2"), "" unknown
  std::vector<std::string> missing;  // kIncomplete: what is not there, in plain words
  // Optional (2026-11-26): kReady, what the files in use lack yet play without, in the words a --copies row's
  // `missing` uses ("music", "movies"); a game fills both from the same code. Never a reason it cannot start: that is
  // kIncomplete and `missing`.
  std::vector<std::string> lacks;
  std::vector<std::string> pending;  // first-run steps still to do ("movies")
  std::vector<std::string> needs;    // other games' ids it needs; kNeedsVulkan: graphics this system must have
  std::string note;     // one line for the player, may be ""
  int setup = 0;        // kServedSetup when the program answers `--setup --search` and the rest (rekit/sdl/setup_serve.h)
  // Optional, each left out when empty (2026-11-25, for a launcher that starts the game itself):
  std::vector<std::string> notes;  // what the player should know before playing, a sentence each ("No music: ...")
  std::string user;     // the game's user folder (its saves and settings), when it has one
  int play = 0;         // kPlayOptions when it takes the launcher's start options (below)
  // Optional (2026-11-26): the first `notes_once` of `notes` are shown once until they change (a launcher keeps what
  // it showed), the rest every time. 0 (left out): every note every time.
  int notes_once = 0;
  // Optional (2026-11-28, G3): kServedUpdate when the program answers `--update --to <tag>` (rekit/sdl/update_serve.h),
  // and, while an update it handed to its Setup or helper did not finish, what went wrong in a player's words
  // ("The update did not finish."). Left out when 0 or empty; a status without them says nothing about an update
  // (unknown, never failed), and an older launcher ignores both.
  int update = 0;
  std::string update_failed;
  // Optional (BT-99): kServedUninstall when the program answers `--uninstall [--remove-saves]` (rekit/sdl/
  // uninstall_serve.h). Left out when 0.
  int uninstall = 0;
  // Optional (BT-164): kServedControls when the program answers `--controls` (rekit/controls.h): the recipe's
  // controller setup, for a launcher's CONTROLLERS page. Left out when 0.
  int controls = 0;
  // Optional (BT-133): kServedConfigure when the program answers `--setup --configure` (rekit/sdl/configure.h): its
  // settings in the kit's own window, for a launcher's CONFIGURE. Left out when 0.
  int configure = 0;
};
constexpr int kServedSetup = 1;
// In Status::needs: the game draws with Vulkan on this system and with nothing else (it says so where that is so: on
// Linux, never on a Mac). A launcher looks for Vulkan at PLAY and says what to install; an older one ignores it.
constexpr const char* kNeedsVulkan = "vulkan";
// A game that also answers `--setup --shared` (its recipe lists Game::source_files; 2026-11-28) says 2: a launcher
// asks a game only the verbs its status names, since every release before this one started the game on a verb it did
// not know. >= kServedSetup still means the rest. A game fills it with rekit::sdl::served_setup (setup_serve.h).
constexpr int kServedShared = 2;
// A game whose status says `"play": 1` takes, besides its own, the start options in kPlayOptionNames: --windowed,
// --window WxH, --nosound, --hidden, --write-dir DIR, and --ready-file FILE (FILE made at its first frame; FILE.status,
// when there, one line for the player while it loads). A launcher passes them and may close at the first frame;
// without it, the game starts plain. The one list of them: rekit::sdl::serves_setup reads it too (2026-11-29).
constexpr int kPlayOptions = 1;
inline constexpr std::array<const char*, 6> kPlayOptionNames = {"--windowed", "--window",    "--nosound",
                                                                "--hidden",   "--write-dir", "--ready-file"};
constexpr int kServedUpdate = 1;
// A game that also updates a copy the launcher installed (BT-99): its launcher's record rewritten for the new release.
// A launcher hands its own copies' UPDATE only to 2; >= kServedUpdate still means the rest.
constexpr int kServedUpdateLauncherCopy = 2;
constexpr int kServedUninstall = 1;
constexpr int kServedControls = 1;
constexpr int kServedConfigure = 1;

std::string state_name(Status::State s);  // "missing", "ready", "incomplete"

// The JSON `--status` prints (one line).
std::string status_json(const Status& s);
// What status_json wrote, back (a launcher reading a game's answer). False on
// anything else: not JSON, no "kit", or a newer kit than this one reads.
bool parse_status(const std::string& json, Status* out, std::string* error = nullptr);

// A setup the launcher shows on its own screens (rekit/sdl/setup_serve.h): one JSON object a line on the game's
// stdout, `done` on the last.
struct SetupMessage {
  bool done = false;
  // Until then, how far it is.
  double fraction = 0;
  std::string stage, message;
  // Then the answer: what the ask says each is.
  bool ok = false, cancelled = false;
  std::string path;     // --search: a copy found, "" none
  std::string words;    // --look: what was found ("An installed copy of MechWarrior 1.")
  std::string into;     // --look: where an install goes unless a folder is picked
  bool in_place = false;  // --look: the game's own copy, already set up; its folder is in use (`where`)
  std::string where;    // --install: the folder now holding the game's files
  std::string summary;  // a sentence for the player
  // --install, --add, --first-run: what it left out or would tell the player, a whole sentence each (BT-244). Each is at
  // the end of `summary` too, which is all an earlier launcher reads; who lists them apart shows summary_alone.
  std::vector<std::string> warnings;
  std::string title, pick_words, find_sub, find_words;  // --describe: the find screen's words
  bool folders = true;  // --describe: false, written only then: the game takes no folder (Game::file_list)
  // --copies (2026-11-25): before `done`, a line for each copy of the game on this computer (not done, no progress):
  // its folder, its data's version, whether it is the copy in use, and what the game would lack with it.
  std::string copy;     // the copy's folder; "" on any other line
  std::string copy_data;
  bool copy_in_use = false;
  std::vector<std::string> copy_missing;
};
std::string setup_message_json(const SetupMessage& m);
bool parse_setup_message(const std::string& json, SetupMessage* out);
std::string summary_alone(const SetupMessage& m);  // `summary` without `warnings`

// `game --update --to <tag>` (rekit/sdl/update_serve.h): one JSON object a line on stdout, `done` on the last.
struct UpdateMessage {
  bool done = false;
  // Until then: the step ("download", "check", "backup", "install"), how far ("download": fraction and bytes got) and
  // the words for the launcher's status line.
  std::string step, words;
  double fraction = 0;
  uint64_t got = 0;
  // Then: ok and `version` (the program is that version now), or ok and `pending` ("setup", "folder": the Setup or the
  // helper finishes it once this process has ended; the launcher asks --status until the version is the tag's, or
  // update_failed says why not); or not ok and `why` (a player's words), or `cancelled`. With `pending`, `helper`: the
  // helper's script (kUpdateScriptName), gone once it has run, finished or not: the launcher waits for that, then asks
  // --status once, rather than starting the program the helper is replacing (a running copy fails the folder swap).
  bool ok = false, cancelled = false;
  std::string version, pending, why, helper;
};
std::string update_message_json(const UpdateMessage& m);
bool parse_update_message(const std::string& json, UpdateMessage* out);

}  // namespace rekit
