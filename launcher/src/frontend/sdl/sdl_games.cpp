#include "frontend/sdl/sdl_games.h"
#include "frontend/sdl/family_games.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/launcher_settings.h"

#include "frontend/sdl/sdl_update.h"
#include "rekit/family_root.h"
#include "rekit/test_build.h"
#include "rekit/files.h"
#include "rekit/manifest.h"
#include "rekit/game_folder.h"  // kGameFolderMark, first_stranger
#include "rekit/game_location.h"
#include "rekit/shared_original.h"
#include "rekit/status.h"
#include "rekit/hash.h"
#include "rekit/data_folder.h"
#include "rekit/archive.h"
#include "rekit/family_folder.h"
#include "rekit/program_record.h"
#include "rekit/portable.h"

#include <SDL3/SDL.h>
#if defined(__APPLE__)
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
extern char** environ;
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <ctime>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <fstream>
#include <iterator>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#elif defined(__APPLE__)
#include <objc/message.h>
#include <objc/runtime.h>
#endif

namespace fs = std::filesystem;

namespace sdlfe::games {
bool older_kit_id(const std::string& id);
namespace {

constexpr const char* kRootMark = "rebuild-games.txt";   // the games folder is the launcher's
constexpr const char* kStagingMark = ".rebuild-staging";  // a folder being filled, the launcher's
constexpr const char* kIncoming = ".incoming";             // where a package is unpacked before it goes in place
constexpr const char* kCopying = ".rebuild-copy-";         // a file or folder being copied and checked, before its name
constexpr const char* kKept = "kept files";  // in a game's folder: the player's files whose own place is taken or gone (BT-174)

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool ends_with(const std::string& s, const char* e) {
  const size_t n = std::strlen(e);
  return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
}
std::string unique_part() {
  static std::atomic<int> n{0};
  return std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++n);
}
std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
bool write_text(const fs::path& p, const std::string& text) {
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f << text;
  return static_cast<bool>(f);
}
bool allow_file() { return sdlfe::family::env("GAMES_API") != nullptr; }  // checks: file:// releases and downloads

// The games folder made (or found) as the launcher's: an empty or new folder gets the mark; one holding anything
// else without it is someone's own and is never written to.
// Empty, or holding only a portable copy's user-data (rekit/portable.h): a portable launcher makes the game's before the
// game is installed, as the two share it.
bool bare_folder(const fs::path& dir) {
  std::error_code ec;
  if (fs::is_empty(dir, ec)) return true;
  bool unread = false;
  return !ec && fs::is_directory(dir / rekit::kPortableData, ec) && rekit::first_stranger(dir.string(), "", {rekit::kPortableData}, &unread).empty() &&
         !unread;
}

bool own_root(const std::string& root, std::string* error) {
  std::error_code ec;
  if (root.empty()) return *error = "there is no games folder", false;
  fs::create_directories(root, ec);
  if (fs::exists(fs::path(root) / kRootMark, ec)) return true;
  if (!fs::is_directory(root, ec)) return *error = "the games folder " + root + " could not be made", false;
  if (!bare_folder(root)) return *error = root + " holds files that are not the launcher's: move them and try again", false;
  if (!write_text(fs::path(root) / kRootMark, "# The " + sdlfe::family::get().product + " launcher's games. Each folder is one game it installed.\n"))
    return *error = "the games folder " + root + " could not be written to", false;
  return true;
}

// Every change on disk below goes through these: a check stops or fails it there (disk_step, BT-174).
bool step(const char* what, const fs::path& p, std::error_code& ec) {
  ec.clear();
  if (disk_step && !disk_step(what, p.string())) ec = std::make_error_code(std::errc::permission_denied);
  return !ec;
}
bool there(const fs::path& p) {
  std::error_code ec;
  return fs::exists(fs::symlink_status(p, ec));
}
// Renamed, never over anything there (POSIX would replace a file).
bool move_to(const fs::path& from, const fs::path& to, std::error_code& ec) {
  if (there(to)) return ec = std::make_error_code(std::errc::file_exists), false;
  if (step("move", from, ec)) fs::rename(from, to, ec);
  return !ec;
}
bool remove_one(const fs::path& p, std::error_code& ec) {  // a file, a link, or an empty folder; true: not there now
  if (step("remove", p, ec)) fs::remove(p, ec);
  return !there(p);
}
bool make_folder(const fs::path& p, std::error_code& ec) {
  if (!fs::is_directory(p, ec) && step("folder", p, ec)) fs::create_directories(p, ec);
  return fs::is_directory(p, ec);
}
bool write_mark(const fs::path& folder, const std::string& says = "") {
  std::error_code ec;
  return make_folder(folder, ec) && step("mark", folder / kStagingMark, ec) && write_text(folder / kStagingMark, says);
}
// `rel` as a list names it ('/' between folders); its case left out where the disk leaves it out. "": no list's name.
std::string folded(const fs::path& rel) {
  try {
    std::string n = rel.generic_u8string();
#if defined(_WIN32) || defined(__APPLE__)
    n = lower(n);
#endif
    return n;
  } catch (const std::exception&) {
    return {};
  }
}

// A path for the log, whatever its name (Windows: one outside the code page has no narrow text).
std::string say(const fs::path& p) {
  try {
    return p.string();
  } catch (const std::exception&) {
    return "(a name outside this program's code page)";
  }
}

// A leftover of an earlier try, removed only when it carries `mark` (else it is in the way and is not ours).
bool clear_ours(const fs::path& p, const char* mark, std::string* error) {
  std::error_code ec;
  if (!fs::exists(fs::symlink_status(p, ec))) return true;
  if (!fs::is_directory(fs::symlink_status(p, ec)) || !fs::exists(p / mark, ec))
    return *error = p.string() + " is in the way and is not the launcher's: move it and try again", false;
  fs::remove_all(p, ec);
  if (ec) return *error = "an earlier try's " + p.string() + " could not be removed (" + ec.message() + ")", false;
  return true;
}

#if !defined(_WIN32) && !defined(__APPLE__)
// A program run to its end in `cwd` (an AppImage's --appimage-extract writes where it runs).
int run_in(const std::vector<std::string>& args, const std::string& cwd, int seconds, std::string* said) {
  std::vector<const char*> argv;
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
  SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, cwd.c_str());
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  SDL_Process* p = create_process(props);
  SDL_DestroyProperties(props);
  if (!p) return -1;
  int code = -1;
  bool ended = false;
  SDL_IOStream* io = SDL_GetProcessOutput(p);
  const Uint64 until = SDL_GetTicks() + static_cast<Uint64>(seconds) * 1000;
  while (!(ended = SDL_WaitProcess(p, false, &code)) && SDL_GetTicks() < until) {
    char buf[4096];
    const size_t n = io ? SDL_ReadIO(io, buf, sizeof buf) : 0;
    if (said->size() < 4096) said->append(buf, n);  // its first lines; the rest read and dropped (a full pipe stalls it)
    if (n == 0) SDL_Delay(20);
  }
  if (!ended) SDL_KillProcess(p, true), SDL_WaitProcess(p, true, &code), code = -1;
  SDL_DestroyProcess(p);
  return code;
}
#endif

// A zip's files written under `into`; the folder every entry shares (the package's own top folder) left out.
bool unzip(const std::string& file, const fs::path& into, const Progress& progress, std::string* error) {
  if (!rekit::archives_supported()) return *error = "this build cannot read zip files", false;
  std::error_code ec;
  const double total = static_cast<double>(std::max<uintmax_t>(1, fs::file_size(file, ec)));
  std::string top;
  bool one_top = true, any = false;
  {  // the shared top folder, from the listing
    rekit::ArchiveReader r;
    if (!r.open_file(file)) return *error = "the zip could not be opened (" + r.error() + ")", false;
    rekit::ArchiveReader::Entry e;
    while (r.next(&e)) {
      const std::string first = e.path.substr(0, e.path.find('/'));
      const bool deeper = e.path.find('/') != std::string::npos && e.path.find('/') + 1 < e.path.size();
      if (!any) top = first;
      any = true;
      if (first != top || (!deeper && !e.dir)) one_top = false;
    }
    if (!r.error().empty()) return *error = "the zip could not be read (" + r.error() + ")", false;
  }
  if (!any) return *error = "the zip is empty", false;
  rekit::ArchiveReader r;
  if (!r.open_file(file)) return *error = "the zip could not be opened (" + r.error() + ")", false;
  rekit::ArchiveReader::Entry e;
  std::vector<uint8_t> buf(1 << 20);
  while (r.next(&e)) {
    std::string rel = e.path;
    if (one_top) rel = rel.size() > top.size() + 1 ? rel.substr(top.size() + 1) : std::string();
    while (!rel.empty() && rel.back() == '/') rel.pop_back();
    if (rel.empty() || e.other) continue;  // the top folder itself; links and devices are never written
    // Every part a plain name: nothing written outside `into`.
    const fs::path relp = fs::path(rel);
    bool safe = !relp.is_absolute() && !relp.has_root_name() && rel.find('\\') == std::string::npos && rel.find(':') == std::string::npos;
    for (const fs::path& part : relp) safe = safe && part != ".." && part != "." && !part.empty();
    if (!safe) return *error = "the zip names a file outside its folder (" + e.path + "): not installed", false;
    const fs::path to = into / relp;
    if (e.dir) {
      fs::create_directories(to, ec);
      continue;
    }
    fs::create_directories(to.parent_path(), ec);
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) return *error = "could not write " + to.string(), false;
    for (int64_t n; (n = r.read(buf.data(), buf.size())) > 0;) out.write(reinterpret_cast<const char*>(buf.data()), n);
    if (!out || !r.error().empty()) return *error = "could not unpack " + e.path + (r.error().empty() ? "" : " (" + r.error() + ")"), false;
    if (progress && !progress(static_cast<double>(r.position()) / total, "Unpacking")) return *error = "canceled", false;
  }
  if (!r.error().empty()) return *error = "the zip could not be read (" + r.error() + ")", false;
  return true;
}

#if defined(__APPLE__)
// What an image holds for the install: its root's apps, or else (2026-11-29, hotfix 2.3.2: the games' program-plus-files
// images, "MechWarrior 3/MechWarrior 3.app") the one folder at its root holding an app, all of that folder's contents.
// A link (its Applications) is never taken. Empty: none, or two such folders (`why` says which).
std::vector<fs::path> dmg_takes(const fs::path& root, std::string* why) {
  std::error_code ec;
  auto apps_in = [&](const fs::path& dir) {
    std::vector<fs::path> out;
    for (const auto& e : fs::directory_iterator(dir, ec))
      if (e.path().extension() == ".app" && fs::is_directory(fs::symlink_status(e.path(), ec))) out.push_back(e.path());
    return out;
  };
  if (std::vector<fs::path> apps = apps_in(root); !apps.empty()) return apps;
  std::vector<fs::path> folders;
  for (const auto& e : fs::directory_iterator(root, ec))
    if (fs::is_directory(fs::symlink_status(e.path(), ec)) && !apps_in(e.path()).empty()) folders.push_back(e.path());
  if (folders.size() > 1) return *why = "the disk image holds " + std::to_string(folders.size()) + " folders with an app", std::vector<fs::path>{};
  if (folders.empty()) return *why = "the disk image holds no app", std::vector<fs::path>{};
  std::vector<fs::path> out;
  for (const auto& e : fs::directory_iterator(folders[0], ec)) out.push_back(e.path());
  return out;
}

// The disk image attached read-only where nothing shows it, what it holds for the install (dmg_takes) copied into
// `into`, detached.
bool from_dmg(const std::string& file, const fs::path& into, bool sum_checked, std::string* error) {
  std::error_code ec;
  const fs::path mnt = fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "game-mount-" + unique_part());
  fs::create_directories(mnt, ec);
  std::string said;
  const std::vector<std::string> args = dmg_attach_args(mnt.string(), file, sum_checked);
  const bool skips = std::find(args.begin(), args.end(), "-noverify") != args.end();
  std::printf("mw3: launcher: games: %s attached %s\n", fs::path(file).filename().string().c_str(),
              skips ? "without hdiutil's own check (its SHA-256 checked)" : "with hdiutil's own check (a file not checked against trusted sums)");
  if (run_program(args, sdlfe::settings::whole(sdlfe::settings::kDmgMountSeconds), &said) != 0) {
    fs::remove(mnt, ec);
    return *error = "the disk image could not be opened", false;
  }
  std::string none, why;
  const std::vector<fs::path> takes = dmg_takes(mnt, &none);
  for (const fs::path& p : takes) {
    std::error_code cec;
    fs::copy(p, into / p.filename(), fs::copy_options::recursive | fs::copy_options::copy_symlinks, cec);
    if (cec && why.empty()) why = p.filename().string() + ": " + cec.message();
  }
  detach_soon(mnt.string());  // copied: the install is done (2.0.1); the detach and the folder's removal go on behind
  if (!why.empty()) return *error = "the app could not be copied off the disk image (" + why + ")", false;
  if (takes.empty()) return *error = none, false;
  return true;
}
#endif

#if !defined(_WIN32) && !defined(__APPLE__)
// The AppImage unpacked by itself (squashfs-root in `into`), no FUSE needed; the copy run is removed after.
bool from_appimage(const std::string& file, const fs::path& into, std::string* error) {
  std::error_code ec;
  const fs::path copy = into / "package.AppImage";
  fs::copy_file(file, copy, fs::copy_options::overwrite_existing, ec);
  if (ec) return *error = "the AppImage could not be copied (" + ec.message() + ")", false;
  fs::permissions(copy, fs::perms::owner_exec | fs::perms::owner_read, fs::perm_options::add, ec);
  std::string said;
  const int code = run_in({copy.string(), "--appimage-extract"}, into.string(), sdlfe::settings::whole(sdlfe::settings::kAppImageSeconds), &said);
  fs::remove(copy, ec);
  if (code != 0 || !fs::is_directory(into / "squashfs-root", ec)) {
    while (!said.empty() && (said.back() == '\n' || said.back() == '\r')) said.pop_back();
    std::printf("mw3: launcher: games: --appimage-extract said: %s\n", said.c_str());
    return *error = "the AppImage could not be unpacked", false;
  }
  return true;
}
#endif

// A package unpacked into `into` (made, marked as the launcher's): a zip anywhere, a .dmg on the Mac, an
// .AppImage on Linux.
bool unpack(const std::string& file, const fs::path& into, const Progress& progress, bool sum_checked, std::string* error) {
  std::error_code ec;
  fs::create_directories(into, ec);
  if (!write_text(into / kStagingMark, "being installed by the launcher\n")) return *error = "could not write in " + into.string(), false;
  const std::string name = lower(fs::path(file).filename().string());
  if (ends_with(name, ".zip")) return unzip(file, into, progress, error);
#if !defined(__APPLE__)
  (void)sum_checked;
#endif
#if defined(__APPLE__)
  if (ends_with(name, ".dmg")) return from_dmg(file, into, sum_checked, error);
#elif !defined(_WIN32)
  if (ends_with(name, ".appimage")) return from_appimage(file, into, error);
#endif
#if defined(_WIN32)
  return *error = "the launcher installs a game's .zip on Windows (not its Setup): " + fs::path(file).filename().string(), false;
#elif defined(__APPLE__)
  return *error = "the launcher installs a game's .dmg on the Mac: " + fs::path(file).filename().string(), false;
#else
  return *error = "the launcher installs a game's .AppImage on Linux: " + fs::path(file).filename().string(), false;
#endif
}

