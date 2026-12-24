#include "rekit/sdl/update.h"
#include "rekit/files.h"

#include <cstdio>
#include <cstdlib>
#include <SDL3/SDL.h>

#include <atomic>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>

#include "rekit/backup.h"
#include "rekit/family_root.h"
#include "rekit/game_folder.h"
#include "rekit/game_location.h"
#include "rekit/hash.h"
#include "rekit/folder_update.h"
#include "rekit/manifest.h"
#include "rekit/original.h"
#include "rekit/own_file.h"
#include "rekit/player_files.h"
#include "rekit/program_record.h"
#include "rekit/sdl/setup_original.h"
#include "rekit/settings.h"
#include "rekit/sign.h"
#include "rekit/sources.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace rekit::sdl {
namespace {

std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

unsigned long own_pid() {
#if defined(_WIN32)
  return GetCurrentProcessId();
#else
  return static_cast<unsigned long>(getpid());
#endif
}

#if defined(_WIN32)
// One argument for CreateProcessW's command line, as SDL quotes it (MSVC rules): in quotes when empty or holding
// whitespace, a quote escaped, the backslashes before a quote (or the closing one) doubled.
std::wstring quoted_arg(const std::string& a) {
  const std::wstring w = fs::u8path(a).wstring();
  const bool quotes = w.empty() || w.find_first_of(L" \t\r\n\v") != std::wstring::npos;
  std::wstring out = quotes ? L"\"" : L"";
  for (size_t i = 0; i < w.size(); ++i) {
    size_t slashes = 0;
    while (i < w.size() && w[i] == L'\\') ++slashes, ++i;
    if (i == w.size()) {
      out.append(quotes ? slashes * 2 : slashes, L'\\');
      break;
    }
    if (w[i] == L'"') out.append(slashes * 2 + 1, L'\\');
    else out.append(slashes, L'\\');
    out += w[i];
  }
  if (quotes) out += L'"';
  return out;
}
#endif

// `args` started on their own, not waited for (they outlive this program); on Windows with no console window. `in`:
// its working folder ("" this program's).
// Windows (12-01, release gate W6): started with no handle of ours. SDL's start passes every inheritable handle on, and
// a portable copy's log is open in its own user-data: the swap script then held a file in the folder it had to move
// and every update of a portable copy was undone.
bool start_detached(const std::vector<std::string>& args, const std::string& in = "") {
#if defined(_WIN32)
  if (args.empty()) return false;
  std::wstring line;
  for (const std::string& a : args) line += (line.empty() ? L"" : L" ") + quoted_arg(a);
  const std::wstring folder = in.empty() ? std::wstring() : fs::u8path(in).wstring();
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  // Out of any job this program is in (BT-99): one that kills its processes when it closes (an ssh session's, a
  // store's or a terminal's) would end the helper with the game. A job that allows no breakaway: started in it.
  const DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT;
  const wchar_t* at = folder.empty() ? nullptr : folder.c_str();
  if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, flags | CREATE_BREAKAWAY_FROM_JOB, nullptr, at, &si, &pi) &&
      !CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, flags, nullptr, at, &si, &pi))
    return false;
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return true;
#else
  std::vector<const char*> argv;
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
#if defined(SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING)
  if (!in.empty()) SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, in.c_str());
#endif
  SDL_Process* p = SDL_CreateProcessWithProperties(props);
  SDL_DestroyProperties(props);
  if (!p) return false;
  SDL_DestroyProcess(p);
  return true;
#endif
}

}  // namespace

bool start_helper(const std::vector<std::string>& args, const std::string& in) { return start_detached(args, in); }

namespace {

#if defined(__APPLE__)
// `args` run and waited for: its exit code (-1 not started), its output in `out`.
int run_wait(const std::vector<std::string>& args, std::string* out) {
  std::vector<const char*> argv;
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  SDL_Process* p = SDL_CreateProcess(argv.data(), true);
  if (!p) return -1;
  size_t n = 0;
  void* data = SDL_ReadProcess(p, &n, nullptr);
  if (data && out) out->assign(static_cast<const char*>(data), n);
  SDL_free(data);
  int code = -1;
  SDL_WaitProcess(p, true, &code);
  SDL_DestroyProcess(p);
  return code;
}
#endif

#if defined(__APPLE__)
size_t files_under(const fs::path& d) {
  std::vector<fs::path> files, folders;
  keep::walk(d, &files, &folders);
  return files.size();
}
#endif

// The .app holding `program` ("" none).
fs::path app_of(const fs::path& program) {
  for (fs::path p = program; p.has_parent_path() && p != p.parent_path(); p = p.parent_path())
    if (p.extension() == ".app") return p;
  return {};
}

int64_t now_of(const UpdateSource& src) {
  return src.now_s ? src.now_s() : static_cast<int64_t>(std::time(nullptr));
}

#if defined(_WIN32)
// A path as UTF-8, as SDL's process calls and the helper script take it (path::string() is the program's code page).
std::string u8(const fs::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}
#endif

constexpr const char* kMoveWords =
    "This copy runs from a place it can't replace itself in (Downloads or its disk image). Move it to Applications, "
    "start it from there, and update again.";

}  // namespace

bool launched_by_launcher() {
  const char* v = SDL_getenv("RE_LAUNCHER");
  return v && *v;
}

std::string update_dir(const std::string& temp, const std::string& key, std::string* error) {
  std::error_code ec;
  const fs::path base = temp.empty() ? fs::path(temp_folder(error)) : fs::path(temp);
  if (base.empty()) return std::string();
  const fs::path dir = base / ("rekit-update-" + key);
  if (fs::exists(dir, ec) && !fs::exists(dir / kUpdateMark, ec) && !fs::is_empty(dir, ec))
    return *error = dir.string() + " is not the kit's folder, so nothing was written to it", std::string();
  fs::create_directories(dir, ec);
  std::ofstream(dir / kUpdateMark) << "re-setup-kit: a game's update while it downloads and installs.\n";
  if (!fs::exists(dir / kUpdateMark, ec)) return *error = dir.string() + " could not be made", std::string();
  return dir.string();
}

UpdateCheck check_update(const UpdateSource& src, std::string* counts, const std::function<bool()>& go_on) {
  UpdateCheck c;
  counts->clear();
  if (!src.usable()) return c.words = "This game has no update source.", c;
  std::string error;
  const std::string dir = update_dir(src.temp, src.recipe.key, &error);
  if (dir.empty()) return c.words = "No update could be checked for: " + error + ".", c;
  const auto go = [&](double) { return !go_on || go_on(); };
  std::string text, why;
  if (!fetch_signed_catalog(src.catalogs, src.keys, dir, src.allow_file, go, &text, &why))
    return c.words = "No update could be checked for: " + why + ".", c;
  UpdateCatalog cat;
  if (!read_update_catalog(text, src.allow_file, &cat, &why)) return c.words = "No update could be checked for: " + why + ".", c;
  *counts = cat.counts;
  std::vector<HomeAnswer> answers;
  for (const ReleaseHome& h : cat.homes) {
    if (go_on && !go_on()) break;
    HomeAnswer a{h.key, "", ""};
    const fs::path list = fs::path(dir) / ("releases-" + h.key + ".json");
    bool cancelled = false;
    if (fetch_url(releases_address(h, src.recipe.repo, kit_settings().releases_count), list.string(), 0, kit_settings().releases_seconds, src.allow_file, go, &a.error, &cancelled, true))
      a.json = read_text(list);
    std::error_code ec;
    fs::remove(list, ec);
    answers.push_back(std::move(a));
    if (cancelled) break;
  }
  UpdateRecipe recipe = src.recipe;  // the signed catalog's name for this kind of copy wins over the built-in one
  if (const std::string p = catalog_file_pattern(text, recipe.key, recipe.kind); !p.empty()) recipe.file = p;
  return judge_update(recipe, answers);
}

bool download_update(const UpdateSource& src, const UpdateCheck& check, const std::string& dir, const ProgressFn& progress,
                     std::string* file, bool* github, std::string* error, bool* cancelled) {
  *cancelled = false, file->clear(), *github = false;
  std::string reasons;
  std::error_code ec;
  for (const UpdateCheck::Source& s : check.sources) {
    const auto bar = [&](double f) {
      Progress p;
      p.stage = "Downloading the update", p.fraction = f, p.message = s.file.name;
      return !progress || progress(p);
    };
    const fs::path sums = fs::path(dir) / "SHA256SUMS", sig = fs::path(dir) / "SHA256SUMS.sig", to = fs::path(dir) / s.file.name;
    std::string bad, why;
    if (!fetch_url(s.sums.url, sums.string(), 0, kit_settings().sums_seconds, src.allow_file, bar, &why, cancelled, true)) {
      bad = "no checksums (" + why + ")";
    } else if (!fetch_url(s.sig.url, sig.string(), 0, kit_settings().sums_seconds, src.allow_file, bar, &why, cancelled, true)) {
      bad = "no checksums' signature (" + why + ")";
    } else if (rekit::signed_by(read_text(sums), read_text(sig), src.keys).empty()) {
      bad = "its checksums' signature does not check against the game's keys";
    } else if (const std::string want = sums_line(read_text(sums), s.file.name); want.empty()) {
      bad = "its checksums do not list " + s.file.name;
    } else if (!fetch_url(s.file.url, to.string(), s.file.size, 0, src.allow_file, bar, &why, cancelled)) {
      bad = why;
    } else if (s.file.size && fs::file_size(to, ec) != s.file.size) {
      bad = "it came short";
    } else if (sha256_path_hex(to) != want) {
      bad = "it does not match its checksum";
    } else {
      fs::remove(sums, ec), fs::remove(sig, ec);
      *file = to.string(), *github = github_home(s.home);
      return true;
    }
    fs::remove(sums, ec), fs::remove(sig, ec), fs::remove(to, ec);
    if (*cancelled) return *error = "The download was canceled.", false;
    reasons += (reasons.empty() ? "" : "; ") + s.home + ": " + bad;
  }
  *error = reasons.empty() ? "no signed copy of the update to download" : reasons;
  return false;
}

bool take_update_file(const UpdateSource& src, const UpdateCheck& check, const std::string& dir, const std::string& given,
                      const ProgressFn& progress, std::string* file, std::string* error, bool* cancelled) {
  *cancelled = false, file->clear();
  std::error_code ec;
  if (!fs::is_regular_file(given, ec)) return *error = "the given file is not there: " + given, false;
  std::string reasons;
  for (const UpdateCheck::Source& s : check.sources) {
    const auto bar = [&](double f) {
      Progress p;
      p.stage = "Checking the update", p.fraction = f, p.message = s.file.name;
      return !progress || progress(p);
    };
    const fs::path sums = fs::path(dir) / "SHA256SUMS", sig = fs::path(dir) / "SHA256SUMS.sig", to = fs::path(dir) / s.file.name;
    std::string why, want;
    const bool fetched = fetch_url(s.sums.url, sums.string(), 0, kit_settings().sums_seconds, src.allow_file, bar, &why, cancelled, true) &&
                         fetch_url(s.sig.url, sig.string(), 0, kit_settings().sums_seconds, src.allow_file, bar, &why, cancelled, true);
    if (fetched && !rekit::signed_by(read_text(sums), read_text(sig), src.keys).empty()) want = sums_line(read_text(sums), s.file.name);
    fs::remove(sums, ec), fs::remove(sig, ec);
    if (*cancelled) return *error = "The check was canceled.", false;
    if (want.empty()) {  // this home's list can't be had or trusted: the next one's
      reasons += (reasons.empty() ? "" : "; ") + s.home + ": " + (fetched ? "no signed checksum for " + s.file.name : why);
      continue;
    }
    if (fs::path(given).filename().string() != s.file.name) return *error = "the given file is not " + s.file.name, false;
    if (s.file.size && fs::file_size(given, ec) != s.file.size) return *error = "the given file is not the release's size", false;
    if (sha256_path_hex(given) != want) return *error = "the given file does not match its signed checksum", false;
    fs::remove(to, ec);
    if (fs::path(given) != to) {
      ec.clear();
      fs::create_hard_link(given, to, ec);
      if (ec) fs::copy_file(given, to, fs::copy_options::overwrite_existing, ec);
      if (ec || sha256_path_hex(to) != want) return fs::remove(to, ec), *error = "the given file could not be copied in", false;
    }
    *file = to.string();
    return true;
  }
  *error = reasons.empty() ? "no signed checksums to check the given file against" : reasons;
  return false;
}