// Every regular file under `p` (or `p` itself, a file) by its relative path and SHA-256; links skipped.
std::map<std::string, std::string> tree_hashes(const fs::path& p) {
  std::map<std::string, std::string> out;
  std::error_code ec;
  if (fs::is_regular_file(fs::symlink_status(p, ec))) return {{"", rekit::sha256_path_hex(p)}};
  for (auto it = fs::recursive_directory_iterator(p, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    if (it->is_symlink(ec)) {
      it.disable_recursion_pending();
      continue;
    }
    if (it->is_regular_file(ec)) out[fs::relative(it->path(), p, ec).generic_string()] = rekit::sha256_path_hex(it->path());
  }
  return out;
}

// `from` (a file or a folder) copied whole to `to` (missing): into .rebuild-copy-<to>, every file's SHA-256 checked against the
// original's, then renamed in. Nothing half-copied is left. False with why.
bool copy_checked(const fs::path& from, const fs::path& to, std::string* why) {
  std::error_code ec;
  const fs::path part = to.parent_path() / (std::string(kCopying) + to.filename().string());  // ours by its name (BT-174)
  fs::remove_all(part, ec);
  if (fs::is_directory(fs::symlink_status(from, ec))) {
    const rekit::CopyResult c = rekit::copy_folder(from.string(), part.string(), nullptr);
    if (!c.ok) return *why = c.no_space ? "there is not room for it" : c.error, false;
  } else if (!fs::copy_file(from, part, ec)) {
    return *why = ec.message(), false;
  }
  if (tree_hashes(part) != tree_hashes(from)) return fs::remove_all(part, ec), *why = "the copy did not match the original", false;
  fs::rename(part, to, ec);
  if (ec) return fs::remove_all(part, ec), *why = ec.message(), false;
  return true;
}

// A package that ships no list of its files gets one (the kit's rebuild-files.sha256), so later its data (what the
// game writes beside its program) is told from it. Written before the launcher's record; the staging mark left out.
void list_package(const fs::path& staged) {
  std::error_code ec;
  if (fs::exists(staged / rekit::kFilesManifest, ec)) return;
  std::string why;
  if (!rekit::write_manifest(staged.string(), {{kStagingMark, ""}}, nullptr, &why)) std::printf("mw3: launcher: games: no file list written: %s\n", why.c_str());
}

// What in an older copy is data, not its program (2026-11-28: "remove the old one, transfer old saves over"): install/,
// music/, video/, and anything its manifest doesn't list (without a manifest, anything the new copy in L doesn't
// have: when in doubt, it is kept). Never the launcher's or the kit's own files.
std::vector<fs::path> data_of(const fs::path& old, const fs::path& folder) {
  std::error_code ec;
  std::vector<rekit::ManifestEntry> listed;
  const bool has_list = rekit::parse_manifest(read_text(old / rekit::kFilesManifest), &listed) && !listed.empty();
  std::set<fs::path> program;
  for (const rekit::ManifestEntry& m : listed) program.insert(fs::path(m.path.substr(0, m.path.find('/'))));
  std::vector<fs::path> out;
  for (const auto& e : fs::directory_iterator(old, ec)) {
    const fs::path n = e.path().filename();
    const std::string t = folded(n);
    if (n == fs::path(u::kInstalledName) || n == fs::path(rekit::kGameFolderMark) || n == fs::path(kRootMark) || n == fs::path(rekit::kFilesManifest) ||
        n == fs::path(".DS_Store") || t.rfind(".rebuild-", 0) == 0 || (t.rfind("rekit-", 0) == 0 && n.extension() == ".txt"))
      continue;
    const bool media = n == fs::path("install") || n == fs::path("music") || n == fs::path("video");
    if (!media && (has_list ? program.count(n) > 0 : fs::exists(folder / n, ec))) continue;
    out.push_back(n);
  }
  return out;
}

// ---- A game's folder L (2026-11-28, re-setup-kit's family folder): the program directly in it ----
// The new copy is unpacked into L/.rebuild-part; the old copy's entries go aside into L/.rebuild-old, the new ones come
// in, the record last. Only renames inside L: what stays with the folder (the game's files, its media, the marks, an
// older launcher's <key>/ until the new copy answers) never moves, and nothing beside L is written.
constexpr const char* kPart = ".rebuild-part";
constexpr const char* kNoOldList = "the old copy has no list of its files\n";  // in the aside's mark: a list in L is the new copy's
constexpr const char* kAside = ".rebuild-old";
constexpr const char* kGone = ".rebuild-gone";  // a removed copy on its way out: never put back (and -2, -3, ...)
constexpr const char* kOlder = ".rebuild-older";  // an older launcher's L/<key>, aside while the new copy goes in (its
                                                  // program may share the key's name: mw3 on Linux)

bool is_ours(const fs::path& dir, u::Game g) {  // the launcher's record for g
  std::error_code ec;
  u::InstalledGame rec;
  return fs::is_regular_file(dir / u::kInstalledName, ec) && u::parse_installed(read_text(dir / u::kInstalledName), &rec) &&
         rec.game == u::game_info(g).key;
}
bool marked_for(const fs::path& dir, u::Game g) {
  return read_text(dir / rekit::kGameFolderMark).find("game=" + std::string(u::game_info(g).key) + "\n") != std::string::npos;
}
// portable.txt (every Windows zip ships it): a game installed by a portable launcher is portable; one installed by a
// Setup's launcher keeps the user folder, as its launcher does, so the two share it (rekit/portable.h). An update keeps
// what the folder `into` had (the lead, 2026-11-30): its copy's own portable.txt (in its file list) is replaced by the
// zip's; one the player put there is the player's file, kept in place (data_of), so the zip's is dropped.
void portable_as_launcher(const std::string& prog, const fs::path& into) {
  std::error_code ec;
  bool keep = rekit::portable().on;
  if (fs::exists(into / rekit::kPortableMark, ec)) {
    std::vector<rekit::ManifestEntry> listed;
    keep = false;
    if (rekit::parse_manifest(read_text(into / rekit::kFilesManifest), &listed))
      for (const rekit::ManifestEntry& m : listed) keep = keep || m.path == rekit::kPortableMark;
  }
  if (!keep) fs::remove(fs::path(prog).parent_path() / rekit::kPortableMark, ec);
}

bool stays_in_folder(const fs::path& name, u::Game g) {
  (void)g;
  // user-data: a portable copy's saves and settings (rekit/portable.h), never the program's.
  for (const char* s : {"install", "music", "video", rekit::kPortableData, rekit::kGameFolderMark, kRootMark, kKept, ".DS_Store"})
    if (name == fs::path(s)) return true;
  const std::string n = folded(name);
  return n.rfind(".rebuild-", 0) == 0 || (n.rfind("rekit-", 0) == 0 && name.extension() == ".txt");
}
// The entries of the copy in L, its record first (so a swap stopped part way leaves L without one).
std::vector<fs::path> copy_entries(const fs::path& dir, u::Game g) {
  std::error_code ec;
  std::vector<fs::path> out;
  if (fs::exists(dir / u::kInstalledName, ec)) out.push_back(u::kInstalledName);
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (const fs::path n = e.path().filename(); !stays_in_folder(n, g) && n != fs::path(u::kInstalledName) && n != fs::path(kStagingMark)) out.push_back(n);
  return out;
}

// A folder of ours (its staging mark in it) removed entry by entry, the mark last: a removal that stops part way (on
// Windows a running program can't be deleted, 2026-11-30) keeps the mark, so the next mend tries again. True: all gone.
bool remove_marked(const fs::path& d) {
  std::error_code ec;
  std::vector<fs::path> entries;
  for (const auto& e : fs::directory_iterator(d, ec))
    if (e.path().filename() != fs::path(kStagingMark)) entries.push_back(e.path());
  bool all = true;
  for (const fs::path& e : entries) {
    std::error_code one;
    if (step("remove", e, one)) fs::remove_all(e, one);
    all = all && !fs::exists(fs::symlink_status(e, one));
  }
  if (!all) return false;
  remove_one(d / kStagingMark, ec);
  return remove_one(d, ec);
}

// ---- Whose a file in a copy is (BT-174): what is deleted is named by the copy's own list, all else is the player's ----

// The files `d`'s rebuild-files.sha256 names; none: no list, or one that can't be read.
std::vector<fs::path> list_of(const fs::path& d) {
  std::vector<rekit::ManifestEntry> l;
  std::vector<fs::path> out;
  if (rekit::parse_manifest(read_text(d / rekit::kFilesManifest), &l))
    for (const rekit::ManifestEntry& e : l) out.emplace_back(e.path);
  return out;
}
std::set<std::string> names_of(const fs::path& d) {
  std::set<std::string> out;
  for (const fs::path& p : list_of(d)) out.insert(folded(p));
  out.erase("");
  return out;
}

// Every file and link under `d` and every folder (before what is in it), by its path from `d`; links not followed.
// False: a folder could not be read.
bool walk(const fs::path& d, std::vector<fs::path>* files, std::vector<fs::path>* folders, const fs::path& rel = {}) {
  std::error_code ec;
  bool ok = true;
  auto it = fs::directory_iterator(rel.empty() ? d : d / rel, ec);
  while (!ec && it != fs::directory_iterator()) {
    const fs::path r = rel / it->path().filename();
    std::error_code e;
    if (fs::is_directory(fs::symlink_status(d / r, e))) folders->push_back(r), ok = walk(d, files, folders, r) && ok;
    else files->push_back(r);
    it.increment(ec);
  }
  return ok && !ec;
}

// What of the copy in `d` is the program's: what its list names, the launcher's and the kit's own, a link to something
// in the copy (lists leave links out), and what a signed app's own seal names (a game that updated itself on the Mac
// leaves the launcher's list behind). Without a list only those, the program, and what `also` (the copy put in its
// place) names.
class Owned {
 public:
  Owned(const fs::path& d, u::Game g, const fs::path& also = {}) : d_(d), list_(names_of(d)) {
    has_list_ = !list_.empty();
    if (!has_list_ && !also.empty()) list_ = names_of(also);
    program_ = u::game_info(g).program;
#if defined(_WIN32)
    program_ += ".exe";
#endif
  }
  bool has_list() const { return has_list_; }
  bool operator()(const fs::path& rel) const {
    if (rel.filename() == fs::path(".DS_Store")) return true;
    if (!rel.has_parent_path())
      for (const char* n : {u::kInstalledName, rekit::kFilesManifest, kStagingMark, program_.c_str()})
        if (rel == fs::path(n)) return true;
    const std::string n = folded(rel);
    if (n.empty()) return false;
    return list_.count(n) > 0 || inner_link(rel) || sealed(rel);
  }
  // The app `rel` is in ("MechWarrior 3.app"), "" when none.
  static fs::path app_of(const fs::path& rel) {
    fs::path at;
    for (const fs::path& part : rel) {
      at /= part;
      if (lower(folded(part.extension())) == ".app" && at != rel) return at;
    }
    return {};
  }

 private:
  bool inner_link(const fs::path& rel) const {
    std::error_code ec;
    if (!fs::is_symlink(fs::symlink_status(d_ / rel, ec))) return false;
    const fs::path to = fs::read_symlink(d_ / rel, ec);
    if (ec || to.empty() || to.has_root_path()) return false;
    const fs::path at = (rel.parent_path() / to).lexically_normal();
    return !at.empty() && *at.begin() != fs::path("..") && there(d_ / at);
  }
  bool sealed(const fs::path& rel) const {
    const fs::path app = app_of(rel);
    if (app.empty()) return false;
    const fs::path in = rel.lexically_relative(app / "Contents");
    const std::string n = in.generic_u8string();
    for (const std::string& own : {std::string("Info.plist"), std::string("PkgInfo"), std::string("CodeResources"), std::string("_CodeSignature/CodeResources"), "MacOS/" + program_})
      if (n == own) return true;
    const auto at = seals_.emplace(app, std::string());
    if (at.second) at.first->second = read_text(d_ / app / "Contents" / "_CodeSignature" / "CodeResources");
    for (fs::path p = in; !p.empty() && *p.begin() != fs::path(".."); p = p.parent_path()) {
      const std::string ext = lower(p.extension().generic_u8string());
      if (p != in && ext != ".framework" && ext != ".app" && ext != ".bundle") continue;  // a nested bundle is sealed whole
      std::string key;
      for (const char c : p.generic_u8string()) key += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
      if (at.first->second.find("<key>" + key + "</key>") != std::string::npos) return true;
    }
    return false;
  }
  fs::path d_;
  std::set<std::string> list_;
  bool has_list_ = false;
  std::string program_;
  mutable std::map<fs::path, std::string> seals_;
};

// The same file twice (or the same link).
bool same_file(const fs::path& a, const fs::path& b) {
  std::error_code ec;
  const fs::file_status s = fs::symlink_status(a, ec), t = fs::symlink_status(b, ec);
  if (fs::is_symlink(s) && fs::is_symlink(t)) return fs::read_symlink(a, ec) == fs::read_symlink(b, ec) && !ec;
  if (!fs::is_regular_file(s) || !fs::is_regular_file(t) || fs::file_size(a, ec) != fs::file_size(b, ec) || ec) return false;
  const std::string sum = rekit::sha256_path_hex(a);
  return !sum.empty() && sum == rekit::sha256_path_hex(b);
}

// A place for `rel` in L's "kept files", free. An app's name loses its ".app" there: the Finder would hide what is in it.
fs::path kept_place(const fs::path& dir, const fs::path& rel) {
  fs::path at = dir / kKept;
  for (const fs::path& part : rel) {
    fs::path n = part;
    if (lower(folded(part.extension())) == ".app") n = part.stem(), n += " app";
    at /= n;
  }
  const fs::path first = at;
  for (int n = 2; there(at); ++n) at = first.parent_path() / first.stem(), at += " " + std::to_string(n), at += first.extension();
  return at;
}

// A file of the player's put at `at`, else at `kept`; copied and checked where it can't be moved (another disk). One
// already there and the same: the second goes. False: it stays where it is.
bool give_back(const fs::path& from, const fs::path& at, const fs::path& kept, u::Game g) {
  std::error_code ec;
  if (there(at) && same_file(from, at)) return remove_one(from, ec);
  bool taken = there(at);  // or a file where one of its folders would be
  for (fs::path up = at.parent_path(); !taken && !fs::is_directory(up, ec) && up.has_relative_path(); up = up.parent_path()) taken = there(up);
  const fs::path& to = taken ? kept : at;
  if (make_folder(to.parent_path(), ec)) {
    std::string why;
    if (move_to(from, to, ec) || (ec == std::errc::cross_device_link && copy_checked(from, to, &why) && remove_one(from, ec))) {
      std::printf("mw3: launcher: games: %s: %s is not the program's: kept at %s\n", u::game_info(g).key, say(from.filename()).c_str(), say(to).c_str());
      return true;
    }
  }
  std::printf("mw3: launcher: games: %s: %s is not the program's and could not be moved out: it stays there\n", u::game_info(g).key, say(from).c_str());
  return false;
}

// A copy done with (`d`: put aside, or an older launcher's .<key>.old): first what is not the program's goes back to
// `into` (its own place; "kept files" when that is taken, is inside an app, or when no list tells whose it is), then
// what is the program's is deleted, the list, the record and the mark last, so a stop anywhere goes on where it was.
// True: all gone.
bool drop_copy(const fs::path& d, const fs::path& into, u::Game g) {
  std::error_code ec;
  const bool in_use = is_ours(into, g);
  const Owned mine(d, g, in_use ? into : fs::path());
  std::vector<fs::path> files, folders, own[3];
  bool all = walk(d, &files, &folders);
  bool said = false;
  for (const fs::path& f : files) {
    if (mine(f)) {
      const bool seal = f.filename() == fs::path("CodeResources");
      own[fs::is_symlink(fs::symlink_status(d / f, ec)) ? 0 : seal ? 2 : 1].push_back(f);
      continue;
    }
    if (!mine.has_list() && !said) {
      said = true;
      std::printf("mw3: launcher: games: %s: %s has no list of its files that can be read: what can't be told to be the program's is kept\n", u::game_info(g).key, say(d).c_str());
    }
    const bool own_place = Owned::app_of(f).empty() && (mine.has_list() || !in_use);
    const fs::path kept = kept_place(into, f);
    all = give_back(d / f, own_place ? into / f : kept, kept, g) && all;
  }
  auto last = [](const fs::path& f) { return f == fs::path(rekit::kFilesManifest) || f == fs::path(u::kInstalledName) || f == fs::path(kStagingMark); };
  for (const auto& some : own)
    for (const fs::path& f : some)
      if (!last(f)) all = remove_one(d / f, ec) && all;
  for (auto f = folders.rbegin(); f != folders.rend(); ++f) all = remove_one(d / *f, ec) && all;  // only an empty one goes
  if (!all) return false;
  for (const char* n : {rekit::kFilesManifest, u::kInstalledName, kStagingMark}) remove_one(d / n, ec);
  return remove_one(d, ec);
}

// Every .rebuild-gone in L, and a free name for another.
std::vector<fs::path> gone_in(const fs::path& dir) {
  std::error_code ec;
  std::vector<fs::path> out;
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (fs::is_directory(e.symlink_status(ec)) && folded(e.path().filename()).rfind(kGone, 0) == 0) out.push_back(e.path());
  return out;
}
fs::path free_gone(const fs::path& dir) {
  fs::path at = dir / kGone;
  for (int n = 2; there(at); ++n) at = dir / (kGone + ("-" + std::to_string(n)));
  return at;
}

// `from` back at `to`: renamed whole when nothing is there, else file by file; what is in its place goes to L's
// "kept files" (never deleted), unless it is the same.
bool merge_back(const fs::path& from, const fs::path& to, const fs::path& dir, u::Game g) {
  std::error_code ec;
  if (!there(to)) return move_to(from, to, ec);
  if (fs::is_directory(fs::symlink_status(from, ec)) && fs::is_directory(fs::symlink_status(to, ec))) {
    std::vector<fs::path> names;
    for (const auto& e : fs::directory_iterator(from, ec)) names.push_back(e.path().filename());
    bool ok = !ec;
    for (const fs::path& n : names) ok = merge_back(from / n, to / n, dir, g) && ok;
    return ok && remove_one(from, ec);
  }
  if (same_file(from, to)) return remove_one(from, ec);
  const fs::path kept = kept_place(dir, to.lexically_relative(dir));
  return give_back(to, kept, kept, g) && move_to(from, to, ec);
}

// L without its record and an old copy aside: an update or an uninstall that stopped. The new copy's files come out
// again, back into .rebuild-part: those its list names that are no longer there. Then the old copy's go back, its
// record last (with it in, L is whole). Nothing is deleted. False: not all could be moved; everything stays as it is
// for the next try.
bool put_back(const fs::path& dir, u::Game g) {
  std::error_code ec;
  const fs::path aside = dir / kAside, part = dir / kPart;
  bool ok = true;
  if (is_ours(part, g)) {  // an update
    const auto named = [](const fs::path& d) {  // but portable.txt: portable_as_launcher may have left it out
      std::vector<fs::path> l = list_of(d);
      l.erase(std::remove(l.begin(), l.end(), fs::path(rekit::kPortableMark)), l.end());
      return l;
    };
    std::vector<fs::path> fresh = named(part);
    // Its list moved in already: only then, never the old copy's own (still in L, or put back by a mend that stopped).
    const bool moved_in = !there(part / rekit::kFilesManifest) && there(dir / rekit::kFilesManifest) &&
                          (there(aside / rekit::kFilesManifest) || read_text(aside / kStagingMark) == kNoOldList);
    if (moved_in) fresh = named(dir);
    std::map<fs::path, std::set<fs::path>> in;  // the new copy's files in L, by the entry they are in
    for (const fs::path& f : fresh)
      if (there(dir / f) && !there(part / f)) in[*f.begin()].insert(f);
    if (moved_in) in[rekit::kFilesManifest].insert(rekit::kFilesManifest);
    for (const auto& [top, files] : in) {
      std::vector<fs::path> here, folders;
      bool whole = !there(part / top);
      if (whole && fs::is_directory(fs::symlink_status(dir / top, ec))) {
        whole = walk(dir / top, &here, &folders);
        for (const fs::path& h : here) whole = whole && (files.count(top / h) || fs::is_symlink(fs::symlink_status(dir / top / h, ec)));
      }
      if (whole) {
        ok = move_to(dir / top, part / top, ec) && ok;
        continue;
      }
      for (const fs::path& f : files) ok = make_folder((part / f).parent_path(), ec) && move_to(dir / f, part / f, ec) && ok;
      for (auto f = folders.rbegin(); f != folders.rend(); ++f) remove_one(dir / top / *f, ec);
      remove_one(dir / top, ec);
    }
  }
  if (!ok) return false;
  for (const fs::path& n : copy_entries(aside, g))
    if (n != fs::path(u::kInstalledName)) ok = merge_back(aside / n, dir / n, dir, g) && ok;
  if (!ok) return false;
  return !there(aside / u::kInstalledName) || move_to(aside / u::kInstalledName, dir / u::kInstalledName, ec);
}

// The record is back in L but not all of the copy: a mend or an undo of 2.6.0 or older (the record first) that stopped.
bool half_back(const fs::path& dir, u::Game g) {
  const fs::path aside = dir / kAside;
  if (there(aside / u::kInstalledName) || copy_entries(aside, g).empty()) return false;  // the copy the one in L took the place of
  const std::vector<fs::path> own = list_of(dir), old = list_of(aside);
  for (const fs::path& f : own.empty() ? old : own)
    if (f != fs::path(rekit::kPortableMark) && !there(dir / f) && there(aside / f)) return true;
  return own.empty() && old.empty();
}

// A swap or a removal a stop left part way, mended: with the record in L the copy there is whole and the aside goes;
// without it the old one goes back (put_back). A part left over is ours (its staging mark) and goes. A removed copy
// (.rebuild-gone) goes by its mark, or by its name alone in a folder marked as this game's (an older launcher's
// removal could take the mark first and leave the rest). Only what a list names is ever deleted (drop_copy). False:
// something is held and L is not whole yet; nothing may be installed or removed over it.
bool mend_folder(const fs::path& dir, u::Game g) {
  std::error_code ec;
  if (fs::is_regular_file(dir / rekit::kGameFolderMark, ec) && !marked_for(dir, g)) return true;  // another game's
  if (there(dir / u::kInstalledName) && !is_ours(dir, g)) return true;
  const fs::path aside = dir / kAside, part = dir / kPart;
  for (const fs::path& p : {aside, part})  // a stop just before its mark was written, or after it was taken
    if (fs::is_directory(fs::symlink_status(p, ec)) && fs::is_empty(p, ec)) remove_one(p, ec);
  if (fs::is_regular_file(aside / kStagingMark, ec) || (there(aside) && marked_for(dir, g))) {
    if (!is_ours(dir, g) || half_back(dir, g)) {
      if (!put_back(dir, g)) return std::printf("mw3: launcher: games: %s: a stopped swap in %s can't all be put back yet (a program of it still running?)\n", u::game_info(g).key, say(dir).c_str()), false;
      std::printf("mw3: launcher: games: %s: a stopped swap in %s put back as it was\n", u::game_info(g).key, say(dir).c_str());
      drop_copy(aside, dir, g);  // its mark, and folders left empty
    } else if (const fs::path gone = free_gone(dir); !move_to(aside, gone, ec)) {
      drop_copy(aside, dir, g);
    }
  }
  if (fs::is_regular_file(part / kStagingMark, ec)) remove_marked(part);
  for (const fs::path& gone : gone_in(dir))
    if ((fs::is_empty(gone, ec) || fs::is_regular_file(gone / kStagingMark, ec) || marked_for(dir, g)) && !drop_copy(gone, dir, g))
      std::printf("mw3: launcher: games: %s: %s could not all go yet (a program of it still running?)\n", u::game_info(g).key, say(gone).c_str());
  return !there(aside);
}

// An older launcher's games folder: a <key> it was updating or removing when it stopped. Its .<key>.old is the old copy,
// renamed whole: back when <key> has gone and it is whole, else (its removal was under way) only its deletion goes on.
bool mend_place(const fs::path& root, u::Game g) {
  std::error_code ec;
  const std::string key = u::game_info(g).key;
  for (const std::string& n : {key, std::string(kOlder)}) {
    const fs::path to = root / n, old = root / ("." + n + ".old");
    if (!is_ours(old, g)) continue;
    bool whole = !there(to) && !program_in(old.string(), g).empty();
    for (const fs::path& f : list_of(old)) whole = whole && (there(old / f) || f == fs::path(rekit::kPortableMark));
    if (!whole) {
      drop_copy(old, is_ours(root, g) ? root : to, g);
    } else if (move_to(old, to, ec)) {
      std::printf("mw3: launcher: games: %s: a stopped swap in %s put back as it was\n", key.c_str(), say(root).c_str());
    } else {
      return false;
    }
  }
  return !fs::is_directory(fs::symlink_status(root / key, ec)) || mend_folder(root / key, g);
}
std::string stuck(const fs::path& dir) {
  return "an update or removal that stopped part way in " + say(dir) + " can't be put right yet: close the game and try again";
}

// An older launcher's copy in L/<key> (a 2.x INSTALL TO) put aside in L (.rebuild-older) before the new copy comes in:
// still the copy in use (copy_dir) until the new one's record is in, then removed by finish_move.
bool older_aside(const fs::path& dir, u::Game g, std::string* error) {
  std::error_code ec;
  const fs::path in = dir / u::game_info(g).key;
  if (!is_ours(in, g) || is_ours(dir, g)) return true;
  if (there(dir / kOlder)) return *error = say(dir / kOlder) + " is in the way", false;
  if (!move_to(in, dir / kOlder, ec)) return *error = "the installed copy could not be moved aside (" + ec.message() + "): close the game and try again", false;
  return true;
}

// Each of `names` renamed from one folder to the other, in order; the done ones in `moved`.
bool move_all(const fs::path& from, const fs::path& to, const std::vector<fs::path>& names, std::vector<fs::path>* moved, std::string* why) {
  std::error_code ec;
  for (const fs::path& n : names) {
    if (!move_to(from / n, to / n, ec)) return *why = ec.message(), false;
    moved->push_back(n);
  }
  return true;
}
// Back again, the last first (so a record that went first is back last). False: one could not be; the rest wait for the
// mend at the next start, the record among them.
bool move_undo(const fs::path& from, const fs::path& to, const std::vector<fs::path>& moved) {
  std::error_code ec;
  for (auto n = moved.rbegin(); n != moved.rend(); ++n)
    if (!move_to(to / *n, from / *n, ec)) return false;
  return true;
}

// The new copy (L/.rebuild-part, its record in it) put in place of the old one in L. On a failure, as it was.
bool put_in_folder(const fs::path& dir, u::Game g, std::string* error) {
  std::error_code ec;
  const fs::path part = dir / kPart, aside = dir / kAside;
  if (there(aside)) return *error = stuck(dir), false;
  if (!older_aside(dir, g, error)) return false;
  std::vector<fs::path> out, in;
  auto undo = [&] {
    if (!move_undo(part, dir, in) || !move_undo(dir, aside, out)) return;
    remove_one(aside / kStagingMark, ec), remove_one(aside, ec);
  };
  // What the old copy keeps as its own (2026-11-28: a file the game wrote there) stays where it is.
  const std::vector<fs::path> keep = data_of(dir, part);
  for (const fs::path& n : keep)
    if (!stays_in_folder(n, g) && there(part / n))
      return *error = "the new copy holds " + say(n) + ", which the installed one keeps as its own: nothing was changed", false;
  std::vector<fs::path> fresh = copy_entries(part, g), old;
  if (!fresh.empty() && fresh.front() == fs::path(u::kInstalledName)) std::rotate(fresh.begin(), fresh.begin() + 1, fresh.end());  // its record last
  for (const auto& e : fs::directory_iterator(part, ec))
    if (stays_in_folder(e.path().filename(), g) && e.path().filename() != fs::path(kStagingMark))
      return *error = "the new copy holds " + say(e.path().filename()) + ", which stays with the game's folder (no release ships it)", false;
  for (const fs::path& n : copy_entries(dir, g))  // its record first
    if (std::find(keep.begin(), keep.end(), n) == keep.end()) old.push_back(n);
  std::string why;
  if (!write_mark(aside, there(dir / rekit::kFilesManifest) ? "" : kNoOldList)) return undo(), *error = say(dir) + " could not be written to", false;
  if (!move_all(dir, aside, old, &out, &why)) return undo(), *error = "the installed copy could not be moved aside (" + why + "): close the game and try again", false;
  if (!move_all(part, dir, fresh, &in, &why)) return undo(), *error = "the new copy could not be put in place (" + why + "); the installed one is kept", false;
  remove_marked(part);
  const fs::path gone = free_gone(dir);  // the new copy whole (its record in): the old one never put back
  drop_copy(move_to(aside, gone, ec) ? gone : aside, dir, g);
  return true;
}

// The unpacked folder put in place of an older launcher's <root>/<key> (while L can't take it): moved into it, then as
// in L.
bool put_in_place(const std::string& root, u::Game g, const fs::path& staged, std::string* error) {
  std::error_code ec;
  const fs::path to = fs::path(root) / u::game_info(g).key;
  if (there(to) && !is_ours(to, g) && !(fs::is_directory(fs::symlink_status(to, ec)) && fs::is_empty(to, ec)))
    return *error = say(to) + " is not a game the launcher installed: move it and try again", false;
  if (!make_folder(to, ec) || !move_to(staged, to / kPart, ec)) return *error = "the new copy could not be put in place (" + ec.message() + ")", false;
  const bool ok = put_in_folder(to, g, error);
  if (!ok && !there(to / kAside)) remove_marked(to / kPart), fs::remove(to, ec);  // the folder only when empty
  return ok;
}

// The copy in `dir` removed: its own entries aside, its record first, then deleted; a file it can't move, and all go
// back. What is not the program's stays (its list says; without one, only what is surely the program's goes).
bool remove_copy(const fs::path& dir, u::Game g, std::string* error) {
  std::error_code ec;
  const fs::path aside = dir / kAside;
  if (!mend_folder(dir, g)) return *error = stuck(dir), false;
  if (!is_ours(dir, g)) return *error = say(dir) + " holds no copy of the launcher's", false;
  const Owned mine(dir, g);
  if (!mine.has_list()) std::printf("mw3: launcher: games: %s: %s has no list of its files that can be read: what can't be told to be the program's is kept\n", u::game_info(g).key, say(dir).c_str());
  std::vector<fs::path> take, moved;
  for (const fs::path& n : copy_entries(dir, g)) {
    std::vector<fs::path> files, folders;
    bool own = mine(n);
    if (!own && fs::is_directory(fs::symlink_status(dir / n, ec))) {
      walk(dir / n, &files, &folders);
      for (const fs::path& f : files) own = own || (f.filename() != fs::path(".DS_Store") && mine(n / f));
    }
    if (own) take.push_back(n);
    else std::printf("mw3: launcher: games: %s: %s kept (not the program's)\n", u::game_info(g).key, say(dir / n).c_str());
  }
  std::string why;
  const fs::path gone = free_gone(dir);
  // The last move: whole aside, and a removal stopped from here on is never put back.
  if (!write_mark(aside) || !move_all(dir, aside, take, &moved, &why) || !move_to(aside, gone, ec)) {
    if (why.empty()) why = ec ? ec.message() : "its folder can't be written to";
    if (move_undo(dir, aside, moved)) remove_one(aside / kStagingMark, ec), remove_one(aside, ec);
    return *error = "it could not be removed (" + why + "): close the game and try again", false;
  }
  drop_copy(gone, dir, g);
  return true;
}

void make_runnable(const std::string& program) {
#if !defined(_WIN32)
  std::error_code ec;
  if (!program.empty())
    fs::permissions(program, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
#else
  (void)program;
#endif
}

}  // namespace

bool unzip_staged(const std::string& zip, const std::string& into, std::string* error) {
  if (!clear_ours(into, kStagingMark, error)) return false;
  return unpack(zip, into, nullptr, false, error);
}

bool clear_staged(const std::string& dir) {
  std::string error;
  return clear_ours(dir, kStagingMark, &error);
}

#if defined(__APPLE__)
void detach_soon(const std::string& mount) {
  static const char* const kScript =
      "( for k in 1 2 3; do /usr/bin/hdiutil detach \"$1\" -force && break; sleep 5; done; /bin/rmdir \"$1\" ) "
      "</dev/null >/dev/null 2>&1 &";
  // Its own session (POSIX_SPAWN_SETSID): what ends the launcher's process group (a terminal closed) never cuts it off.
  const char* argv[] = {"/bin/sh", "-c", kScript, "sh", mount.c_str(), nullptr};
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID);
  posix_spawn_file_actions_t io;
  posix_spawn_file_actions_init(&io);
  for (int fd : {0, 1, 2}) posix_spawn_file_actions_addopen(&io, fd, "/dev/null", fd == 0 ? O_RDONLY : O_WRONLY, 0);
  pid_t pid = -1;
  int code = posix_spawn(&pid, argv[0], &io, &attr, const_cast<char* const*>(argv), environ);
  posix_spawn_file_actions_destroy(&io);
  posix_spawnattr_destroy(&attr);
  if (code == 0) {
    int status = 0;
    waitpid(pid, &status, 0);  // the shell ends at once; its background part goes on
    code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  }
  std::printf("mw3: launcher: games: %s detaching behind the install (%d)\n", mount.c_str(), code);
}