namespace {
// What an update replaces and the path inside it that marks it the game's; "" when not found.
fs::path update_target(const UpdateSource& src, InstallKind kind, const std::string& self, std::string* marker) {
  fs::path target = src.target;
  *marker = src.marker;
  if (kind == InstallKind::kMacApp) {
    if (target.empty()) target = app_of(self);
    if (!target.empty()) *marker = fs::path(self).lexically_relative(target).generic_string();
  } else if (kind == InstallKind::kAppImage) {
    if (target.empty()) target = self;
  } else if (kind == InstallKind::kFolder) {
    if (target.empty()) target = fs::path(self).parent_path();
    if (marker->empty()) *marker = fs::path(self).lexically_relative(target).generic_string();
  }
  return target;
}
// This user can make a file in `dir` (where the swap writes <target>.new and <target>.old): a file made and removed.
bool writable(const fs::path& dir) {
  std::error_code ec;
  const fs::path probe = dir / ".rekit-update-probe";
  { std::ofstream f(probe, std::ios::binary); if (!f) return false; }
  fs::remove(probe, ec);
  return true;
}
// The program the update replaces, for the launcher's mark above it: this one, or the recipe's target (its program,
// `marker`, inside it when the target is a folder).
std::string copy_program(const UpdateSource& src, const std::string& self) {
  if (src.target.empty()) return self;
  std::error_code ec;
  return !src.marker.empty() && fs::is_directory(src.target, ec) ? (fs::path(src.target) / src.marker).string() : src.target;
}
}  // namespace

std::string update_blocked(const UpdateSource& src, InstallKind kind) {
  if (kind == InstallKind::kUnknown || kind == InstallKind::kDevelopment)
    return "This copy can't update itself: get the new version from its release page.";
  const std::string self = self_path();
  if (self.empty()) return kMoveWords;  // a Mac app run translocated
  if (!src.launchers_copy && launchers_own(copy_program(src, self)))
    return "The launcher installed this copy: update it from the launcher.";
  if (kind == InstallKind::kWindowsSetupUser || kind == InstallKind::kWindowsSetupMachine) return {};  // the Setup finds it
  std::string marker;
  const fs::path target = update_target(src, kind, self, &marker);
  if (target.empty()) return "This copy is not inside a Mac app, so it can't update itself.";
  if (kind == InstallKind::kFolder) return folder_update_refused(target.string());
  if (!target.has_relative_path())  // a drive can't be moved aside (2026-11-28)
    return "This copy sits at the top of its drive (" + target.string() +
           "), so it can't update itself: move its files into a folder, or get the new version from its release page.";
  if (!writable(target.parent_path()))
    return "This copy's folder (" + target.parent_path().string() +
           ") can't be changed by this user, so it can't update itself: get the new version from its release page.";
  return {};
}

namespace {
constexpr const char* kBusyWords = "This copy is being updated by another start of the game or by the launcher: wait for it to finish, then try again.";

// mend_folder_update, said in the logs; the caller holds the lock.
FolderMend mend_and_say(const fs::path& folder, const std::string& user_folder) {
  FolderMend m = mend_folder_update(folder.string());
  for (const std::string& line : m.said) {
    std::fprintf(stderr, "rekit: update: %s\n", line.c_str());
    append_update_log(user_folder, line);
  }
  return m;
}
}  // namespace

namespace {
// The folder's lock, waited for: the start that has it ends, or its helper does. Null and `busy`: still taken after `seconds`.
std::unique_ptr<FolderLock> lock_folder(const fs::path& folder, int seconds, bool* busy) {
  for (int tries = 0;; ++tries) {
    std::unique_ptr<FolderLock> lock = FolderLock::take(folder.string(), busy);
    if (lock || !*busy || tries >= seconds * 5) return lock;
    SDL_Delay(200);
  }
}
}  // namespace

void mend_update_at_start(const std::string& user_folder, const std::string& folder) {
  const std::string self = folder.empty() ? self_path() : std::string();
  if (folder.empty() && self.empty()) return;
  const fs::path in = folder.empty() ? fs::path(self).parent_path() : fs::path(folder);
  std::error_code ec;
  if (!fs::is_directory(fs::symlink_status(in / kUpdateStage, ec))) return;
  bool busy = false;
  if (const auto lock = lock_folder(in, 10, &busy)) return (void)mend_and_say(in, user_folder);
  std::fprintf(stderr, "rekit: update: an update in %s is not finished: another start of the game is at it, or the folder can't be changed\n", in.string().c_str());
}

std::string setup_move_dir(const UpdateSource& src, const std::string& program_dir, bool all_users) {
  if (src.game_name.empty() || src.old_defaults.empty()) return {};
  std::error_code ec;
  const fs::path here = fs::path(program_dir).lexically_normal();
  std::vector<fs::path> bases;
  for (const char* v : {"ProgramW6432", "ProgramFiles", "ProgramFiles(x86)"})  // the process's, as family_root reads
    if (const char* b = std::getenv(v); b && *b) bases.push_back(b);
  if (const char* l = std::getenv("LOCALAPPDATA"); l && *l) bases.push_back(fs::path(l) / "Programs");
  for (const fs::path& b : bases)
    for (const std::string& n : src.old_defaults) {
      const fs::path old = (b / n).lexically_normal();
      const bool same = fs::exists(old, ec) && fs::exists(here, ec) ? fs::equivalent(old, here, ec) : old == here;
      if (!same) continue;
      std::string why;
      const std::string root = family_root(all_users, &why);
      if (!why.empty()) std::fprintf(stderr, "rekit: update: %s\n", why.c_str());
      return root.empty() ? std::string() : (fs::path(root) / src.game_name).string();
    }
  return {};
}

bool move_loose_mac_app_at_start(const std::string& key, const std::string& name, const std::function<void(const std::string&)>& log) {
#if defined(__APPLE__)
  const std::string self = self_path();
  if (self.empty()) return false;  // translocated: run from the disk image or a quarantined place
  const fs::path app = app_of(self);
  if (app.empty()) return false;
  const GameLocation l = game_location(app.string(), key, name, InstallKind::kMacApp);
  if (!l.move_mac_app) return false;
  if (!writable(app.parent_path())) {
    log("not moved into " + l.folder + ": " + app.parent_path().string() + " can't be changed by this user");
    return false;
  }
  std::string moved, error;
  if (!move_mac_app_into(app.string(), l.folder, key, &moved, &error)) {
    log("not moved into " + l.folder + ": " + error);
    return false;
  }
  log(app.string() + " moved into " + l.folder);
  if (!start_detached({"/usr/bin/open", "-n", moved})) {
    log("could not start it again from " + moved);
    return false;  // it runs on from memory; the next start is from the new place
  }
  return true;
#else
  (void)key, (void)name, (void)log;
  return false;
#endif
}

std::vector<std::string> disk_image_attach_args(const std::string& mount, const std::string& file) {
  return {"/usr/bin/hdiutil", "attach", "-nobrowse", "-readonly", "-noautoopen", "-noverify", "-mountpoint", mount, file};
}

std::string disk_image_app(const std::string& mount, std::string* why) {
  // The .apps and the other folders directly in `dir`; false (with `why`) when it can't be read or an .app is a link.
  std::string linked;  // a link to a folder met at the top (never followed): named when nothing else is there
  const auto entries = [why, &linked](const fs::path& dir, std::vector<fs::path>* apps, std::vector<fs::path>* folders) {
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
      const fs::path& p = it->path();
      const std::string name = p.filename().string();
      if (name.empty() || name[0] == '.') continue;
      std::error_code lec;
      const bool link = it->is_symlink(lec);
      const bool app = p.extension() == ".app";
      if (link && app) return *why = p.string() + " is a link, not an app", false;
      if (link && name != "Applications" && it->is_directory(lec) && linked.empty()) linked = name;
      if (link || !it->is_directory(lec)) continue;
      (app ? apps : folders)->push_back(p);
    }
    if (ec) return *why = dir.string() + " can't be read: " + ec.message(), false;
    return true;
  };
  std::vector<fs::path> apps, folders;
  if (!entries(mount, &apps, &folders)) return "";
  if (apps.size() > 1) return *why = "it holds " + std::to_string(apps.size()) + " apps", "";
  if (apps.size() == 1) return apps[0].string();
  if (folders.empty()) return *why = linked.empty() ? "it holds no app" : linked + " is a link, not a folder", "";
  if (folders.size() > 1) return *why = "it holds no app and " + std::to_string(folders.size()) + " folders", "";
  std::vector<fs::path> inner_folders;
  apps.clear();
  if (!entries(folders[0], &apps, &inner_folders)) return "";
  if (apps.size() != 1) return *why = folders[0].filename().string() + " holds " + std::to_string(apps.size()) + " apps", "";
  return apps[0].string();
}

UninstallPlan uninstall_plan(const UpdateSource& src, InstallKind kind) {
  UninstallPlan p;
  std::error_code ec;
  const std::string self = self_path();
  if (self.empty() && src.target.empty()) return p.why = kMoveWords, p;
  std::string marker;
  const fs::path target = update_target(src, kind, self, &marker);
  const fs::path mark = launchers_mark(copy_program(src, self));
  if (mark.empty()) {
#if defined(_WIN32)
    if (kind == InstallKind::kWindowsSetupUser || kind == InstallKind::kWindowsSetupMachine) {
      const fs::path unins = fs::path(self).parent_path() / "unins000.exe";
      if (fs::is_regular_file(unins, ec)) return p.setup = unins.string(), p;
      return p.why = "Its Setup's uninstaller is missing: remove it from Windows' Settings, Apps.", p;
    }
#endif
    return p.why = "This copy wasn't installed by the launcher or a Setup: remove it yourself.", p;
  }
  const fs::path folder = mark.parent_path();
  if (target.empty()) return p.why = "This copy's files could not be found.", p;
  if (fs::weakly_canonical(target, ec) == fs::weakly_canonical(folder, ec)) {  // the folder is the copy: its manifest's files
    std::vector<ManifestEntry> files;
    if (list_made_later(folder.string()) || !parse_manifest(read_text(folder / kFilesManifest), &files) || files.empty())
      return p.why = "This copy has no record of its files (" + std::string(kFilesManifest) + "), so its folder can't be told from yours: remove it yourself.", p;
    for (const ManifestEntry& e : files) {
      const fs::path f = (folder / fs::u8path(e.path)).make_preferred();  // "data/a.txt" as Windows' del takes it
      if (fs::exists(fs::symlink_status(f, ec))) p.remove.push_back(f.string());
    }
    p.remove.push_back((folder / kFilesManifest).string());
  } else {
    p.remove.push_back(target.string());
  }
  p.remove.push_back(mark.string());
  p.folder = folder.string();
  return p;
}