int clear_old_mounts() {
  std::error_code ec;
  const fs::path tmp = fs::temp_directory_path(ec);
  if (ec) return 0;
  const long long now = static_cast<long long>(std::chrono::steady_clock::now().time_since_epoch().count());
  const long long ten_minutes = static_cast<long long>(std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::minutes(10)).count());
  int cleared = 0;
  for (const auto& e : fs::directory_iterator(tmp, ec)) {
    const std::string name = e.path().filename().string();
    std::string rest;
    for (const char* kind : {"game-mount-", "update-mount-", "stage-mount-"})
      if (const std::string prefix = sdlfe::family::get().temp_stem + kind; name.rfind(prefix, 0) == 0) rest = name.substr(prefix.size());
    if (rest.empty() || !e.is_directory(ec)) continue;
    char* end = nullptr;
    const long long made = std::strtoll(rest.c_str(), &end, 10);
    if (end == rest.c_str() || (made <= now && now - made < ten_minutes)) continue;  // an install or a detach under way
    struct stat in{}, above{};
    const bool mounted = ::stat(e.path().c_str(), &in) == 0 && ::stat(tmp.c_str(), &above) == 0 && in.st_dev != above.st_dev;
    if (mounted) detach_soon(e.path().string());
    else if (fs::is_empty(e.path(), ec) && fs::remove(e.path(), ec)) std::printf("mw3: launcher: games: removed the empty %s\n", e.path().string().c_str());
    else continue;
    ++cleared;
  }
  return cleared;
}
#else
void detach_soon(const std::string&) {}
int clear_old_mounts() { return 0; }
#endif

std::string root(bool hidden) {
  if (const char* d = sdlfe::family::env("GAMES_DIR")) return d;
  if (hidden) return {};
#if defined(_WIN32)
  const char* base = std::getenv("LOCALAPPDATA");
  if (!base || !*base) return {};
  return (fs::path(base) / sdlfe::family::get().name / "games").string();
#elif defined(__APPLE__)
  const char* home = std::getenv("HOME");
  if (!home || !*home) return {};
  return (fs::path(home) / "Library" / "Application Support" / sdlfe::family::get().name / "games").string();
#else
  const char* xdg = std::getenv("XDG_DATA_HOME");
  const char* home = std::getenv("HOME");
  const fs::path base = xdg && *xdg ? fs::path(xdg) : home && *home ? fs::path(home) / ".local" / "share" : fs::path();
  if (base.empty()) return {};
  return (base / sdlfe::family::get().name / "games").string();
#endif
}

std::string root_moved(const std::string& root, const std::string& cfg) {
  if (root.empty() || sdlfe::family::env("GAMES_DIR")) return root;
  const fs::path base = fs::path(root).parent_path().parent_path();
  const fs::path old = base / rekit::kOldOrg / sdlfe::family::get().name / "games";
  std::error_code ec;
  if (!fs::is_directory(old, ec)) return root;
#if defined(REKIT_LAUNCHER_PACKAGE)
  const rekit::FolderMove m = rekit::move_once(old.string(), root);
  if (m.kind == rekit::FolderMove::kFailed) {
    std::fprintf(stderr, "mw3: the games folder: %s; %s stays in use\n", m.error.c_str(), old.string().c_str());
    return old.string();
  }
  if (m.kind == rekit::FolderMove::kMoved) {
    rekit::data_folder::retarget_config(cfg, {{old.string(), root}});
    rekit::remove_if_empty(old.parent_path().string(), 2);  // MicroProse/BattleTech, then MicroProse when empty
    std::printf("mw3: the games folder: %s moved to %s\n", old.string().c_str(), root.c_str());
  }
  return root;
#else
  (void)cfg;
  const bool fresh = !fs::exists(root, ec) || (fs::is_directory(root, ec) && fs::is_empty(root, ec));
  return fresh ? old.string() : root;
#endif
}

std::string program_in(const std::string& dir, u::Game g) {
  std::error_code ec;
  if (dir.empty() || !fs::is_directory(dir, ec)) return {};
  const std::string prog = u::game_info(g).program;
#if defined(_WIN32)
  const std::string file = prog + ".exe";
#else
  const std::string file = prog;
#endif
  for (const fs::path& p : {fs::path(dir) / file, fs::path(dir) / "usr" / "bin" / file, fs::path(dir) / "squashfs-root" / "usr" / "bin" / file})
    if (fs::is_regular_file(p, ec)) return p.string();
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (e.path().extension() == ".app") {
      const fs::path p = e.path() / "Contents" / "MacOS" / file;
      if (fs::is_regular_file(p, ec)) return p.string();
    }
  return {};
}

std::string family_place(u::Game g, bool hidden, std::string* why) {
  const std::string root = family_folder(hidden, why);
  return root.empty() ? std::string() : place_in(root, g);
}