bool uninstall_copy(const UpdateSource& src, InstallKind kind, const std::string& user_folder, bool remove_saves, std::string* helper,
                    std::string* why) {
  std::error_code ec;
  std::unique_ptr<FolderLock> lock;
  std::string marker;
  if (const fs::path folder = kind == InstallKind::kFolder ? update_target(src, kind, self_path(), &marker) : fs::path();
      !folder.empty() && fs::is_directory(fs::symlink_status(folder / kUpdateStage, ec))) {  // an update first finished or put back
    bool busy = false;
    lock = lock_folder(folder, 5, &busy);
    if (!lock) return *why = busy ? kBusyWords : folder.string() + " can't be changed by this user.", false;
    if (mend_and_say(folder, user_folder).state == FolderMend::kNotYet)
      return *why = "An update of this copy is not finished yet: close the game, start it once, then uninstall it.", false;
  }
  const UninstallPlan p = uninstall_plan(src, kind);
  if (!p.why.empty()) return *why = p.why, false;
  if (const std::string own = own_file_path(user_folder); !own.empty() && fs::exists(own, ec)) {  // the player's, read where it is
    std::vector<std::string> gone = p.remove;
    if (remove_saves)
      for (const std::string& k : src.keep_now ? src.keep_now() : src.keep) gone.push_back(k);
    for (const std::string& g : gone) {
      const fs::path rel = fs::weakly_canonical(own, ec).lexically_relative(fs::weakly_canonical(g, ec));
      if (!rel.empty() && *rel.begin() != fs::path(".."))
        return *why = "Your own game file is in a folder that would be removed: " + own + ". Move it somewhere else first, then uninstall.", false;
    }
  }
  if (!user_folder.empty()) {
    const ProgramRecord rec = read_program_record(user_folder);
    const std::string self = self_path();
    if (!rec.program.empty() && rec.program == self) fs::remove(fs::path(user_folder) / kProgramRecord, ec);
    if (remove_saves)
      for (const std::string& k : src.keep_now ? src.keep_now() : src.keep) fs::remove_all(k, ec);
  }
#if defined(_WIN32)
  std::string dir;
  {
    std::string error;
    dir = update_dir(src.temp, src.recipe.key, &error);
    if (dir.empty()) return *why = "The uninstall can't start: " + error, false;
  }
  std::vector<std::string> remove;
  for (const std::string& r : p.remove) remove.push_back(u8(fs::path(r)));
  const std::string script = windows_uninstall_script(remove, p.folder.empty() ? "" : u8(fs::path(p.folder)), p.setup.empty() ? "" : u8(fs::path(p.setup)), own_pid());
  if (script.empty()) return *why = "This copy's path has a character the uninstaller can't carry (% or \").", false;
  const fs::path cmd_file = fs::path(dir) / kUpdateScriptName;
  fs::remove(fs::path(dir) / kUpdateFailedName, ec);
  std::ofstream(cmd_file, std::ios::binary | std::ios::trunc) << script;
  const char* root = SDL_getenv("SystemRoot");
  const std::string cmd = std::string(root && *root ? root : "C:\\Windows") + "\\System32\\cmd.exe";
  if (!start_detached({cmd, "/d", "/c", u8(cmd_file)}, dir)) return *why = "The uninstaller could not be started.", false;
  *helper = u8(cmd_file);
  return true;
#else
  for (const std::string& r : p.remove) {
    const fs::path f(r);
#if defined(__APPLE__)
    if (f.extension() == ".app" && fs::is_directory(f / "Contents", ec)) {  // the player's files in it to the folder's "kept files"
      const fs::path in = fs::weakly_canonical(self_path(), ec).lexically_relative(fs::weakly_canonical(f, ec));
      const std::string program = !in.empty() && *in.begin() != fs::path("..") ? in.generic_string() : "Contents/MacOS/" + fs::path(self_path()).filename().string();
      keep::drop_app(f, program, {}, p.folder, f.filename(), "rekit: uninstall");
    } else
#endif
      fs::remove_all(f, ec);
    if (ec || fs::exists(fs::symlink_status(f, ec))) return *why = r + " could not be removed: close the game and try again.", false;
    for (fs::path up = f.parent_path(); !p.folder.empty() && up.string().size() > p.folder.size() && fs::is_empty(up, ec); up = up.parent_path())
      fs::remove(up, ec);  // a folder its files left empty
  }
  lock.reset();
  if (!p.folder.empty() && fs::is_empty(p.folder, ec)) fs::remove(p.folder, ec);
  helper->clear();
  return true;
#endif
}