std::vector<std::string> folders_with(const std::string& root, const char* file, u::Game g) {
  std::vector<std::string> out;
  std::error_code ec;
  if (root.empty()) return out;
  const fs::path usual = fs::path(root) / game_folder_name(g);
  const std::string line = "game=" + std::string(u::game_info(g).key);
  const auto of_g = [&](const fs::path& dir) {
    std::istringstream text(read_text(dir / file));
    for (std::string l; std::getline(text, l);) {
      if (!l.empty() && l.back() == '\r') l.pop_back();
      if (l == line) return true;
    }
    return false;
  };
  const bool first = of_g(usual);
  for (auto it = fs::directory_iterator(root, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    std::error_code e2;
    if (it->is_directory(e2) && of_g(it->path()) && !(first && fs::equivalent(it->path(), usual, e2))) out.push_back(it->path().string());
  }
  std::sort(out.begin(), out.end());
  if (first) out.insert(out.begin(), usual.string());
  return out;
}

std::string place_in(const std::string& root, u::Game g) {
  const std::vector<std::string> marked = folders_with(root, rekit::kGameFolderMark, g);
  std::string best, tag, why;
  for (const std::string& dir : marked)
    if (u::InstalledGame rec; installed(dir, g, &rec, nullptr) && (best.empty() || u::compare_game(rec.tag, tag) > 0)) best = dir, tag = rec.tag;
  for (const std::string& dir : marked)
    if (best.empty() && can_place(dir, g, &why)) best = dir;  // no copy in it: the player's files, or a stopped install
  return best.empty() ? (fs::path(root) / game_folder_name(g)).string() : best;
}

std::string family_folder(bool hidden, std::string* why) {
  if (why) why->clear();
  if (const char* d = sdlfe::family::env("GAMES_DIR")) return d;
  if (hidden) return {};
  // A portable launcher's family root is its own folder (rekit/portable.h): nothing outside it, no record looked up.
  if (const rekit::Portable& p = rekit::portable(); p.on) return fs::path(p.data).parent_path().string();
  std::string w;
  const std::string root = rekit::family_root(false, &w);
  if (why) *why = w;
  return root;
}

void mend(const std::string& folder, u::Game g) {
  std::error_code ec;
  if (folder.empty() || !fs::is_directory(folder, ec)) return;
  if (marked_for(folder, g)) mend_folder(folder, g);
  if (fs::is_regular_file(fs::path(folder) / kRootMark, ec)) mend_place(folder, g);
}

std::string copy_dir(const std::string& place, u::Game g) {
  if (place.empty()) return {};
  const fs::path p(place), old = p / u::game_info(g).key;
  if (is_ours(p, g)) return place;
  return is_ours(old, g) ? old.string() : is_ours(p / kOlder, g) ? (p / kOlder).string() : place;
}

bool can_place(const std::string& folder, u::Game g, std::string* why) {
  std::error_code ec;
  const fs::path dir(folder);
  if (folder.empty()) return *why = "there is no folder for it", false;
  const fs::file_status st = fs::symlink_status(dir, ec);
  if (!fs::exists(st)) return true;
  if (!fs::is_directory(st)) return *why = folder + " is a file, not a folder", false;
  if (bare_folder(dir)) return true;
  if (fs::is_regular_file(dir / rekit::kGameFolderMark, ec) && !marked_for(dir, g)) return *why = folder + " is another game's folder", false;
  if (!marked_for(dir, g)) return *why = folder + " holds files that are not this game's", false;
  if (fs::exists(dir / u::kInstalledName, ec) && !is_ours(dir, g)) return *why = folder + " holds another game the launcher installed", false;
  if (is_ours(dir, g)) return true;
  bool unreadable = false;
  if (fs::exists(dir / u::game_info(g).key, ec) && !is_ours(dir / u::game_info(g).key, g))
    return *why = folder + " holds " + u::game_info(g).key + ", which is not the launcher's (a copy installed another way)", false;
  std::vector<std::string> stay{"install", "music", "video", rekit::kPortableData, kPart, kAside, kOlder, kKept, u::game_info(g).key};
  stay.push_back(kIncoming);  // an install from a file unpacked in it (BT-117)
  for (const fs::path& p : gone_in(dir)) stay.push_back(p.filename().string());  // a removed copy not all gone yet
  const std::string other = rekit::first_stranger(folder, "", stay, &unreadable);
  if (unreadable) return *why = folder + " could not be read through", false;
  if (!other.empty()) return *why = folder + " holds " + other + ", which is not the launcher's (a copy installed another way)", false;
  return true;
}

void record_family_root(const std::string& folder, bool hidden) {
  if (hidden || sdlfe::family::env("GAMES_DIR") || folder.empty() || !rekit::may_record_run(folder, false)) return;
  const std::string root = fs::path(folder).parent_path().string();
  rekit::FamilyRoot was;
  if (rekit::read_family_root(&was) && was.root == root) return;
  rekit::FamilyRoot r;
  r.root = root, r.scope = "user", r.by = "launcher";
  std::string why;
  if (rekit::write_family_root(r, &why)) std::printf("mw3: launcher: games: the family folder recorded: %s\n", root.c_str());
  else std::printf("mw3: launcher: games: the family folder could not be recorded: %s\n", why.c_str());
}


Moved finish_move(const std::string& folder, u::Game g, const std::string& old_in, const Repoint& repoint) {
  Moved m;
  std::error_code ec;
  const fs::path to(folder);
  fs::path from(old_in);
  if (!is_ours(from, g) && from.parent_path() == to && is_ours(to / kOlder, g)) from = to / kOlder;  // put aside for the swap
  const std::string old = from.string();
  if (old_in.empty() || !is_ours(from, g)) return m.words = "no older copy of the launcher's to remove", m;
  if (!is_ours(to, g)) return m.words = "the new copy is not in " + folder + ": the older one at " + old + " stays", m;
  const std::string prog = program_in(folder, g), id = kit_id(g);
  rekit::Status s;
  std::string why;
  if (!kit_status(prog, &s, {}, 20, &why)) return m.words = "the new copy did not answer its status (" + why + "): the older one at " + old + " stays", m;
  if (!id.empty() ? s.game != id : older_kit_id(s.game))
    return m.words = "the new copy's status names " + s.game + ": the older one at " + old + " stays", m;
  if (s.state != rekit::Status::kReady)
    return m.words = "the new copy's files are " + rekit::state_name(s.state) + ": the older one at " + old + " stays", m;
  // Its data carried into L first, each copied and checked; anything that can't be, and the older copy stays whole.
  std::vector<fs::path> data = data_of(from, to);
  for (const fs::path& n : data) {
    const fs::path at = to / n;
    if (fs::exists(fs::symlink_status(at, ec))) {
      if (tree_hashes(at) == tree_hashes(from / n)) continue;  // carried already (a stopped earlier try)
      return m.words = at.string() + " is there already and differs from the older copy's: the older copy at " + old + " stays, with its " +
                       n.string(),
             m;
    }
    if (!copy_checked(from / n, at, &why)) return m.words = "its " + n.string() + " could not be copied into " + folder + " (" + why + "): the older copy at " + old + " stays", m;
    std::printf("mw3: launcher: games: %s: %s copied into %s and checked\n", u::game_info(g).key, (from / n).string().c_str(), folder.c_str());
    m.carried.push_back(n.string());
    if (n == fs::path("install")) m.install_from = (from / "install").string(), m.install_to = at.string();
  }
  if (!m.install_from.empty() && repoint) repoint(m.install_from, m.install_to);  // the game's install= follows, before the old goes
  const fs::path aside = from.parent_path() / ("." + from.filename().string() + ".old");
  if (there(aside)) return m.words = say(aside) + " is in the way: the older copy at " + old + " stays", m;
  if (!move_to(from, aside, ec)) return m.words = "the older copy at " + old + " could not be moved aside (" + ec.message() + ")", m;
  for (const fs::path& n : data)  // each copied and checked above
    if (step("remove", aside / n, ec)) fs::remove_all(aside / n, ec);
  drop_copy(aside, to, g);  // the player's files among its own go into L; a failure leaves .old, mended at the next start
  m.removed = true;
  // An older launcher's games folder left with nothing but its mark (every copy moved out): gone too, no clutter.
  if (const fs::path up = from.parent_path(); up != to && fs::is_regular_file(up / kRootMark, ec) && !fs::exists(up / rekit::kGameFolderMark, ec)) {
    bool bare = true;
    for (const auto& e : fs::directory_iterator(up, ec))
      if (const fs::path n = e.path().filename(); n != fs::path(kRootMark) && n != fs::path(".DS_Store")) bare = false;
    if (bare && !ec) {
      for (const char* n : {kRootMark, ".DS_Store"}) fs::remove(up / n, ec);
      if (fs::remove(up, ec)) std::printf("mw3: launcher: games: the older games folder %s, empty now, removed\n", up.string().c_str());
    }
  }
  m.words = "the older copy at " + old + " removed (the new one in " + folder + " answered, its files ready" +
            (m.carried.empty() ? std::string(")") : "; carried over and checked first: " + [&] {
              std::string l;
              for (const std::string& c : m.carried) l += (l.empty() ? "" : ", ") + c;
              return l;
            }() + ")");
  return m;
}

bool installed(const std::string& root, u::Game g, u::InstalledGame* record, std::string* program) {
  if (root.empty()) return false;
  const fs::path dir = copy_dir(root, g);
  std::error_code ec;
  if (!fs::is_regular_file(dir / u::kInstalledName, ec)) return false;
  u::InstalledGame rec;
  if (!u::parse_installed(read_text(dir / u::kInstalledName), &rec) || rec.game != u::game_info(g).key) return false;
  const std::string prog = program_in(dir.string(), g);
  if (prog.empty()) return false;
  if (record) *record = rec;
  if (program) *program = prog;
  return true;
}

bool copy_of(const std::string& folder, const std::string& key) {
  std::error_code ec;
  const fs::path at(folder);
  for (const fs::path& d : {at, at / key, at / kOlder, at / kAside}) {  // the last two: a swap a stop left part way
    u::InstalledGame rec;
    if (fs::is_regular_file(d / u::kInstalledName, ec) && u::parse_installed(read_text(d / u::kInstalledName), &rec) && rec.game == key) return true;
  }
  return false;
}

std::string program_version(const std::string& bin) {
  const std::string tag = std::string("MW3-PROGRAM") + "-VERSION:";  // not whole in this file's own strings
  std::FILE* f = std::fopen(bin.c_str(), "rb");
  if (!f) return {};
  std::string buf, out;
  std::vector<char> chunk(1 << 20);
  for (size_t n; out.empty() && (n = std::fread(chunk.data(), 1, chunk.size(), f)) > 0;) {
    buf.append(chunk.data(), n);
    for (size_t at = buf.find(tag); at != std::string::npos; at = buf.find(tag, at + 1)) {
      const size_t from = at + tag.size(), end = buf.find('\0', from);
      if (end == std::string::npos) break;  // its end in the next chunk
      const std::string v = buf.substr(from, end - from);
      if (!v.empty() && v.size() < 64 && std::all_of(v.begin(), v.end(), [](char c) { return c > ' ' && c < 127; })) {
        out = v;
        break;
      }
    }
    if (buf.size() > 256) buf.erase(0, buf.size() - 256);  // a tag across the chunks' edge
  }
  std::fclose(f);
  return out;
}

namespace {
// Both homes (2026-11-22): git.owenmorgan.com, then GitHub; the newest on either (release_lists).
std::vector<u::Answer> game_answers(u::Game g, const char* log) {
  return ask_lists(release_lists(sdlfe::family::env("GAMES_API"), u::game_info(g).repo, sdlfe::settings::whole(sdlfe::settings::kReleasesCount)),
                   sdlfe::settings::whole(sdlfe::settings::kReleasesSeconds), allow_file(), std::string(log) + u::game_info(g).key);
}
}  // namespace

u::GameCheck check(u::Game g, const std::string& installed_tag) {
  // The signed catalog's newest release first (BT-97): nothing asked, unless it has none or lags the installed copy.
  if (u::GameCheck c; u::judge_latest(g, installed_tag, u::this_platform(), &c)) {
    std::printf("mw3: launcher: games: %s: %s from the catalog, nothing asked\n", u::game_info(g).key, c.release.tag.c_str());
    return c;
  }
  return u::judge_game(g, installed_tag, game_answers(g, "games: "), u::this_platform());
}

std::vector<u::Notes> ask_notes(u::Game g) {
  return u::judge_game(g, "", game_answers(g, "notes: "), u::this_platform()).notes;
}

Done install_release(const std::string& root, u::Game g, const u::Release& r, const Progress& progress, const Meter* meter, bool folder,
                     const std::function<bool()>& may_put) {
  Done d;
  d.game = g;
  const std::string name = u::game_info(g).name, version = u::game_version(r.tag);
  std::string error;
  if (folder) {  // the game's folder L (2026-11-28): its program directly in it
    if (!mend_folder(root, g)) return d.words = "Nothing was installed: " + stuck(root) + ".", d;
    if (!can_place(root, g, &error) || (!marked_for(root, g) && !claim_game_folder(root, g, &error)))
      return d.words = "Nothing was installed: " + error + ".", d;
  } else if (!own_root(root, &error)) {
    return d.words = "Nothing was installed: " + error + ".", d;
  } else if (!mend_place(root, g)) {
    return d.words = "Nothing was installed: " + stuck(root) + ".", d;
  }
  const u::Asset* file = u::game_asset(g, r, u::this_platform());
  if (!file) return d.words = "This release of " + name + " has no file for this computer.", d;
  std::error_code ec;
  const fs::path dl_dir = fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "games");  // ours alone
  fs::create_directories(dl_dir, ec);
  struct EmptyGoes {  // the folder too, once its download is removed (it stays while another one is in it)
    fs::path dir;
    ~EmptyGoes() { std::error_code e; if (fs::is_empty(dir, e)) fs::remove(dir, e); }
  } empty_goes{dl_dir};
  const std::string path = (dl_dir / file->name).string();
  // GitHub first, git.owenmorgan.com when it fails (download_checked), each against its SHA256SUMS line.
  const Fetched f = download_checked(r, file->name, path,
                                     [&](double x, uint64_t got, bool checking) {
                                       if (meter && checking && meter->ended) meter->ended();
                                       else if (meter && !checking && meter->bytes) meter->bytes(got);
                                       return !progress || progress(x * 0.8, checking ? std::string("Checking the download") : "Downloading " + name + " " + version);
                                     },
                                     allow_file(), "games download");
  if (meter && meter->ended) meter->ended();  // a failure's words, a cancel: past the bytes
  switch (f.why) {
    case Fetched::kOk: break;
    case Fetched::kCancelled: d.cancelled = true; return d.words = "The download was canceled. Nothing was installed.", d;
    default: return d.words = fetched_words(f, file->name), d;
  }
  const std::string got = f.sha256;
  const fs::path staged = fs::path(root) / (folder ? kPart : kIncoming);
  if (!clear_ours(staged, kStagingMark, &error)) return fs::remove(path, ec), d.words = "Nothing was installed: " + error + ".", d;
  if (progress) progress(0.85, "Installing " + name + " " + version);
  if (!unpack(path, staged, nullptr, true, &error)) {
    fs::remove(path, ec);
    std::string e2;
    clear_ours(staged, kStagingMark, &e2);
    return d.words = "Nothing was installed: " + error + ".", d;
  }
  fs::remove(path, ec);
  const std::string inside = program_in(staged.string(), g);
  if (inside.empty()) {
    std::string e2;
    clear_ours(staged, kStagingMark, &e2);
    return d.words = file->name + " does not hold " + name + "'s program, so nothing was installed.", d;
  }
  make_runnable(inside);
  portable_as_launcher(inside, folder ? fs::path(root) : fs::path(root) / u::game_info(g).key);
  list_package(staged);
  if (may_put && !may_put()) {  // BT-136: stopped while it waited for the game to close
    std::string e2;
    clear_ours(staged, kStagingMark, &e2);
    d.cancelled = true;
    return d.words = name + " " + version + " was not put in place: the launcher closed first.", d;
  }
  if (!write_text(staged / u::kInstalledName, u::installed_text({u::game_info(g).key, r.tag, file->name, got, "github"})) ||
      !(folder ? put_in_folder(root, g, &error) : put_in_place(root, g, staged, &error))) {
    std::string e2;
    if (!folder || !there(fs::path(root) / kAside)) clear_ours(staged, kStagingMark, &e2);  // else the mend needs it
    return d.words = "Nothing was installed: " + error + ".", d;
  }
  d.ok = true, d.github = f.github;
  d.program = program_in(copy_dir(root, g), g);
  d.words = name + " " + version + " is installed.";
  return d;
}

FileCheck check_file(const std::string& file) {
  FileCheck c;
  c.sha256 = rekit::sha256_path_hex(fs::u8path(file));  // UTF-8, as the picker gives it
  std::error_code ec;
  const fs::path sums = fs::u8path(file).parent_path() / "SHA256SUMS";
  const std::string name = fs::u8path(file).filename().string();
  if (!fs::is_regular_file(sums, ec)) {
    c.words = "It can't be checked: put the SHA256SUMS file from the same release page beside it.";  // the file the player must add, named
    return c;
  }
  const std::string want = u::sums_line(read_text(sums), name);
  if (want.empty()) {
    c.words = "It is not a file of this release, so it can't be checked.";
    return c;
  }
  c.kind = want == c.sha256 ? FileCheck::kMatches : FileCheck::kMismatch;
  std::printf("mw3: launcher: games: %s %s its SHA256SUMS line (%s)\n", name.c_str(), want == c.sha256 ? "matches" : "does not match", c.sha256.c_str());
  c.words = c.kind == FileCheck::kMatches ? name + " checked: it is the release's file."
                                          : "That file arrived damaged, or is not this release's file. Nothing was installed.";
  return c;
}

Done install_file(const std::string& root, const std::function<std::string(u::Game)>& folder_of, const std::string& file,
                  const std::string& sha256, const Progress& progress, const std::string& stage_in) {
  Done d;
  std::string error;
  std::error_code ec;
  const std::string name = fs::path(file).filename().string();
  if (!fs::is_regular_file(file, ec)) return d.words = name + " is not there.", d;
  if (!own_root(root, &error)) return d.words = "Nothing was installed: " + error + ".", d;
  const fs::path staged = fs::path(stage_in.empty() ? root : stage_in) / kIncoming;
  if (!clear_ours(staged, kStagingMark, &error)) return d.words = "Nothing was installed: " + error + ".", d;
  if (progress) progress(0.1, "Unpacking " + name);
  auto fail = [&](const std::string& words) {
    std::string e2;
    clear_ours(staged, kStagingMark, &e2);
    d.words = words;
    return d;
  };
  if (!unpack(file, staged, [&](double x, const std::string& w) { return !progress || progress(0.1 + x * 0.8, w); }, false, &error))
    return fail("Nothing was installed: " + error + ".");
  // Which game: the one program of ours in it.
  std::vector<u::Game> found;
  for (int i = 0; i < u::game_count(); ++i)  // a fetched catalog's new games too (b7)
    if (!program_in(staged.string(), u::game_at(i)).empty()) found.push_back(u::game_at(i));
  if (found.empty()) return fail(name + " holds none of the games (mw3, mw3pm or mw1), so nothing was installed.");
  if (found.size() > 1) return fail(name + " holds more than one game (the full package): pick one game's own download.");
  const u::Game g = found.front();
  d.game = g;
  const std::string prog = program_in(staged.string(), g);
  make_runnable(prog);
  // Into the game's folder L (2026-11-28), its program directly in it; the games folder's <key> only for a copy of an
  // older launcher's there while L can't take it.
  const std::string folder = folder_of ? folder_of(g) : std::string();
  portable_as_launcher(prog, !folder.empty() ? fs::path(folder) : fs::path(root) / u::game_info(g).key);  // L, as almost always
  std::string tag = program_version(prog);
  if (tag.empty()) tag = "unknown";
  list_package(staged);
  if (!write_text(staged / u::kInstalledName, u::installed_text({u::game_info(g).key, tag, name, sha256, "file"})))
    return fail("Nothing was installed: " + error + ".");
  std::string why;
  const bool mended = folder.empty() || mend_folder(folder, g);
  if (!mended || !mend_place(root, g)) return fail("Nothing was installed: " + stuck(mended ? root : folder) + ".");
  const bool in_folder = !folder.empty() && can_place(folder, g, &why);
  if (!folder.empty() && !in_folder) {
    if (!installed(root, g, nullptr, nullptr)) return fail("Nothing was installed: " + why + ".");
    std::printf("mw3: launcher: games: %s: %s, so the update stays in %s\n", u::game_info(g).key, why.c_str(), root.c_str());
  }
  if (in_folder) {
    if (!marked_for(folder, g) && !claim_game_folder(folder, g, &error)) return fail("Nothing was installed: " + error + ".");
    const fs::path part = fs::path(folder) / kPart;
    fs::rename(staged, part, ec);  // one disk; else copied across
    if (ec) {
      const rekit::CopyResult c = rekit::copy_folder(staged.string(), part.string(), nullptr);
      if (!c.ok) return remove_marked(part), fail("Nothing was installed: " + (c.no_space ? "there is not room for it in " + folder : c.error) + ".");
    }
    if (!put_in_folder(folder, g, &error)) {
      std::string e2;
      if (!there(fs::path(folder) / kAside)) clear_ours(part, kStagingMark, &e2);  // else the mend needs it
      return fail("Nothing was installed: " + error + ".");
    }
  } else if (!put_in_place(root, g, staged, &error)) {
    return fail("Nothing was installed: " + error + ".");
  }
  std::string e3;
  clear_ours(staged, kStagingMark, &e3);  // copied across: the unpacked one goes
  d.ok = true;
  d.program = program_in(in_folder ? folder : copy_dir(root, g), g);
  d.words = std::string(u::game_info(g).name) + (tag == "unknown" ? std::string() : " " + u::game_version(tag)) + " is installed from " + name + ".";
  return d;
}

// The game's folder name, the same everywhere (re-setup-kit's DESIGN.md, The family folder): its catalog "folder",
// else its name. FIX (bug), 2026-11-28: a fixed table of six, read past its end for a catalog's seventh game (Revenge
// Rebuild). FIX (bug), BT-204: its name alone, so "MechWarrior 3: Pirate's Moon" (12-17) lost every copy in "Pirate's
// Moon" and could not be made on Windows.
std::string game_folder_name(u::Game g) {
  if (const std::string& f = u::catalog_game(g).folder; !f.empty()) return f;
  const std::string safe = folder_safe(u::game_info(g).name);
  return safe.empty() ? std::string(u::game_info(g).key) : safe;
}

std::string folder_safe(const std::string& name) {
  std::string out;
  for (const char c : name)
    if (c == ':') out += out.empty() || out.back() == ' ' ? "-" : " -";
    else out += static_cast<unsigned char>(c) < 32 || std::strchr("\\/*?\"<>|", c) ? '-' : c;
  while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
  return out;
}

std::string game_folder_in(const std::string& picked, u::Game g) {
  std::error_code ec;
  const fs::path p(picked), mark = p / rekit::kGameFolderMark;
  if (!fs::exists(p, ec) || fs::is_empty(p, ec)) return picked;
  if (fs::is_regular_file(mark, ec) && read_text(mark).find("game=" + std::string(u::game_info(g).key) + "\n") != std::string::npos) return picked;
  return place_in(picked, g);
}

bool claim_game_folder(const std::string& dir, u::Game g, std::string* error) {
  std::error_code ec;
  const fs::path mark = fs::path(dir) / rekit::kGameFolderMark;
  const std::string key = u::game_info(g).key;
  if (fs::is_regular_file(mark, ec))
    return read_text(mark).find("game=" + key + "\n") != std::string::npos ||
           (*error = dir + " is another game's folder: pick another", false);
  if (fs::exists(dir, ec) && !(fs::is_directory(dir, ec) && bare_folder(dir)))  // the games folder itself included
    return *error = dir + " holds files that are not this game's: pick an empty folder", false;
  if (!own_root(dir, error)) return false;  // new or empty: the games folder's mark first
  if (!write_text(mark, "# A game's folder, made by the " + sdlfe::family::get().product + " launcher or the game's setup: its program and its game files.\ngame=" + key + "\n"))
    return *error = dir + " could not be written to", false;
  return true;
}

// The object alone, whatever else came with it (2.1.1, mech1-remake-re #2: its errors share the stream, and a line
// holding a '{' before the status broke the first-'{' slice): from the writer's own start, rekit's {"kit":, the last
// one, to its matching '}' (strings skipped); else the first '{' to the last '}' as before. "" none.
static std::string kit_object(const std::string& said) {
  size_t a = said.rfind("{\"kit\":"), b = std::string::npos;
  if (a != std::string::npos) {
    int depth = 0;
    bool in_string = false;
    for (size_t i = a; i < said.size() && b == std::string::npos; ++i) {
      const char c = said[i];
      if (in_string) {
        if (c == '\\') ++i;
        else if (c == '"') in_string = false;
      } else if (c == '"') {
        in_string = true;
      } else if (c == '{') {
        ++depth;
      } else if (c == '}' && --depth == 0) {
        b = i;
      }
    }
  }
  if (a == std::string::npos || b == std::string::npos) a = said.find('{'), b = said.rfind('}');
  if (a == std::string::npos || b == std::string::npos || b <= a) return std::string();
  return said.substr(a, b - a + 1);
}

bool kit_controls(const std::string& bin, rekit::Controls* out, std::string* file, int seconds, std::string* why) {
  std::string said, error;
  auto no = [&](const std::string& w) {
    if (why) *why = w;
    return false;
  };
  if (bin.empty()) return no("no program");
  Ran ran = Ran::kEnded;
  const int code = run_program({bin, "--controls"}, seconds, &said, &ran, true);
  const std::string object = kit_object(said);
  if (ran == Ran::kNotStarted) return no(std::string("it did not start (") + SDL_GetError() + ")");
  if (ran == Ran::kTimedOut) return no("no answer in " + std::to_string(seconds) + " s: stopped");
  if (object.empty()) return no(code ? "it exited " + std::to_string(code) : "no answer");
  if (!rekit::parse_controls(object, out, file, &error)) return no(error);
  return true;
}

bool kit_status(const std::string& bin, rekit::Status* out, const std::vector<std::string>& more, int seconds, std::string* why) {
  std::string said, error;
  std::vector<std::string> args = {bin, "--status"};
  args.insert(args.end(), more.begin(), more.end());
  auto no = [&](const std::string& w) {
    if (why) *why = w;
    return false;
  };
  auto first_line = [&] {  // what it printed, for the log
    std::string l = said.substr(0, said.find_first_of("\r\n"));
    if (l.size() > 160) l = l.substr(0, 160) + "...";
    return l.empty() ? std::string("nothing printed") : l;
  };
  if (bin.empty()) return no("no program");
  Ran ran = Ran::kEnded;
  const int code = run_program(args, seconds, &said, &ran, true);
  if (ran == Ran::kNotStarted) return no(std::string("it did not start (") + SDL_GetError() + ")");
  if (ran == Ran::kTimedOut) return no("no answer in " + std::to_string(seconds) + " s: stopped");
  if (code != 0) return no("it exited " + std::to_string(code) + ": " + first_line());
  const std::string object = kit_object(said);
  if (object.empty()) return no("no status in its answer: " + first_line());
  if (!rekit::parse_status(object, out, &error)) return no("its status could not be read (" + error + ")");
  return true;
}

namespace {
// A kit game's served command (--setup, --update): `bin <args>` with its stdin and stdout ours, each stdout line to
// `line` as it comes, `going` asked between reads (false: "cancel" on its stdin, then 30 s to stop before it is ended).
// `seconds` 0: as long as it takes. False: it did not start.
struct Followed {
  bool stopping = false, timed_out = false;
  int code = 0;
};
bool follow(const std::string& bin, const std::vector<std::string>& args, int seconds, const std::function<void(const std::string&)>& line_fn,
            const std::function<bool()>& going, Followed* f) {
  std::vector<const char*> argv{bin.c_str()};
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  SDL_Process* p = nullptr;
  if (!bin.empty()) {  // SDL_CreateProcess(argv, true): stdin and stdout ours; with its environment
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    const ChildEnv own(props, bin);
    p = create_process(props);
    SDL_DestroyProperties(props);
  }
  if (!p) return false;
  SDL_IOStream* io = SDL_GetProcessOutput(p);
  std::string line;
  Uint64 until = seconds ? SDL_GetTicks() + static_cast<Uint64>(seconds) * 1000 : 0;
  for (;;) {
    const bool ended = SDL_WaitProcess(p, false, &f->code);  // before the read: what it wrote last is still read
    size_t got = 0;
    char buf[4096];
    while (io && (got = SDL_ReadIO(io, buf, sizeof buf)) > 0)
      for (size_t i = 0; i < got; ++i) {
        if (buf[i] != '\n') {
          if (line.size() < (1u << 16)) line += buf[i];
          continue;
        }
        line_fn(line);
        line.clear();
      }
    if (ended) break;
    if (!going() && !f->stopping) {
      f->stopping = true, until = SDL_GetTicks() + 30000;  // it stops at its next step and leaves nothing half done
      if (SDL_IOStream* in = SDL_GetProcessInput(p)) SDL_WriteIO(in, "cancel\n", 7), SDL_FlushIO(in);
    }
    if (until && SDL_GetTicks() >= until) {
      f->timed_out = true;
      SDL_KillProcess(p, true), SDL_WaitProcess(p, true, &f->code);
      break;
    }
    SDL_Delay(20);
  }
  SDL_DestroyProcess(p);
  return true;
}
}  // namespace

bool kit_setup(const std::string& bin, const std::vector<std::string>& args, int seconds,
               const std::function<bool(const rekit::SetupMessage&)>& progress, rekit::SetupMessage* out,
               const std::function<void(const rekit::SetupMessage&)>& each) {
  *out = {};
  std::vector<std::string> all{"--setup"};
  all.insert(all.end(), args.begin(), args.end());
  bool answered = false;
  rekit::SetupMessage step;
  Followed f;
  const bool started = follow(bin, all, seconds, [&](const std::string& line) {
    rekit::SetupMessage m;
    if (rekit::parse_setup_message(line, &m)) {  // a log line among them is passed over
      if (m.done) *out = m, answered = true;
      else step = m;
      if (!m.done && each) each(m);
    }
  }, [&] { return progress(step); }, &f);
  if (!started) return out->summary = std::string("It did not start: ") + SDL_GetError() + ".", false;
  if (answered) return true;
  out->cancelled = f.stopping;
  if (!f.stopping && !f.timed_out) std::printf("mw3: launcher: games: %s ended without an answer, exit %d (0x%08x)\n", bin.c_str(), f.code, static_cast<unsigned>(f.code));
  out->summary = f.stopping ? "Stopped." : f.timed_out ? "Its setup did not answer." : "Its setup " + exit_words(f.code) + "; see " + sdlfe::family::get().program + ".log.";
  return false;
}

std::vector<std::string> UpdateFile::args() const {
  if (path.empty()) return {};
  std::vector<std::string> a{"--from", path};
  if (github) a.push_back("--from-github");
  return a;
}

UpdateFile::~UpdateFile() {
  if (path.empty()) return;
  std::error_code ec;
  const fs::path dir = fs::path(path).parent_path();
  fs::remove(path, ec);
  if (fs::is_empty(dir, ec)) fs::remove(dir, ec);
}

std::unique_ptr<UpdateFile> fetch_update_file(u::Game g, const u::Release& r, const Progress& progress) {
  auto out = std::make_unique<UpdateFile>();
  const u::Asset* file = u::game_asset(g, r, u::this_platform());
  if (!file) {
    out->words = "the release has no file for this computer";
    return out;
  }
  std::error_code ec;
  const fs::path dl_dir = fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "games");  // ours alone
  fs::create_directories(dl_dir, ec);
  const std::string path = (dl_dir / file->name).string();
  const std::string name = u::game_info(g).name, version = u::game_version(r.tag);
  const Fetched f = download_checked(r, file->name, path,
                                     [&](double x, uint64_t, bool checking) {
                                       return !progress || progress(x, checking ? std::string("Checking the download") : "Downloading " + name + " " + version);
                                     },
                                     allow_file(), "games update download");
  if (f.why == Fetched::kOk) {
    out->path = path, out->github = f.github;
  } else {
    fs::remove(path, ec);
    if (fs::is_empty(dl_dir, ec)) fs::remove(dl_dir, ec);
    out->cancelled = f.why == Fetched::kCancelled;
    out->words = fetched_words(f, file->name);
  }
  std::printf("mw3: launcher: games: %s %s: %s\n", u::game_info(g).key, r.tag.c_str(),
              out->path.empty() ? ("no download of the launcher's, the game downloads it: " + out->words).c_str() : "downloaded and checked for --update --from");
  return out;
}

Done ask_update(const std::string& bin, u::Game g, const std::string& tag, const std::vector<std::string>& more, const Progress& progress,
                int wait_seconds) {
  Done d;
  d.game = g;
  const std::string name = u::game_info(g).name;
  std::vector<std::string> args{"--update", "--to", tag};
  args.insert(args.end(), more.begin(), more.end());
  rekit::UpdateMessage step, last;
  bool answered = false;
  Followed f;
  std::printf("mw3: launcher: games: %s --update --to %s%s\n", bin.c_str(), tag.c_str(),
              std::find(more.begin(), more.end(), "--from") != more.end() ? " --from (its download)" : "");
  const bool started = follow(bin, args, 0, [&](const std::string& line) {
    rekit::UpdateMessage m;
    if (!rekit::parse_update_message(line, &m)) return;  // a log line among them is passed over
    if (m.done) last = m, answered = true;
    else step = m;
  }, [&] { return !progress || progress(step.fraction, step.words.empty() ? "Starting the update" : step.words); }, &f);
  if (!started) return std::printf("mw3: launcher: games: %s did not start: %s\n", bin.c_str(), SDL_GetError()), d.words = name + " did not start, so it was not updated.", d;
  if (!answered) {
    d.cancelled = f.stopping;
    std::printf("mw3: launcher: games: %s --update ended without an answer, exit %d (0x%08x)\n", bin.c_str(), f.code, static_cast<unsigned>(f.code));
    return d.words = f.stopping ? "Canceled." : "The update did not finish; see " + sdlfe::family::get().program + ".log.", d;
  }
  if (last.cancelled) return d.cancelled = true, d.words = "Canceled.", d;
  if (!last.ok) return d.words = last.why.empty() ? "The update did not finish." : last.why, d;
  const std::string want = u::game_version(tag);
  if (last.pending.empty()) {
    std::printf("mw3: launcher: games: %s updated itself to %s\n", name.c_str(), last.version.c_str());
    return d.ok = true, d.program = bin, d.words = name + " is updated to " + want + ".", d;
  }
  // Handed over (Windows: its Setup or the kit's helper finishes once it has ended). The helper's script removes
  // itself last, finished or not: waited for, never the program it is replacing started (a running copy fails the
  // folder swap). Gone, or never there: finished at once. A game whose line names no helper is asked --status.
  std::printf("mw3: launcher: games: %s handed its update to its %s; waiting%s%s\n", name.c_str(), last.pending.c_str(),
              last.helper.empty() ? " (asking its status)" : " for ", last.helper.c_str());
  std::error_code ec;
  const fs::path helper = fs::u8path(last.helper);  // UTF-8, as the line carries it
  const Uint64 until = SDL_GetTicks() + static_cast<Uint64>(wait_seconds) * 1000;
  rekit::Status s;
  bool said = false;
  for (Uint64 next = 0;;) {
    if (progress && !progress(1, "Finishing the update")) {  // it goes on by itself: only the wait stops
      std::printf("mw3: launcher: games: %s: stopped waiting for its update\n", name.c_str());
      return d.cancelled = true, d.words = "The update goes on by itself; look again in a moment.", d;
    }
    if (SDL_GetTicks() >= next) {
      next = SDL_GetTicks() + 2000;
      if (!last.helper.empty()) {
        if (!fs::exists(helper, ec)) {
          said = kit_status(bin, &s, more, 10);
          break;
        }
      } else if (kit_status(bin, &s, more, 10) && (u::compare_game(s.version, want) == 0 || !s.update_failed.empty())) {
        said = true;
        break;
      }
    }
    if (SDL_GetTicks() >= until) {
      std::printf("mw3: launcher: games: %s: its update did not finish in %d s (%s)\n", name.c_str(), wait_seconds,
                  last.helper.empty() ? "its status never showed it" : ("its helper " + last.helper + " still there").c_str());
      return d.words = "The update did not finish.", d;
    }
    SDL_Delay(100);
  }
  if (said && u::compare_game(s.version, want) == 0) {
    std::printf("mw3: launcher: games: %s is %s now (%s)\n", name.c_str(), s.version.c_str(), last.pending.c_str());
    return d.ok = true, d.program = bin, d.words = name + " is updated to " + want + ".", d;
  }
  std::printf("mw3: launcher: games: %s's update did not finish: %s\n", name.c_str(),
              !said ? "no status after it" : !s.update_failed.empty() ? s.update_failed.c_str() : ("still " + s.version).c_str());
  return d.words = said && !s.update_failed.empty() ? s.update_failed : "The update did not finish.", d;
}