UpdateInstall install_update(const UpdateSource& src, InstallKind kind, const std::string& user_folder, const std::string& file,
                             bool github, const std::string& to, const std::string& counts) {
  UpdateInstall r;
  std::error_code ec;
  const std::string self = self_path();
  if (const std::string why = update_blocked(src, kind); !why.empty()) return r.words = why, r;
  std::string marker;
  const fs::path target = update_target(src, kind, self, &marker);
  // A copy the launcher installed (BT-99, only when it asked): its record names the new release once the program is in.
  const fs::path mark = src.launchers_copy ? fs::path(launchers_mark(copy_program(src, self))) : fs::path();
  const std::string new_mark =
      mark.empty() ? std::string() : launchers_mark_for(read_text(mark), to, fs::path(file).filename().string(), sha256_path_hex(file));
  const auto mark_into = [&](const fs::path& folder) {
    std::ofstream f(folder / mark.filename(), std::ios::binary | std::ios::trunc);
    f << new_mark;
    return static_cast<bool>(f);
  };
  const auto mark_after = [&]() {
    if (!mark.empty() && !mark_into(mark.parent_path())) std::fprintf(stderr, "rekit: update: %s could not be rewritten\n", mark.string().c_str());
  };
  std::unique_ptr<FolderLock> lock;
  if (kind == InstallKind::kFolder) {
    bool busy = false;
    lock = lock_folder(target, 5, &busy);
    if (!lock) return r.words = busy ? kBusyWords : "This copy's folder (" + target.string() + ") can't be changed by this user, so it can't update itself: get the new version from its release page.", r;
    if (mend_and_say(target, user_folder).state == FolderMend::kNotYet)
      return r.words = "An earlier update of this copy is not finished yet: close the game, start it again, then update.", r;
    // What an update of a kit before BT-250 left: its stayed entries back before its leftovers go.
    for (const std::string& line : mend_stay(target.string(), src.stay, marker)) std::fprintf(stderr, "rekit: update: %s\n", line.c_str());
    for (const std::string& line : clear_stale_old(target.string(), marker, nullptr)) std::fprintf(stderr, "rekit: update: %s\n", line.c_str());
  }
  // The player's files first: nothing changes when they could not be copied.
  const std::vector<std::string> keep = src.keep_now ? src.keep_now() : src.keep;
  if (!keep.empty()) {
    const Backup b = back_up(user_folder, keep, "update", kBackupsKept);
    if (!b.ok) return r.words = "Your files could not be backed up, so nothing was changed: " + b.error, r;
    r.backup = b.folder;
  }
  UpdateNote note{version_number(src.recipe.tag), version_number(to), counts, github, src.count_agent};
  const auto noted = [&]() { write_update_note(user_folder, note); };
  const std::string dir = fs::path(file).parent_path().string();
  std::vector<std::string> restart;
  [[maybe_unused]] size_t kept = 0;  // the player's files that were in the update's way
  // A folder copy: the release unpacked in the folder, checked, and the swap's journal written. Nothing of the copy changed.
  const auto prepared = [&](std::string* why) {
    const std::string fresh = stage_folder_update(target.string(), why);
    if (fresh.empty()) return false;
    // A release with only an AppImage (a folder copy is that AppImage unpacked): unpacked by the AppImage itself.
    if (is_appimage(file) ? !extract_appimage(file, fresh, marker, kAppImageSeconds, why) : !unpack_release(file, fresh, why))
      return *why = "unpacking it: " + *why, mend_folder_update(target.string()), false;
    fs::remove(file, ec);
    if (!carry_portable_mark(target.string(), fresh, why)) return mend_folder_update(target.string()), false;
    const fs::path at = mark.empty() ? fs::path() : fs::weakly_canonical(mark, ec).lexically_relative(fs::weakly_canonical(target, ec));
    return prepare_folder_update(target.string(), marker, src.stay, new_mark, at.generic_string(), why);
  };
  switch (kind) {
#if defined(_WIN32)
    case InstallKind::kWindowsSetupUser:
    case InstallKind::kWindowsSetupMachine:
    case InstallKind::kFolder: {
      std::string script;
      if (kind == InstallKind::kFolder) {
        std::string why;
        if (!prepared(&why)) return r.words = "The update could not be put in place: " + why, r;
        script = windows_folder_script(u8(target), own_pid(), src.no_restart ? "" : u8(fs::path(self)));
        if (script.empty()) mend_folder_update(target.string());
      } else {
        // An old-default copy moves into the family folder (the Setup's /DIR) and restarts from there.
        const bool all = kind == InstallKind::kWindowsSetupMachine;
        const std::string move = setup_move_dir(src, fs::path(self).parent_path().string(), all);
        const fs::path again = move.empty() ? fs::path(self) : fs::path(move) / fs::path(self).filename();
        if (!move.empty()) std::fprintf(stderr, "rekit: update: %s moves into %s\n", fs::path(self).parent_path().string().c_str(), move.c_str());
        script = windows_setup_script(u8(fs::path(file)), all, own_pid(), src.no_restart ? "" : u8(again), move.empty() ? "" : u8(fs::path(move)));
      }
      if (script.empty()) return r.words = "This copy's path has a character the updater can't carry (% or \").", r;
      const fs::path cmd_file = fs::path(dir) / kUpdateScriptName;
      fs::remove(fs::path(dir) / kUpdateRetriesName, ec);  // an earlier try's, never this one's
      std::ofstream(cmd_file, std::ios::binary | std::ios::trunc) << script;
      const char* root = SDL_getenv("SystemRoot");
      const std::string cmd = std::string(root && *root ? root : "C:\\Windows") + "\\System32\\cmd.exe";  // SDL's UTF-8
      noted();
      if (!start_detached({cmd, "/d", "/c", u8(cmd_file)}, dir)) {  // never in the game's folder (the script cds out too)
        fs::remove(fs::path(user_folder) / kUpdateNoteName, ec);
        if (kind == InstallKind::kFolder) mend_folder_update(target.string());
        return r.words = "The updater could not be started.", r;
      }
      static std::unique_ptr<FolderLock> until_the_end;  // the helper takes it once this process has gone
      until_the_end = std::move(lock);
      r.quit = true;
      r.words = kind == InstallKind::kWindowsSetupMachine ? "The game closes now; Windows asks to allow the update, then the game starts again."
                                                          : "The game closes now, updates and starts again.";
      return r;
    }
#else
    case InstallKind::kAppImage: {
      fs::permissions(file, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
      std::string why;
      if (!swap_in(file, target.string(), "", &why)) return r.words = "The update could not be put in place: " + why, r;
      fs::remove(file, ec);
      mark_after();
      restart = {target.string()};
      break;
    }
    case InstallKind::kFolder: {
      std::string why;
      if (!prepared(&why) || !swap_folder_update(target.string(), &why)) return r.words = "The update could not be put in place: " + why, r;
      kept = mend_and_say(target, user_folder).kept.size();
      // The new program must run before the restart asks it to (2026-11-28: one without its execute bit did nothing).
      fs::permissions(self, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
      if (access(self.c_str(), X_OK) != 0) return r.words = "The update is in place, but " + self + " cannot be run: start it yourself after chmod +x.", r;
      restart = {self};
      break;
    }
#endif
#if defined(__APPLE__)
    case InstallKind::kMacApp: {
      const fs::path mount = fs::path(dir) / "mount";
      fs::create_directories(mount, ec);
      std::string said;
      if (run_wait(disk_image_attach_args(mount.string(), file), &said) != 0)
        return fs::remove(mount, ec), r.words = "The update's disk image could not be opened.", r;
      std::string why;
      const fs::path app = disk_image_app(mount.string(), &why);
      if (app.empty()) {
        std::fprintf(stderr, "rekit: update: the disk image %s: %s\n", file.c_str(), why.c_str());
        append_update_log(user_folder, "the disk image " + fs::path(file).filename().string() + ": " + why);
        why = "the update's disk image isn't laid out as expected";
      }
      // A file the player put in the app: kept beside it in the game's own folder, else in the user folder.
      const fs::path beside = target.parent_path();
      const std::string kept = user_folder.empty() || fs::is_regular_file(beside / kGameFolderMark, ec) ? beside.string() : user_folder;
      const size_t had = files_under(fs::path(kept) / kKeptFolder);
      const bool ok = !app.empty() && swap_in(app.string(), target.string(), marker, &why, {}, kept);
      if (const size_t now = files_under(fs::path(kept) / kKeptFolder); now > had)
        append_update_log(user_folder, std::to_string(now - had) + " files in the app that are not the game's are kept in " + (fs::path(kept) / kKeptFolder).string());
      run_wait({"/usr/bin/hdiutil", "detach", "-force", mount.string()}, nullptr);
      fs::remove(mount, ec);
      if (!ok) return r.words = "The update could not be put in place: " + why, r;
      fs::remove(file, ec);
      mark_after();
      restart = {"/usr/bin/open", "-n", target.string()};
      if (!src.restart_args.empty()) restart.push_back("--args");
      break;
    }
#endif
    default:
      return r.words = "This copy can't update itself on this system: get the new version from its release page.", r;
  }
#if !defined(_WIN32)
  // Swapped: the note for the next start, then a helper that starts the game again once this one has gone.
  noted();
  restart.insert(restart.end(), src.restart_args.begin(), src.restart_args.end());
  if (!src.no_restart && !start_detached(posix_restart_command(own_pid(), restart)))
    return r.quit = true, r.words = "The game is updated; start it again.", r;
  r.quit = true, r.words = "The game closes now and starts again updated.";
  if (kept) r.words += kept == 1 ? " A file of yours that was in its way is in \"kept files\"." : " " + std::to_string(kept) + " files of yours that were in its way are in \"kept files\".";
#endif
  return r;
}

std::string update_failed_words_for(const std::string& said) {
  int code = 0;
  char scope[8] = "";
  if (std::sscanf(said.c_str(), "setup %d %7s", &code, scope) == 2) {
    // A declined permission prompt: Inno Setup's elevation answered with ERROR_CANCELLED (1223), or the Setup ending
    // before it began (1) in an all-users install, where the prompt is the likely cause.
    if (code == 1223 || (code == 1 && std::string(scope) == "all"))
      return "The update was not allowed to run (the permission prompt was declined, or the Setup could not start).";
    if (code == 2 || code == 5) return "The update was canceled.";
    return "The update did not finish.";
  }
  return "The update did not finish: the old copy could not be replaced.";
}

std::string update_failed_words(const UpdateSource& src, std::string* detail) {
  const fs::path base = src.temp.empty() ? fs::path(temp_folder()) : fs::path(src.temp);
  if (base.empty() || src.recipe.key.empty()) return {};
  std::string said = read_text(base / ("rekit-update-" + src.recipe.key) / kUpdateFailedName);  // never made here
  while (!said.empty() && (said.back() == '\n' || said.back() == '\r' || said.back() == ' ')) said.pop_back();
  if (detail) *detail = said;
  return said.empty() ? std::string() : update_failed_words_for(said);
}

namespace {
// One count sent (docs/counts.md): its answer ignored, never retried, capped at count_seconds (3 s), `go_on` false stops
// it. The request goes through the kit's update folder (curl writes the answer there; removed after).
void send_count(const UpdateSource& src, const std::string& url, const std::function<bool()>& go_on) {
  std::string error;
  const std::string dir = update_dir(src.temp, src.recipe.key, &error);
  if (dir.empty()) return;
  const fs::path got = fs::path(dir) / "count.txt";
  bool cancelled = false;
  if (!fetch_url(url, got.string(), 0, kit_settings().count_seconds, src.allow_file, [&](double) { return !go_on || go_on(); }, &error,
                 &cancelled, true))
    std::fprintf(stderr, "rekit: count: not sent (%s)\n", error.c_str());
  std::error_code ec;
  fs::remove(got, ec);
}
bool counts_allowed(const UpdateSource& src) { return !src.counts_on || src.counts_on(); }
std::string count_family() { return family().report_name ? family().report_name : ""; }
}  // namespace

namespace {
// The folder helper's waits on held files (kUpdateRetriesName), into the update log once, finished or not: a scanner
// slow enough to need them shows in players' logs.
void log_helper_waits(const UpdateSource& src, const std::string& user_folder) {
  std::string error;
  const std::string dir = update_dir(src.temp, src.recipe.key, &error);
  if (dir.empty()) return;
  const fs::path p = fs::path(dir) / kUpdateRetriesName;
  std::vector<std::string> tries;
  {
    std::ifstream f(p, std::ios::binary);
    for (std::string line; f && std::getline(f, line);) {
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (!line.empty()) tries.push_back(line);
    }
  }
  if (!tries.empty()) {
    std::string said = "the helper waited on held files, " + std::to_string(tries.size()) + (tries.size() == 1 ? " try" : " tries") +
                       " failed: " + tries.front();
    if (tries.size() > 1) said += (tries.size() > 2 ? " ... " : "; ") + tries.back();
    std::fprintf(stderr, "rekit: update: %s\n", said.c_str());
    append_update_log(user_folder, said);
  }
  std::error_code ec;
  fs::remove(p, ec);
}
}  // namespace

std::string report_finished_update(const UpdateSource& src, const std::string& user_folder, const std::function<bool()>& go_on,
                                   std::string* finished, bool* noted) {
  if (noted) *noted = false;
  UpdateNote n;
  if (!take_update_note(user_folder, &n)) return {};
  if (noted) *noted = true;
  log_helper_waits(src, user_folder);
  const int got_there = compare_versions(n.to, version_number(src.recipe.tag));
  if (got_there > 0) {  // still the older program: the update did not finish (not counted); the helper's reason, logged
    append_update_log(user_folder, "did not finish: " + n.from + " to " + n.to + " (this is " + version_number(src.recipe.tag) + ")");
    std::string error;
    if (const std::string dir = update_dir(src.temp, src.recipe.key, &error); !dir.empty()) {
      const fs::path why = fs::path(dir) / kUpdateFailedName;
      std::string said = read_text(why);
      while (!said.empty() && (said.back() == '\n' || said.back() == '\r' || said.back() == ' ')) said.pop_back();
      if (!said.empty()) std::fprintf(stderr, "rekit: update: %s\n", said.c_str()), append_update_log(user_folder, "the helper said: " + said);
      std::error_code ec;
      fs::remove(why, ec);
    }
    return n.to;
  }
  if (got_there == 0) {
    const std::string fin = n.from + " to " + n.to + (n.github ? " (github)" : " (mirror)");
    append_update_log(user_folder, "finished " + fin);
    if (finished) *finished = fin;
  }
  if (got_there != 0 || n.counts.empty() || kit_test_mode()) return {};
  if (!counts_allowed(src)) {
    std::fprintf(stderr, "rekit: count: the update %s to %s not sent (the counts are off)\n", n.from.c_str(), n.to.c_str());
    return {};
  }
  send_count(src, update_count_url(n.counts, src.recipe.key, n.from, n.to, n.github, n.agent.empty() ? kCountAgent : n.agent.c_str(), count_family()), go_on);
  return {};
}

StartCount count_start(const UpdateSource& src, const std::string& user_folder, const std::string& catalog_counts, bool noted,
                       const std::function<bool()>& go_on) {
  if (user_folder.empty()) return StartCount::kNone;
  const std::string version = version_number(src.recipe.tag);
  UpdatePrefs prefs = read_update_prefs(user_folder);
  const std::string last = prefs.last_version;
  const bool first_setup = take_first_setup(user_folder);  // taken whatever comes of it: one fresh setup, one look
  const std::string self = self_path();
  const StartCount c = noted ? StartCount::kNone : start_count(last, version, first_setup, self.empty() ? std::string() : launchers_tag(self));
  // Recorded before the count (a stopped or slow send never counts twice), and only upward: two copies sharing this
  // folder, started in turn, count the newer one's arrival once (docs/counts.md).
  if (!version.empty() && (last.empty() || compare_versions(last, version) < 0)) {
    prefs.last_version = version;
    write_update_prefs(user_folder, prefs);
  }
  if (c == StartCount::kNone) return c;
  const std::string base = !catalog_counts.empty() ? catalog_counts : src.counts_url;
  const char* what = c == StartCount::kInstall ? "the install" : "the update by hand";
  if (base.empty()) return std::fprintf(stderr, "rekit: count: %s not sent (no counts address)\n", what), c;
  if (!counts_allowed(src)) return std::fprintf(stderr, "rekit: count: %s not sent (the counts are off)\n", what), c;
  if (kit_test_mode()) return c;
  send_count(src, c == StartCount::kInstall ? count_url(base, "install", src.recipe.key, "", version, kCountAgent, "game", "none", count_family())
                                            : count_url(base, "update", src.recipe.key, last, version, kCountAgent, "hand", "none", count_family()),
             go_on);
  return c;
}

struct StartUpdateCheck::State {
  std::mutex m;
  std::atomic<bool> stop{false}, done{false};
  bool taken = false;
  UpdateCheck check;
  std::string counts, unfinished, finished;
  std::thread thread;
};

StartUpdateCheck::StartUpdateCheck(UpdateSource src, std::string user_folder) : state_(std::make_shared<State>()) {
  if (const char* base = SDL_GetBasePath()) load_kit_settings(base, user_folder, nullptr);  // the game's menu may read them first
  if (const KitSettings ks = kit_settings(); !ks.catalogs.empty() && !src.allow_file) src.catalogs = ks.catalogs;
  // A folder's update finished, or put back when it stopped part way. Then what a kit before BT-250 left: what stays with
  // the copy back in its folder, and a stale .old removed when it is the game's.
  if (const std::string self = self_path(); !self.empty()) {
    mend_update_at_start(user_folder, src.target);
    const fs::path folder = src.target.empty() ? fs::path(self).parent_path() : fs::path(src.target);
    const std::string marker = src.marker.empty() ? fs::path(self).lexically_relative(folder).generic_string() : src.marker;
    for (const std::string& line : mend_stay(folder.string(), src.stay, marker)) std::fprintf(stderr, "rekit: update: %s\n", line.c_str());
    for (const std::string& line : clear_stale_old(folder.string(), marker, nullptr)) std::fprintf(stderr, "rekit: update: %s\n", line.c_str());
  }
  if (!src.usable() || user_folder.empty()) {
    state_->done = true;
    return;
  }
  std::shared_ptr<State> s = state_;
  s->thread = std::thread([s, src = std::move(src), user_folder = std::move(user_folder)]() {
    clear_unpacked();  // what a setup that crashed left (rekit/sources.h)
    std::string finished;
    bool noted = false;
    std::string unfinished = report_finished_update(src, user_folder, [s]() { return !s->stop.load(); }, &finished, &noted);
    {
      std::lock_guard<std::mutex> lock(s->m);
      s->unfinished = unfinished, s->finished = finished;
    }
    UpdatePrefs prefs = read_update_prefs(user_folder);
    const int64_t now = now_of(src);
    const bool due = !unfinished.empty() || (!launched_by_launcher() && start_check_due(prefs, now));
    if (!s->stop && !kit_test_mode() && due) {
      prefs.last_check = now;
      write_update_prefs(user_folder, prefs);  // once a day, whatever the answer
      std::string counts;
      UpdateCheck c = check_update(src, &counts, [s]() { return !s->stop.load(); });
      std::lock_guard<std::mutex> lock(s->m);
      s->check = std::move(c), s->counts = std::move(counts);
    }
    // An install or a hand update (docs/counts.md): the catalog's address when the check read one, else the game's.
    if (!s->stop) {
      std::string catalog_counts;
      {
        std::lock_guard<std::mutex> lock(s->m);
        catalog_counts = s->counts;
      }
      count_start(src, user_folder, catalog_counts, noted, [s]() { return !s->stop.load(); });
    }
    s->done = true;
  });
}

StartUpdateCheck::~StartUpdateCheck() {
  state_->stop = true;  // a fetch in progress is stopped (fetch_url asks go_on as it waits)
  if (state_->thread.joinable()) state_->thread.join();
}

bool StartUpdateCheck::running() const { return !state_->done; }

bool StartUpdateCheck::take(UpdateCheck* check, std::string* counts, std::string* unfinished, std::string* finished) {
  if (!state_->done) return false;
  std::lock_guard<std::mutex> lock(state_->m);
  if (state_->taken) return false;
  state_->taken = true;
  *check = state_->check, *counts = state_->counts;
  if (unfinished) *unfinished = state_->unfinished;
  if (finished) *finished = state_->finished;
  return true;
}

}  // namespace rekit::sdl