Done ask_uninstall(const std::string& bin, u::Game g, const std::vector<std::string>& more, const Progress& progress, int wait_seconds) {
  Done d;
  d.game = g;
  const std::string name = u::game_info(g).name;
  std::vector<std::string> args{"--uninstall"};
  args.insert(args.end(), more.begin(), more.end());
  rekit::UpdateMessage step, last;
  bool answered = false;
  Followed f;
  std::printf("mw3: launcher: games: %s --uninstall\n", bin.c_str());
  const bool started = follow(bin, args, 0, [&](const std::string& line) {
    rekit::UpdateMessage m;
    if (!rekit::parse_update_message(line, &m)) return;
    if (m.done) last = m, answered = true;
    else step = m;
  }, [&] { return !progress || progress(0.2, step.words.empty() ? "Removing the game" : step.words); }, &f);
  if (!started) return d.words = name + " did not start, so it was not removed.", d;
  if (!answered) {
    d.cancelled = f.stopping;
    std::printf("mw3: launcher: games: %s --uninstall ended without an answer, exit %d (0x%08x)\n", bin.c_str(), f.code, static_cast<unsigned>(f.code));
    return d.words = f.stopping ? "Canceled." : "The game was not removed; see " + sdlfe::family::get().program + ".log.", d;
  }
  if (last.cancelled) return d.cancelled = true, d.words = "Canceled.", d;
  if (!last.ok) return d.words = last.why.empty() ? "The game was not removed." : last.why, d;
  std::error_code ec;
  if (!last.pending.empty()) {  // Windows: its helper removes it once the game has ended; the script goes last
    std::printf("mw3: launcher: games: %s handed its removal to its %s; waiting for %s\n", name.c_str(), last.pending.c_str(), last.helper.c_str());
    const fs::path helper = fs::u8path(last.helper);
    const Uint64 until = SDL_GetTicks() + static_cast<Uint64>(wait_seconds) * 1000;
    while (!last.helper.empty() && fs::exists(helper, ec)) {
      if (progress && !progress(1, "Finishing the removal")) return d.cancelled = true, d.words = "The removal goes on by itself; look again in a moment.", d;
      if (SDL_GetTicks() >= until) return d.words = "The game was not removed.", d;
      SDL_Delay(100);
    }
  }
  if (fs::exists(fs::u8path(bin), ec)) {
    std::printf("mw3: launcher: games: %s is still there after its --uninstall\n", bin.c_str());
    return d.words = "The game was not removed.", d;
  }
  std::printf("mw3: launcher: games: %s removed itself\n", name.c_str());
  return d.ok = true, d.words = name + " was uninstalled.", d;
}

std::string originals_dir() {
  std::error_code ec;
  return (fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "originals")).string();
}

rekit::SlowRule slow_rule() {
  namespace st = settings;
  // MW3_SWITCH_DIVIDE (checks, with MW3_DOWNLOAD_LOCAL_HTTP only): the times divided by it, so a check waits seconds,
  // as the kit's REKIT_SWITCH_DIVIDE.
  int64_t divide = 1;
  if (const char* v = sdlfe::family::sdl_env("SWITCH_DIVIDE"); v && *v && sdlfe::family::sdl_env("DOWNLOAD_LOCAL_HTTP")) divide = std::max<int64_t>(1, std::atoll(v));
  rekit::SlowRule r;
  r.after_ms = int64_t{st::whole(st::kSwitchAfterSeconds)} * 1000 / divide;
  r.window_ms = int64_t{st::whole(st::kSwitchWindowSeconds)} * 1000 / divide;
  r.min_bytes_per_second = st::whole(st::kSwitchBytesPerSecond);
  r.max_ms = int64_t{st::whole(st::kSwitchMaxSeconds)} * 1000 / divide;
  return r;
}

namespace {
std::string host_of(const std::string& url) {
  const size_t at = url.find("://");
  const size_t from = at == std::string::npos ? 0 : at + 3, to = url.find('/', from);
  return url.substr(from, to == std::string::npos ? std::string::npos : to - from);
}
}  // namespace

std::string fetch_sources(const std::vector<u::CatalogGame::Original>& sources, const std::string& dir, const rekit::SlowRule& rule,
                          const std::function<bool(double, uint64_t, const char*)>& step, std::string* got, bool* cancelled,
                          std::string* left) {
  std::error_code ec;
  std::string why;  // each source's reason, in order
  got->clear(), *cancelled = false;
  for (size_t n = 0; n < sources.size(); ++n) {
    const u::CatalogGame::Original& s = sources[n];
    const fs::path file = fs::path(dir) / s.name;
    std::string error;
    bool stopped = false, switched = false;
    rekit::SlowWatch watch(rule, s.size, n + 1 == sources.size());
    const Uint64 started = SDL_GetTicks();
    const bool fetched = curl_download(s.url, file.string(), s.size,
                                       [&](double x, uint64_t bytes, bool) {
                                         if (!step(x, bytes, "Getting the original game files")) return false;
                                         if (watch.sample(static_cast<int64_t>(SDL_GetTicks() - started), bytes)) return switched = true, false;
                                         return true;
                                       },
                                       &error, &stopped, allow_file());
    step(0, 0, nullptr);  // this source ended (its meter's speed and bytes start again)
    if (switched) {  // left for the next one: not the player's cancel
      const u::CatalogGame::Original& next = sources[n + 1];
      const std::string said = s.name + " from " + host_of(s.url) + ": " + watch.why() + ": trying " + next.name + " from " + host_of(next.url);
      std::printf("mw3: launcher: original: %s\n", said.c_str());
      *left += (left->empty() ? "" : "; ") + said;
      fs::remove(file, ec), fs::remove(file.string() + ".part", ec);
      continue;
    }
    if (stopped) {
      fs::remove(file, ec), fs::remove(file.string() + ".part", ec);
      return *cancelled = true, "canceled";
    }
    std::string bad;
    if (!fetched) bad = error.empty() ? "it could not be downloaded" : error;
    else if (fs::file_size(file, ec) != s.size) bad = "it is " + std::to_string(fs::file_size(file, ec)) + " bytes, not " + std::to_string(s.size);
    else if (!step(1, 0, "Checking the original game files")) {
      fs::remove(file, ec);
      return *cancelled = true, "canceled";
    } else if (rekit::sha256_path_hex(file) != s.sha256) bad = "it does not match its SHA-256";
    if (bad.empty()) return *got = file.string(), std::string();
    std::printf("mw3: launcher: original: %s: %s\n", s.url.c_str(), bad.c_str());
    why += (why.empty() ? "" : "; ") + bad;
    fs::remove(file, ec), fs::remove(file.string() + ".part", ec);
  }
  return why.empty() ? std::string("no source listed") : why;
}

Done get_original(const std::string& bin, const std::vector<u::CatalogGame::Original>& sources, const std::vector<std::string>& more,
                  const std::string& folder, const Progress& progress, const Meter* meter, int search_seconds, bool ask_shared) {
  Done d;
  std::error_code ec;
  // First another family game's install of the same original files, copied by the game itself and checked file by
  // file (re-setup-kit's --setup --shared, 2026-11-28; docs/launcher.md, Original files shared): nothing downloaded.
  // Not ok ("no other game holds these original files", a copy that failed): the download as before. Asked only of a
  // game whose status says it serves --shared: an older one would start instead of answering.
  if (ask_shared) {
    if (progress && !progress(0, "Looking for these game files in your other games")) return d.cancelled = true, d.words = "canceled", d;
    std::vector<std::string> args{"--shared"};
    if (!folder.empty()) args.push_back("--folder"), args.push_back(folder);
    rekit::SetupMessage shared;
    const bool said = kit_setup(bin, args, 0, [&](const rekit::SetupMessage& m) { return !progress || progress(0, m.stage); }, &shared);
    if (said && shared.ok) {
      std::printf("mw3: launcher: original: copied from another game's install at %s, nothing downloaded\n", shared.where.c_str());
      return d.ok = true, d.words = shared.summary.empty() ? "Copied from your other game's files." : shared.summary, d.where = shared.where, d;
    }
    if (shared.cancelled) return d.cancelled = true, d.words = "canceled", d;
    std::printf("mw3: launcher: original: not shared: %s\n", shared.summary.empty() ? "no answer" : shared.summary.c_str());
  }
  // Then the player's own copy, as the game's own search finds it (an installed original, a disc in a drive, an image
  // it knows): a copy of theirs always wins over a download (2026-11-28; 2.0.0's "each game uses your own copy if it
  // finds one"). In place (the copy in use already) or installed from where it is, as the files screen's FIND does.
  {
    if (progress && !progress(0, "Looking for your copy of the game")) return d.cancelled = true, d.words = "canceled", d;
    const auto stage = [&](const rekit::SetupMessage& m) { return !progress || progress(0, m.stage.empty() ? "Looking for your copy of the game" : m.stage); };
    rekit::SetupMessage found;
    const bool said = kit_setup(bin, {"--search"}, search_seconds, stage, &found);
    if (found.cancelled) return d.cancelled = true, d.words = "canceled", d;
    if (said && !found.path.empty()) {
      std::vector<std::string> args{"--look", found.path};
      args.insert(args.end(), more.begin(), more.end());
      rekit::SetupMessage look, done;
      if (kit_setup(bin, args, 0, stage, &look) && look.ok) {
        if (look.in_place) {
          std::printf("mw3: launcher: original: your own copy at %s, in use: nothing downloaded\n", look.where.c_str());
          return d.ok = true, d.words = look.words, d.where = look.where, d;
        }
        args = {"--install", found.path};
        if (!folder.empty()) args.push_back("--folder"), args.push_back(folder);
        const auto step = [&](const rekit::SetupMessage& m) { return !progress || progress(m.fraction, m.stage); };
        if (kit_setup(bin, args, 0, step, &done) && done.ok) {
          std::printf("mw3: launcher: original: your own copy at %s set up: nothing downloaded\n", found.path.c_str());
          return d.ok = true, d.words = done.summary, d.where = done.where, d;
        }
        if (done.cancelled) return d.cancelled = true, d.words = "canceled", d;
        std::printf("mw3: launcher: original: your copy at %s could not be set up (%s): downloaded instead\n", found.path.c_str(), done.summary.c_str());
      } else {
        if (look.cancelled) return d.cancelled = true, d.words = "canceled", d;
        std::printf("mw3: launcher: original: the copy found at %s was not taken (%s)\n", found.path.c_str(), look.summary.c_str());
      }
    } else {
      std::printf("mw3: launcher: original: no copy of yours found%s\n", said ? "" : (" (" + found.summary + ")").c_str());
    }
  }
  const fs::path dir = originals_dir();
  if (fs::exists(dir, ec) && !fs::exists(dir / kOriginalMark, ec) && !fs::is_empty(dir, ec))
    return d.words = dir.string() + " is not the launcher's folder, so nothing was downloaded", d;
  fs::create_directories(dir, ec);
  if (!write_text(dir / kOriginalMark, "the launcher's downloads of original game files, removed after each\n"))
    return d.words = "could not write in " + dir.string(), d;
  std::string got_name, left_on_way;
  bool cancelled = false;
  const std::string why = fetch_sources(sources, dir.string(), slow_rule(),
                                        [&](double x, uint64_t bytes, const char* words) {
                                          if (!words) {  // a source ended
                                            if (meter && meter->ended) meter->ended();
                                            return true;
                                          }
                                          if (meter && meter->bytes && bytes) meter->bytes(bytes);
                                          return !progress || progress(x * kOriginalSetupFrom, words);
                                        },
                                        &got_name, &cancelled, &left_on_way);
  if (cancelled) return d.cancelled = true, d.words = "canceled", d;
  if (!left_on_way.empty()) std::printf("mw3: launcher: original: left on the way: %s\n", left_on_way.c_str());
  const fs::path got = got_name;
  const auto tidy = [&]() {  // ours alone: the file, then the folder once only the mark is left
    if (!got.empty()) fs::remove(got, ec);
    std::size_t left = 0;
    for (const auto& e : fs::directory_iterator(dir, ec)) left += e.path().filename() != kOriginalMark;
    if (left == 0) fs::remove(dir / kOriginalMark, ec), fs::remove(dir, ec);
  };
  if (got.empty()) return tidy(), d.words = failure_words(why), d;  // the details: logged above
  const auto step = [&](double from, double span) {
    return [&progress, from, span](const rekit::SetupMessage& m) { return !progress || progress(from + span * m.fraction, m.stage); };
  };
  rekit::SetupMessage look, done;
  if (meter && meter->setup) meter->setup();
  std::vector<std::string> args{"--look", got.string()};
  args.insert(args.end(), more.begin(), more.end());
  if (!kit_setup(bin, args, 0, step(kOriginalSetupFrom, 0.1), &look) || !look.ok) {
    d.cancelled = look.cancelled;
    tidy();
    return d.words = "its setup did not take the file" + (look.summary.empty() ? std::string() : ": " + look.summary), d;
  }
  if (look.in_place) return tidy(), d.ok = true, d.words = look.words, d.where = look.where, d;  // the copy in use already: nothing to install
  args = {"--install", got.string()};  // the pick itself, as PICK A FILE gives it
  if (!folder.empty()) args.push_back("--folder"), args.push_back(folder);
  args.insert(args.end(), more.begin(), more.end());
  const bool said = kit_setup(bin, args, 0, step(0.7, 0.3), &done);
  tidy();
  d.cancelled = done.cancelled;
  if (!said || !done.ok) return d.words = "its setup did not install the file" + (done.summary.empty() ? std::string() : ": " + done.summary), d;
  d.ok = true, d.words = done.summary, d.where = done.where;
  const u::CatalogGame::Original* src = &sources.front();  // the source it came from (BT-112: its GAME FILES row says it)
  for (const u::CatalogGame::Original& o : sources)
    if (fs::path(o.url).filename() == got.filename()) src = &o;
  d.from = src->note;
  if (d.from.empty()) {
    const size_t at = src->url.find("://");
    d.from = at == std::string::npos ? src->url : src->url.substr(at + 3, src->url.find('/', at + 3) - at - 3);
  }
  return d;
}

bool in_own_mount(const std::string& bin) {
  const char* appdir = std::getenv("APPDIR");
  if (!std::getenv("APPIMAGE")) return false;
  if (!appdir || !*appdir) return true;  // an AppImage that does not say where it is mounted: as before, watched
  const std::string base = appdir;
  return bin.rfind(base, 0) == 0;
}


// ---- Copies installed without the launcher (2026-11-24) ----

// A game's id in its --status (re-setup-kit's contract), where known: a stand-in for a stamp an AppImage hides; the
// launcher's --with names the needed games by it (b5).
// The older path's games' ids (MechWarrior 3's and Pirate's Moon's; BT-130).
bool older_kit_id(const std::string& id) {
  return id == kit_id(u::game_at(sdlfe::kMw3At)) || id == kit_id(u::game_at(sdlfe::kPmAt));
}

const char* kit_id(u::Game g) {
  const auto& known = sdlfe::family::known_games();
  const size_t i = static_cast<size_t>(g);
  return i < known.size() ? known[i].kit_id.c_str() : "";
}

// Any game's (family_games.h, by the catalog's key), not only the known ones' (BT-176).
const char* setup_id(u::Game g) {
  for (const sdlfe::family::GamePlace& p : sdlfe::family::game_places())
    if (p.key == u::game_info(g).key && !p.setups.empty()) return p.setups.back().c_str();
  return "";
}

namespace {

std::string program_file(u::Game g) {
#if defined(_WIN32)
  return std::string(u::game_info(g).program) + ".exe";
#else
  return u::game_info(g).program;
#endif
}

bool released(u::Game g, const std::string& v) {
  const std::string pre = u::game_info(g).prefix;
  return v.rfind(pre, 0) == 0 && v.size() > pre.size() && std::isdigit(static_cast<unsigned char>(v[pre.size()]));
}

std::string record_value(const std::string& text, const std::string& key) {
  for (size_t at = 0; at < text.size();) {
    const size_t end = std::min(text.find('\n', at), text.size());
    const std::string line = text.substr(at, end - at);
    if (line.rfind(key + "=", 0) == 0) return line.substr(key.size() + 1);
    at = end + 1;
  }
  return {};
}

}  // namespace

// The kit's since 2026-11-25 (rekit/program_record.h): the same file and lines.
static_assert(std::string_view(u::kInstalledName) == rekit::kInstalledMark);
std::string self_path() { return rekit::self_path(); }
bool launchers_own(const std::string& prog) { return rekit::launchers_own(prog); }
void record_self(const std::string& user_folder, u::Game g, const std::string& version) {
  if (!user_folder.empty() && u::game_tag(g, version)) rekit::record_program(user_folder, u::game_info(g).key, version);
}

std::string identify(const std::string& prog, u::Game g, bool may_run) {
  std::error_code ec;
  if (prog.empty() || !fs::is_regular_file(prog, ec)) return {};
  const std::string v = program_version(prog);
  if (!v.empty()) return released(g, v) ? v : std::string();
  if (!may_run) return {};
  rekit::Status s;
  if (!kit_status(prog, &s)) return {};
  const std::string id = kit_id(g);
  const bool ours = !id.empty() ? s.game == id : !older_kit_id(s.game);
  return ours ? (s.version.empty() ? std::string("unknown") : s.version) : std::string();
}

std::string program_of_pick(const std::string& pick, u::Game g) {
  std::error_code ec;
  if (pick.empty()) return {};
  const fs::path p(pick);
  const std::string file = program_file(g);
  if (fs::is_directory(p, ec)) {
    if (lower(p.extension().string()) == ".app") {
      const fs::path in = p / "Contents" / "MacOS" / file;
      return fs::is_regular_file(in, ec) ? in.string() : std::string();
    }
    std::string in = program_in(pick, g);
    if (in.empty()) in = program_in((p / u::game_info(g).key).string(), g);  // a launcher-style games folder
    return in;
  }
  if (!fs::is_regular_file(p, ec)) return {};
  const std::string name = lower(p.filename().string());
  if (name == lower(file) || ends_with(name, ".appimage")) return pick;
  return program_in(p.parent_path().string(), g);  // another file in its folder
}

std::vector<Found> found_elsewhere(u::Game g, const std::string& user_folder, bool system) {
  std::vector<Found> out;
  auto take = [&](const std::string& prog, const char* how, bool may_run) {
    for (const Found& f : out)
      if (f.program == prog) return;
    if (launchers_own(prog)) return;
    const std::string v = identify(prog, g, may_run);
    // Released builds only: a development one (v1.3.1-29-g...) is linked by hand or not at all.
    if (u::game_tag(g, v) || u::game_tag(g, u::game_info(g).prefix + v)) out.push_back({prog, v, how});
  };
  if (!user_folder.empty()) {  // the program's own record
    const std::string text = read_text(fs::path(user_folder) / kProgramRecord);
    const std::string prog = record_value(text, "program");
    if (record_value(text, "game") == u::game_info(g).key && !prog.empty())
      take(prog, "its record", ends_with(lower(prog), ".appimage"));
  }
  // The family folder's copy (2026-11-28, re-setup-kit's family root): <root>/<Game>, marked as g's, its program
  // directly in it (a Setup's, the dmg's folder, a copy unpacked there); the recorded root, then the defaults.
  if (system) {
    std::vector<std::string> roots;
    if (const rekit::Portable& p = rekit::portable(); p.on) roots.push_back(fs::path(p.data).parent_path().string());  // its own folder
    if (rekit::FamilyRoot r; rekit::read_family_root(&r)) roots.push_back(r.root);
#if defined(__APPLE__)
    // Read as they are (2026-11-30): default_family_root makes a probe file in /Applications/BattleTech, and a search
    // only reads.
    roots.push_back((fs::path(rekit::applications_folder()) / rekit::kFamilyOrg).string());
    if (const char* home = std::getenv("HOME"); home && *home) roots.push_back((fs::path(home) / "Applications" / rekit::kFamilyOrg).string());
#else
    for (const bool all : {false, true}) roots.push_back(rekit::default_family_root(all));
#endif
    for (const std::string& root : roots)
      for (const std::string& dir : folders_with(root, rekit::kGameFolderMark, g))
        if (const std::string prog = program_in(dir, g); !prog.empty()) take(prog, "the family folder", !*kit_id(g));
  }
#if defined(_WIN32)
  if (system && *setup_id(g) && !rekit::portable().on) {  // a portable launcher reads no registry (rekit/portable.h)
    const std::string key = std::string("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\") + setup_id(g);
    for (HKEY hive : {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER})
      for (DWORD view : {static_cast<DWORD>(KEY_WOW64_64KEY), static_cast<DWORD>(KEY_WOW64_32KEY)}) {
        char buf[2048];
        DWORD size = sizeof buf;
        if (RegGetValueA(hive, key.c_str(), "InstallLocation", RRF_RT_REG_SZ | view, nullptr, buf, &size) == ERROR_SUCCESS)
          take(program_in(buf, g), "its Setup", false);
      }
  }
#elif defined(__APPLE__)
  std::vector<fs::path> apps;
  if (system) apps.push_back(rekit::applications_folder());  // a test build's stand-in (rekit/test_build.h)
  if (const char* home = std::getenv("HOME"); system && home && *home) apps.push_back(fs::path(home) / "Applications");
  std::error_code ec;
  for (const fs::path& dir : apps)
    for (const auto& e : fs::directory_iterator(dir, ec))
      if (e.path().extension() == ".app") {
        const fs::path prog = e.path() / "Contents" / "MacOS" / program_file(g);
        if (fs::is_regular_file(prog, ec)) take(prog.string(), "Applications", !*kit_id(g));
      }
#else
  (void)system;
#endif
  std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return u::compare_game(a.version, b.version) > 0; });
  return out;
}

void drop_folder_if_bare(const std::string& folder) {
  std::error_code ec;
  const fs::path L(folder);
  if (folder.empty() || !fs::is_regular_file(L / rekit::kGameFolderMark, ec)) return;
  for (const auto& e : fs::directory_iterator(L, ec))
    if (const fs::path n = e.path().filename(); n != fs::path(rekit::kGameFolderMark) && n != fs::path(kRootMark) && n != fs::path(".DS_Store")) return;
  if (ec) return;
  for (const char* m : {rekit::kGameFolderMark, kRootMark, ".DS_Store"}) fs::remove(L / m, ec);
  fs::remove(L, ec);
}

bool uninstall(const std::string& root, u::Game g, std::string* error) {
  std::error_code ec;
  if (!root.empty() && is_ours(root, g)) {  // the game's folder L (2026-11-28): the copy's own entries, nothing that stays
    if (!remove_copy(root, g, error)) return false;
    drop_folder_if_bare(root);
    return true;
  }
  // An older launcher's <games>/<key>: the same, the folder gone with it when nothing of the player's is in it.
  const fs::path dir = fs::path(root) / u::game_info(g).key;
  if (root.empty() || !is_ours(dir, g)) return *error = say(dir) + " is not a game the launcher installed", false;
  if (!remove_copy(dir, g, error)) return false;
  for (const char* n : {"install", "music", "video"})
    if (fs::is_directory(fs::symlink_status(dir / n, ec)) && fs::is_empty(dir / n, ec)) fs::remove(dir / n, ec);
  bool bare = true;
  for (const auto& e : fs::directory_iterator(dir, ec)) bare = bare && e.path().filename() == fs::path(".DS_Store");
  if (bare && !ec) fs::remove(dir / ".DS_Store", ec), fs::remove(dir, ec);
  return true;
}

// ---- A linked copy uninstalled (2026-11-24) ----

namespace {

#if defined(__APPLE__)
// The system's trash, as dragging it there (NSFileManager trashItemAtURL:).
bool to_trash(const std::string& path, std::string* error) {
  auto cls = [](const char* n) { return reinterpret_cast<id>(objc_getClass(n)); };
  auto sel = [](const char* n) { return sel_registerName(n); };
  auto msg = reinterpret_cast<id (*)(id, SEL)>(objc_msgSend);
  auto msg_s = reinterpret_cast<id (*)(id, SEL, const char*)>(objc_msgSend);
  auto msg_o = reinterpret_cast<id (*)(id, SEL, id)>(objc_msgSend);
  auto trash = reinterpret_cast<BOOL (*)(id, SEL, id, id*, id*)>(objc_msgSend);
  auto utf8 = reinterpret_cast<const char* (*)(id, SEL)>(objc_msgSend);
  id pool = msg(msg(cls("NSAutoreleasePool"), sel("alloc")), sel("init"));
  id url = msg_o(cls("NSURL"), sel("fileURLWithPath:"), msg_s(cls("NSString"), sel("stringWithUTF8String:"), path.c_str()));
  id err = nullptr;
  const bool ok = trash(msg(cls("NSFileManager"), sel("defaultManager")), sel("trashItemAtURL:resultingItemURL:error:"), url, nullptr, &err);
  if (!ok) {
    const char* w = err ? utf8(msg(err, sel("localizedDescription")), sel("UTF8String")) : nullptr;
    *error = w ? w : "the system would not move it to the trash";
  }
  msg(pool, sel("drain"));
  return ok;
}
#elif !defined(_WIN32)
// The desktop's trash (the freedesktop trash spec's home trash), on the same disk; else gio's, which knows the others.
bool to_trash(const std::string& path, std::string* error) {
  std::error_code ec;
  const char *data = std::getenv("XDG_DATA_HOME"), *home = std::getenv("HOME");
  if (data && *data ? false : !home || !*home) return *error = "there is no home folder", false;
  const fs::path trash = (data && *data ? fs::path(data) : fs::path(home) / ".local/share") / "Trash";
  fs::create_directories(trash / "files", ec), fs::create_directories(trash / "info", ec);
  const std::string base = fs::path(path).filename().string();
  std::string name = base;
  for (int n = 2; fs::exists(trash / "files" / name, ec) || fs::exists(trash / "info" / (name + ".trashinfo"), ec); ++n) name = base + "." + std::to_string(n);
  std::string enc;
  for (const unsigned char c : path) {
    char b[4];
    if (std::isalnum(c) || std::strchr("/-_.~", c)) enc += static_cast<char>(c);
    else std::snprintf(b, sizeof b, "%%%02X", c), enc += b;
  }
  const std::time_t now = std::time(nullptr);
  char when[32] = "";
  std::strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", std::localtime(&now));
  if (write_text(trash / "info" / (name + ".trashinfo"), "[Trash Info]\nPath=" + enc + "\nDeletionDate=" + when + "\n")) {
    fs::rename(path, trash / "files" / name, ec);
    if (!ec) return true;
    std::error_code ig;
    fs::remove(trash / "info" / (name + ".trashinfo"), ig);
  }
  const char* args[] = {"gio", "trash", path.c_str(), nullptr};
  int code = -1;
  const SDL_PropertiesID props = SDL_CreateProperties();  // SDL_CreateProcess(args, false)
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(args));
  if (SDL_Process* p = create_process(props)) SDL_WaitProcess(p, true, &code), SDL_DestroyProcess(p);
  SDL_DestroyProperties(props);
  return code == 0 || (*error = "it could not be moved to the trash", false);
}
#endif

}  // namespace

Removal removal_of(const std::string& prog, u::Game g) {
  Removal r;
  std::error_code ec;
  if (prog.empty() || launchers_own(prog) || !fs::is_regular_file(prog, ec)) return r;
  const fs::path p = fs::weakly_canonical(prog, ec), dir = p.parent_path();
  fs::path whole;  // what would go
  if (ends_with(lower(p.string()), ".appimage")) {
    whole = p, r.how = Removal::kTrash;
  } else if (dir.filename() == "MacOS" && dir.parent_path().filename() == "Contents" && lower(dir.parent_path().parent_path().extension().string()) == ".app") {
    whole = dir.parent_path().parent_path(), r.how = Removal::kTrash;
  } else {
    fs::path un;
    for (const auto& e : fs::directory_iterator(dir, ec)) {  // Inno Setup's: unins000.exe beside its unins000.dat
      const std::string n = lower(e.path().filename().string());
      fs::path dat = e.path();
      if (n.rfind("unins", 0) == 0 && ends_with(n, ".exe") && fs::is_regular_file(dat.replace_extension(".dat"), ec) && e.path() > un) un = e.path();
    }
    if (un.empty()) return r.why = "It is in a folder of its own: delete that yourself", r;
    whole = dir, r.how = Removal::kSetup, r.path = un.string();
  }
  if (r.how == Removal::kTrash) r.path = whole.string();
  // A package of more than this game (an older launcher's), or this launcher's own: not from here.
  if (whole != p)
    for (int i = 0; i < u::game_count(); ++i)
      if (const u::Game o = u::game_at(i); o != g && fs::is_regular_file(dir / program_file(o), ec)) return {Removal::kNone, "", std::string("It is in one package with ") + u::game_info(o).name};
  const std::string self = self_path();
  if (!self.empty()) {
    const std::string at = fs::weakly_canonical(self, ec).string(), in = whole.string();
    if (at == in || at.rfind(in + static_cast<char>(fs::path::preferred_separator), 0) == 0) return {Removal::kNone, "", "It is in one package with this launcher"};
  }
  return r;
}

bool remove_linked(const std::string& prog, u::Game g, const Removal& r, std::string* error) {
  std::error_code ec;
  const Removal now = removal_of(prog, g);  // asked again at the removal
  if (now.how == Removal::kNone || now.how != r.how || now.path != r.path) return *error = "it is not where it was", false;
  const char* t = sdlfe::family::env("LAUNCHER_TRASH");  // checks
  if (t && now.how == Removal::kTrash) {
    fs::rename(now.path, fs::path(t) / fs::path(now.path).filename(), ec);
  } else if (now.how == Removal::kTrash) {
#if defined(_WIN32)
    return *error = "it is not a Windows program", false;
#else
    if (!to_trash(now.path, error)) return false;
#endif
  } else {
#if defined(_WIN32)
    // Asked already, so silent; Windows asks for an administrator itself where its Setup did.
    const std::wstring exe = fs::path(now.path).wstring(), cwd = fs::temp_directory_path(ec).wstring();
    SHELLEXECUTEINFOW x{};
    x.cbSize = sizeof x, x.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC, x.lpVerb = L"open", x.lpFile = exe.c_str();
    x.lpParameters = L"/SILENT /NORESTART", x.lpDirectory = cwd.c_str(), x.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&x)) return *error = GetLastError() == ERROR_CANCELLED ? "Windows was not allowed to" : "its uninstaller did not start", false;
    if (x.hProcess) WaitForSingleObject(x.hProcess, static_cast<DWORD>(sdlfe::settings::whole(sdlfe::settings::kUninstallerSeconds)) * 1000), CloseHandle(x.hProcess);
    for (int i = 0; i < 300 && fs::exists(prog, ec); ++i) SDL_Delay(100);  // Inno's works on from a copy of itself
#else
    return *error = "its uninstaller is for Windows", false;
#endif
  }
  if (fs::exists(prog, ec)) return *error = "it is still there: close the game and try again", false;
  return true;
}

}  // namespace sdlfe::games
