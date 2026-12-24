// A folder's update in place (rekit/folder_update.h, BT-250): the player's files among the game's stay where they are,
// through a stop at every change on the disk, by this program killed for real.
#include "rekit/folder_update.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "rekit/files.h"
#include "rekit/hash.h"
#include "rekit/manifest.h"
#include "rekit/program_record.h"
#include "rekit/player_files.h"
#include "rekit/update.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

using Files = std::map<std::string, std::string>;

#if defined(_WIN32)
constexpr const char* kProgram = "demo.exe";
constexpr const char* kLibrary = "engine.dll";
#else
constexpr const char* kProgram = "demo";
constexpr const char* kLibrary = "libengine.so.1";
#endif

void put(const fs::path& p, const std::string& text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << text;
}
std::string read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
void put_all(const fs::path& d, const Files& f) {
  for (const auto& [n, text] : f) put(d / n, text);
}

const Files kOld = {{kProgram, "old program"}, {kLibrary, "old engine"}, {"data/a.txt", "old a"}, {"data/b.txt", "old b"}, {"data/gone.txt", "gone in the new"},
                    {"data/tuned.txt", "gone too"}, {"only/old.txt", "a folder of the old"}, {"readme.txt", "the same"}};
const Files kNew = {{kProgram, "new program"}, {kLibrary, "new engine"}, {"data/a.txt", "new a"}, {"data/b.txt", "new b"}, {"data/new.txt", "new file"},
                    {"data/c", "a new file, a folder of the player's there"}, {"maps/one.map", "a new folder, a file of the player's there"}, {"readme.txt", "the same"}};
// The player's: loose ones, which are never touched, and those in the new version's way.
const Files kLoose = {{"taxes.pdf", "loose"}, {"data/notes.txt", "loose in a folder of the game's"}, {"holiday/photo.jpg", "a loose folder"},
                      {"only/mine.txt", "in a folder the new version hasn't"}, {"kept files/before.txt", "kept before"}, {"install/data.zbd", "stays"}};
const Files kInWay = {{"data/new.txt", "the player's, with a new file's name"}, {"data/c/mine.txt", "the player's folder"}, {"maps", "the player's file"}};
const Files kChanged = {{"data/b.txt", "b, tuned by the player"}, {"data/tuned.txt", "tuned, gone in the new"}};
constexpr const char* kRecordNew = "game=demo\ntag=v2\n";

std::string record_of(const Files& f) {
  std::string out;
  for (const auto& [n, text] : f) out += rekit::sha256_hex(reinterpret_cast<const uint8_t*>(text.data()), text.size()) + "  " + n + "\n";
  return out;
}

// The old copy with the player's files in it, and the release unpacked in its stage.
void lay(const fs::path& game, bool others = true) {
  std::error_code ec;
  fs::remove_all(game, ec);
  put_all(game, kOld), put(game / rekit::kFilesManifest, record_of(kOld)), put(game / "rebuild-game.txt", "game=demo\ntag=v1\n");
  if (others) put_all(game, kChanged), put_all(game, kLoose), put_all(game, kInWay);
  std::string error;
  const std::string fresh = rekit::stage_folder_update(game.string(), &error);
  EXPECT(!fresh.empty());
  put_all(fresh, kNew), put(fs::path(fresh) / rekit::kFilesManifest, record_of(kNew));
}
bool prepare(const fs::path& game, std::string* error) {
  return rekit::prepare_folder_update(game.string(), kProgram, {"install"}, kRecordNew, "rebuild-game.txt", error);
}
void update(const fs::path& game) {
  std::string error;
  if (prepare(game, &error) && rekit::swap_folder_update(game.string(), &error)) rekit::mend_folder_update(game.string());
  if (!error.empty()) std::printf("  %s\n", error.c_str());
}

bool has(const fs::path& game, const Files& f) {
  return std::all_of(f.begin(), f.end(), [&](const auto& e) { return fs::is_regular_file(game / e.first) && read(game / e.first) == e.second; });
}
std::vector<fs::path> files_in(const fs::path& game) {
  std::vector<fs::path> files, folders;
  rekit::keep::walk(game, &files, &folders);
  return files;
}
bool no_stage(const fs::path& game) { return !fs::exists(game / rekit::kUpdateStage) && !fs::exists(game / rekit::kUpdateLock); }
bool whole_old(const fs::path& game) {
  Files all = kOld;
  for (const auto* some : {&kChanged, &kLoose, &kInWay})
    for (const auto& [n, text] : *some) all[n] = text;
  return has(game, all) && read(game / rekit::kFilesManifest) == record_of(kOld) && read(game / "rebuild-game.txt").find("tag=v1") != std::string::npos &&
         files_in(game).size() == all.size() + 2 && no_stage(game);
}
bool whole_new(const fs::path& game) {
  Files all = kNew;
  for (const auto& [n, text] : kLoose) all[n] = text;
  for (const auto* some : {&kInWay, &kChanged})
    for (const auto& [n, text] : *some) all["kept files/" + n] = text;
  return has(game, all) && read(game / rekit::kFilesManifest) == record_of(kNew) && read(game / "rebuild-game.txt") == kRecordNew &&
         files_in(game).size() == all.size() + 2 && no_stage(game);
}
void show(const std::string& what, const fs::path& game) {
  std::printf("  %s:\n", what.c_str());
  for (const fs::path& f : files_in(game)) std::printf("    %s = %s\n", f.generic_string().c_str(), read(game / f).substr(0, 50).c_str());
}

int at = 0, stop_at = -1, fail_at = -1;
enum class How { kThrow, kKill } how = How::kThrow;
struct Stopped {};
std::vector<std::string>* touched = nullptr;
bool on_step(const char*, const std::string& path) {
  if (touched) touched->push_back(path);
  if (at == stop_at) {
    if (how == How::kThrow) throw Stopped{};
#if defined(_WIN32)
    TerminateProcess(GetCurrentProcess(), 9);
#else
    ::kill(::getpid(), SIGKILL);
#endif
  }
  return at++ != fail_at;
}
// `fn` with a stop, or a failure, at its nth change on the disk (-1 none): how many it made.
int run(const std::function<void()>& fn, int stop, int fail = -1) {
  at = 0, stop_at = stop, fail_at = fail;
  rekit::disk_step = on_step;
  try {
    fn();
  } catch (const Stopped&) {
  }
  rekit::disk_step = nullptr;
  return at;
}

const char* env_of(const char* n) {
  const char* v = std::getenv(n);
  return v && *v ? v : nullptr;
}
void set_env(const char* n, const std::string& v) {
#if defined(_WIN32)
  _putenv_s(n, v.c_str());
#else
  v.empty() ? ::unsetenv(n) : ::setenv(n, v.c_str(), 1);
#endif
}
// This program again, only folder_update_child, killed at its nth change. True: it was killed.
bool child(const fs::path& game, int kill_at) {
  const std::string was = env_of("REKIT_TEST") ? env_of("REKIT_TEST") : "", was2 = env_of("MW3_TEST") ? env_of("MW3_TEST") : "";
  set_env("REKIT_TEST", "folder_update_child"), set_env("MW3_TEST", ""), set_env("FOLDER_UPDATE_CHILD", game.string());
  set_env("FOLDER_UPDATE_KILL_AT", std::to_string(kill_at));
  bool killed = false;
#if defined(_WIN32)
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  std::wstring line = L"\"" + fs::path(rekit::self_path()).wstring() + L"\"";
  if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    killed = code == 9;
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
  }
#else
  std::fflush(stdout);
  const std::string self = rekit::self_path();
  if (const pid_t p = ::fork(); p == 0) {
    if (!std::freopen("/dev/null", "w", stdout)) ::_exit(3);
    ::execl(self.c_str(), self.c_str(), static_cast<char*>(nullptr));
    ::_exit(3);
  } else if (p > 0) {
    int st = 0;
    ::waitpid(p, &st, 0);
    killed = WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL;
  }
#endif
  set_env("REKIT_TEST", was), set_env("MW3_TEST", was2), set_env("FOLDER_UPDATE_CHILD", ""), set_env("FOLDER_UPDATE_KILL_AT", "");
  return killed;
}

fs::path base(const char* name) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / "folder-update" / name / "Game";
  fs::create_directories(d.parent_path());
  return d;
}

}  // namespace

// The killed program itself (child, above); nothing in a plain run.
TEST(folder_update_child) {
  const char* game = env_of("FOLDER_UPDATE_CHILD");
  if (!game) return;
  how = How::kKill;
  run([&] { update(game); }, std::atoi(env_of("FOLDER_UPDATE_KILL_AT")));
}

// The update goes through with the player's files in their places; those in its way, and the game's they changed, are in
// "kept files", said. No other file of theirs is touched at all.
TEST(folder_update_leaves_the_players_files) {
  const fs::path game = base("whole");
  lay(game);
  for (int i = 0; i < 300; ++i) put(game / ("download " + std::to_string(i) + ".bin"), "x");
  std::vector<std::string> paths;
  touched = &paths;
  std::string error;
  rekit::FolderMend m;
  run([&] {
    EXPECT(rekit::folder_update_refused(game.string()).empty());
    EXPECT(prepare(game, &error) && rekit::swap_folder_update(game.string(), &error));
    m = rekit::mend_folder_update(game.string());
  }, -1);
  touched = nullptr;
  for (const std::string& line : m.said) std::printf("  %s\n", line.c_str());
  int theirs = 0;
  for (const std::string& p : paths) {
    const std::string rel = fs::path(p).lexically_relative(game).generic_string();
    if (kLoose.count(rel) || rel.rfind("download ", 0) == 0 || rel == "holiday" || rel == "." || rel == "install") ++theirs, std::printf("  touched: %s\n", rel.c_str());
  }
  EXPECT(theirs == 0 && paths.size() > 30);
  for (int i = 0; i < 300; ++i) EXPECT(fs::remove(game / ("download " + std::to_string(i) + ".bin")));
  if (!whole_new(game)) show(error, game);
  EXPECT(whole_new(game) && !fs::exists(game / "only" / "old.txt"));
  EXPECT(m.state == rekit::FolderMend::kFinished && m.kept.size() == 5 && m.said.size() == 2 && m.said[1].find("files of yours were in the update's way") != std::string::npos);
  EXPECT(rekit::mend_folder_update(game.string()).state == rekit::FolderMend::kNothing);
  // The next one starts from there, "kept files" from before with it.
  const std::string fresh = rekit::stage_folder_update(game.string(), &error);
  Files next = kNew;
  next[kProgram] = "newer program", next["data/a.txt"] = "newer a";
  put_all(fresh, next), put(fs::path(fresh) / rekit::kFilesManifest, record_of(next));
  put(game / "data" / "b.txt", "b, tuned again");
  update(game);
  EXPECT(read(game / kProgram) == "newer program" && read(game / "data" / "a.txt") == "newer a" && has(game, kLoose) && no_stage(game));
  EXPECT(read(game / "kept files" / "data" / "b.txt") == "b, tuned by the player" && read(game / "kept files" / "data" / "b 2.txt") == "b, tuned again");
}

// Killed at every change on the disk, from the preparation to the last removal: the next start has the old copy whole or
// the new one, and every file of the player's.
TEST(folder_update_killed_at_every_change) {
  const fs::path game = base("killed");
  lay(game);
  const int all = run([&] { update(game); }, -1);
  EXPECT(all > 30 && whole_new(game));
  int bad = 0, back = 0;
  for (int k = 0; k < all && bad < 3; ++k) {
    lay(game);
    const bool killed = child(game, k);
    const bool in = !fs::exists(game / rekit::kUpdateStage / "new" / kProgram);
    bool busy = false;
    const bool lock = rekit::FolderLock::take(game.string(), &busy) != nullptr;
    rekit::mend_folder_update(game.string());
    back += !in;
    if (!killed || !lock || (in ? !whole_new(game) : !whole_old(game))) ++bad, show("killed at " + std::to_string(k) + (killed ? "" : " (it was not)"), game);
  }
  std::printf("  %d changes, killed at each: %d put back, %d finished\n", all, back, all - back);
  EXPECT(bad == 0 && back > 10 && all - back > 10);
}

// Stopped twice: the mend too, at each of its changes. And each change failing once, or from there on.
TEST(folder_update_mend_stopped_and_changes_failing) {
  const fs::path game = base("twice");
  lay(game);
  const int all = run([&] { update(game); }, -1);
  int bad = 0;
  for (int k = 1; k < all && bad < 3; k += 3)
    for (int j = 0; bad < 3; ++j) {
      lay(game);
      run([&] { update(game); }, k);
      const bool in = !fs::exists(game / rekit::kUpdateStage / "new" / kProgram);
      const int made = run([&] { rekit::mend_folder_update(game.string()); }, j);
      rekit::mend_folder_update(game.string());
      if (in ? !whole_new(game) : !whole_old(game)) ++bad, show("stopped at " + std::to_string(k) + ", the mend at " + std::to_string(j), game);
      if (made < j) break;
    }
  for (int k = 0; k < all && bad < 3; ++k) {
    lay(game);
    run([&] { update(game); }, -1, k);
    rekit::mend_folder_update(game.string());
    if (!whole_new(game) && !whole_old(game)) ++bad, show("failing at " + std::to_string(k), game);
  }
  EXPECT(bad == 0);
}

// Refused before anything is changed: no record, a release not whole, or holding what stays; and what only the player's
// names hold is not asked of (a folder that can't be read, BT-250).
TEST(folder_update_refused_and_checked_first) {
  const fs::path game = base("refused");
  lay(game);
  std::string error;
  const fs::path fresh = game / rekit::kUpdateStage / "new";
  put(fresh / "data" / "a.txt", "cut sh");
  EXPECT(!prepare(game, &error) && error.find("not whole (data/a.txt)") != std::string::npos && whole_old(game));
  lay(game);
  put(fresh / "install" / "x", "x");
  EXPECT(!prepare(game, &error) && error.find("install") != std::string::npos && whole_old(game));
  lay(game);
  fs::remove(fresh / kProgram);
  EXPECT(!prepare(game, &error) && whole_old(game));
  EXPECT(rekit::folder_update_refused(game.string()).empty());
  EXPECT(rekit::folder_update_refused(game.root_path().string()).find("top of its drive") != std::string::npos);
#if !defined(_WIN32)
  std::error_code ec;
  fs::permissions(game / "holiday", fs::perms::none, ec);
  EXPECT(rekit::folder_update_refused(game.string()).empty());
  fs::permissions(game / "holiday", fs::perms::owner_all, ec);
  fs::permissions(game / "data", fs::perms::owner_read | fs::perms::owner_exec, ec);
  EXPECT(rekit::folder_update_refused(game.string()).find("can't be changed") != std::string::npos);
  fs::permissions(game / "data", fs::perms::none, ec);
  EXPECT(rekit::folder_update_refused(game.string()).find("can be read") != std::string::npos);
  fs::permissions(game / "data", fs::perms::owner_all, ec);
#endif
  fs::remove(game / rekit::kFilesManifest);
  EXPECT(rekit::folder_update_refused(game.string()).find("no record") != std::string::npos);
}

// The release unpacked by hand over a stopped update (what is left to do when the program won't start): finished, and a
// different version put over it stays.
TEST(folder_update_unpacked_by_hand_over_a_stopped_one) {
  const fs::path game = base("hand");
  std::string error;
  lay(game);
  EXPECT(prepare(game, &error));
  run([&] { rekit::swap_folder_update(game.string(), &error); }, 9);
  std::error_code ec;
  put_all(game / "kept files", {{"data/new.txt", kInWay.at("data/new.txt")}, {"data/c/mine.txt", kInWay.at("data/c/mine.txt")}, {"maps", kInWay.at("maps")}});
  fs::remove_all(game / "data" / "c", ec), fs::remove_all(game / "maps", ec), fs::remove_all(game / rekit::kUpdateStage / "aside", ec);
  put_all(game, kNew), put(game / rekit::kFilesManifest, record_of(kNew));
  rekit::mend_folder_update(game.string());
  EXPECT(has(game, kNew) && has(game, kLoose) && no_stage(game));
  lay(game);
  EXPECT(prepare(game, &error));
  run([&] { rekit::swap_folder_update(game.string(), &error); }, 9);
  put(game / kProgram, "another version");
  const rekit::FolderMend m = rekit::mend_folder_update(game.string());
  EXPECT(m.state == rekit::FolderMend::kFinished && read(game / kProgram) == "another version" && has(game, kLoose) && no_stage(game));
}

// One at a time, over processes; a lock file left by a killed one holds nobody up.
TEST(folder_update_lock) {
  const fs::path game = base("lock");
  fs::create_directories(game);
  bool busy = true;
  auto one = rekit::FolderLock::take(game.string(), &busy);
  EXPECT(one && !busy);
  EXPECT(!rekit::FolderLock::take(game.string(), &busy) && busy);
  one.reset();
  EXPECT(!fs::exists(game / rekit::kUpdateLock));
  put(game / rekit::kUpdateLock, "");
  one = rekit::FolderLock::take(game.string(), &busy);
  EXPECT(one && !busy);
  EXPECT(!rekit::FolderLock::take((game / "not there").string(), &busy) && !busy);
}

// Portable mode's switch, and what stays with the copy, stay though the old record names them and the new one doesn't.
TEST(folder_update_keeps_the_portable_mark) {
  const fs::path game = base("portable");
  Files old = kOld, next = kNew;
  old["portable.txt"] = "the switch", old["install/data.zbd"] = "stays";  // a record that names what stays
  lay(game, false);
  put(game / "portable.txt", "the switch"), put(game / "install" / "data.zbd", "stays"), put(game / rekit::kFilesManifest, record_of(old));
  put(game / rekit::kUpdateStage / "new" / "portable.txt", "the switch");
  update(game);
  EXPECT(has(game, next) && read(game / "portable.txt") == "the switch" && read(game / "install" / "data.zbd") == "stays" && no_stage(game) && !fs::exists(game / "kept files"));
}

#if !defined(_WIN32)
// The game's own links (a library's names; the record leaves them out): the new ones in, the old ones gone, a player's
// link to somewhere else kept.
TEST(folder_update_links) {
  const fs::path game = base("links"), away = game.parent_path() / "away";
  put(away / "mine.txt", "mine");
  lay(game, false);
  std::error_code ec;
  fs::create_symlink("gone.txt", game / "data" / "to-gone", ec);
  fs::create_symlink("a.txt", game / "data" / "to-a", ec);
  fs::create_symlink(away, game / "maps", ec);  // where a new folder goes
  fs::create_symlink(away, game / "elsewhere", ec);
  fs::create_symlink("b.txt", game / rekit::kUpdateStage / "new" / "data" / "to-a", ec);
  const int all = [&] {
    int n = 0;
    std::string error;
    EXPECT(prepare(game, &error));
    n = run([&] { rekit::swap_folder_update(game.string(), &error); }, -1);
    rekit::mend_folder_update(game.string());
    return n;
  }();
  EXPECT(all > 5 && has(game, kNew) && fs::read_symlink(game / "data" / "to-a", ec) == "b.txt" && !rekit::keep::there(game / "data" / "to-gone"));
  EXPECT(fs::read_symlink(game / "elsewhere", ec) == away && fs::read_symlink(game / "kept files" / "maps", ec) == away && read(away / "mine.txt") == "mine");
  EXPECT(files_in(away).size() == 1);
}
#endif

// The Windows helper's script, written on every system.
TEST(folder_update_windows_script) {
  const fs::path game = base("script");
  std::string error;
  EXPECT(rekit::windows_folder_script(game.string(), 7, "").empty());  // nothing prepared
  lay(game);
  EXPECT(prepare(game, &error));
  const std::u8string g8 = game.u8string();
  const std::string g(g8.begin(), g8.end()), s = rekit::windows_folder_script(g, 7, g + "\\demo.exe");
  EXPECT(s.rfind("@echo off\r\nchcp 65001 >nul\r\n", 0) == 0 && s.find("PID eq 7\"") != std::string::npos);
  // The program is the last file put in, the libraries before it, both tried first; the record after them.
  const std::string prog = std::string("set \"X=") + kProgram + "\"\r\n", lib = std::string("set \"X=") + kLibrary + "\"\r\n";
  EXPECT(s.find(prog + "call :held || goto held_out") < s.find("call :put ") && s.find(lib + "call :held") < s.find("call :put "));
  EXPECT(s.find("call :put ", s.find(prog + "call :put ") + prog.size() + 5) == std::string::npos && s.find(lib + "call :put ") < s.find(prog + "call :put "));
  EXPECT(s.find("set \"X=data\\a.txt\"\r\ncall :put ") < s.find(lib + "call :put ") && s.find(prog + "call :put ") < s.find("\\record\""));
  EXPECT(s.find("start \"\" ") < s.find("\r\n:swap\r\n") && s.find("del /f /q \"%T%\\.rebuild-update.lock\"") < s.find("start \"\" "));
  EXPECT(rekit::windows_folder_script(g, 7, "C:\\100%\\demo.exe").empty());
}

#if defined(_WIN32)
namespace {
std::string u8s(const fs::path& p) {
  const std::u8string t = p.u8string();
  return std::string(t.begin(), t.end());
}
PROCESS_INFORMATION start_script(const fs::path& helper, const std::string& text) {
  fs::create_directories(helper);
  const fs::path script = helper / rekit::kUpdateScriptName;
  std::ofstream(script, std::ios::binary) << text;
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  std::wstring line = L"C:\\Windows\\System32\\cmd.exe /d /c \"" + script.wstring() + L"\"";
  EXPECT(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, helper.c_str(), &si, &pi));
  return pi;
}
void end_of(PROCESS_INFORMATION& pi) {
  WaitForSingleObject(pi.hProcess, 90000);
  CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
}
}  // namespace

// The helper's script run for real (pid 3: never a process's): the swap, then the mend; killed after each of its steps;
// a held program or data file waited out, or nothing changed; another start at it.
TEST(folder_update_script_swaps) {
  const fs::path game = base("script run Jos\xC3\xA9 & Co"), helper = fs::path(REKIT_TEST_TMP) / "folder-update" / "helper";
  std::string error;
  lay(game);
  EXPECT(prepare(game, &error));
  auto p = start_script(helper, rekit::windows_folder_script(u8s(game), 3, ""));
  end_of(p);
  EXPECT(read(game / "rebuild-game.txt") == kRecordNew && read(game / kProgram) == "new program" && !fs::exists(helper / rekit::kUpdateFailedName));
  EXPECT(!fs::exists(game / rekit::kUpdateLock) && !fs::exists(helper / rekit::kUpdateScriptName));
  const rekit::FolderMend m = rekit::mend_folder_update(game.string());
  if (!whole_new(game)) show("after the script", game);
  EXPECT(whole_new(game) && m.kept.size() == 5);
}

TEST(folder_update_script_killed_at_every_step) {
  const fs::path game = base("script killed"), helper = fs::path(REKIT_TEST_TMP) / "folder-update" / "helper", here = helper / "here.txt";
  std::string error;
  std::vector<size_t> steps;  // each "set X" of the swap's own steps, and the script's part after the program is in
  lay(game);
  EXPECT(prepare(game, &error));
  const std::string whole = rekit::windows_folder_script(u8s(game), 3, "");
  const size_t from = whole.find(":swap\r\n"), to = whole.find("exit /b 0\r\n", from);
  for (size_t s = whole.find("|| goto back\r\n", from); s < to; s = whole.find("|| goto back\r\n", s + 1)) steps.push_back(s + 14);
  EXPECT(steps.size() >= 10);
  int back = 0, bad = 0;
  for (size_t k = 0; k < steps.size() && bad < 3; ++k) {
    std::error_code ec;
    fs::remove_all(helper, ec);
    lay(game);
    EXPECT(prepare(game, &error));
    std::string s = whole;
    s.insert(steps[k], "echo x> \"" + u8s(here) + "\"\r\nping -n 60 127.0.0.1 >nul\r\n");
    auto p = start_script(helper, s);
    for (int n = 0; n < 200 && !fs::exists(here); ++n) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const bool reached = fs::exists(here);
    bool busy = false;
    const bool held = !rekit::FolderLock::take(game.string(), &busy) && busy;  // the script has the lock
    // The script and its ping: what it started has the lock's handle too.
    std::wstring kill = L"C:\\Windows\\System32\\taskkill.exe /F /T /PID " + std::to_wstring(p.dwProcessId);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pk{};
    if (CreateProcessW(nullptr, kill.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pk)) end_of(pk);
    end_of(p);
    const bool in = !fs::exists(game / rekit::kUpdateStage / "new" / kProgram);
    back += !in;
    rekit::mend_folder_update(game.string());
    fs::remove(game / rekit::kUpdateLock, ec);
    if (!reached || !held || (in ? !whole_new(game) : !whole_old(game))) ++bad, show("killed after step " + std::to_string(k) + (held ? "" : ", no lock"), game);
  }
  std::printf("  killed after each of %zu steps: %d put back\n", steps.size(), back);
  EXPECT(bad == 0 && back == static_cast<int>(steps.size()) - 1);
}

TEST(folder_update_script_waits_out_a_held_file) {
  const fs::path game = base("script held"), helper = fs::path(REKIT_TEST_TMP) / "folder-update" / "helper";
  struct Case { std::string file; int ms; bool swaps; };
  for (const Case& c : {Case{kProgram, 3000, true}, Case{kProgram, 20000, false}, Case{"data/new.txt", 3000, true}, Case{"data/new.txt", 20000, false}}) {
    std::error_code ec;
    fs::remove_all(helper, ec);
    std::string error;
    lay(game);
    EXPECT(prepare(game, &error));
    HANDLE held = CreateFileW((game / c.file).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    EXPECT(held != INVALID_HANDLE_VALUE);
    std::thread let_go([held, ms = c.ms] {
      std::this_thread::sleep_for(std::chrono::milliseconds(ms));
      CloseHandle(held);
    });
    const auto t0 = std::chrono::steady_clock::now();
    auto p = start_script(helper, rekit::windows_folder_script(u8s(game), 3, ""));
    end_of(p);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    let_go.join();
    const std::string tries = read(helper / rekit::kUpdateRetriesName), said = read(helper / rekit::kUpdateFailedName);
    const auto n = std::count(tries.begin(), tries.end(), '\n');
    std::printf("  %s held %d ms: %.1f s, %d failed tries, %s", c.file.c_str(), c.ms, secs, static_cast<int>(n), said.empty() ? "swapped\n" : said.c_str());
    EXPECT(said.empty() == c.swaps && n >= 1 && (c.swaps ? n < rekit::kHelperMoveTries : n == rekit::kHelperMoveTries && secs > 9 && secs < 18));
    if (!c.swaps)  // put back by the script itself: the old program starts next
      EXPECT(read(game / "data" / "a.txt") == "old a" && read(game / "maps") == kInWay.at("maps") && has(game, kChanged) && has(game, kInWay));
    rekit::mend_folder_update(game.string());
    if (c.swaps ? !whole_new(game) : !whole_old(game)) show("held", game);
    EXPECT(c.swaps ? whole_new(game) : whole_old(game));
  }
}

// Another start holds the lock: the script waits, then goes on; and one that put the update away meanwhile is said.
TEST(folder_update_script_waits_for_the_lock) {
  const fs::path game = base("script lock"), helper = fs::path(REKIT_TEST_TMP) / "folder-update" / "helper";
  for (const bool put_away : {false, true}) {
    std::error_code ec;
    fs::remove_all(helper, ec);
    std::string error;
    bool busy = false;
    lay(game);
    EXPECT(prepare(game, &error));
    const std::string text = rekit::windows_folder_script(u8s(game), 3, "");
    auto lock = rekit::FolderLock::take(game.string(), &busy);
    auto p = start_script(helper, text);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    EXPECT(read(game / kProgram) == "old program" && read(game / "data" / "a.txt") == "old a");
    if (put_away) rekit::mend_folder_update(game.string());
    lock.reset();
    end_of(p);
    const std::string said = read(helper / rekit::kUpdateFailedName);
    std::printf("  %s", said.empty() ? "swapped\n" : said.c_str());
    rekit::mend_folder_update(game.string());
    EXPECT(put_away ? whole_old(game) && said.find("put away") != std::string::npos : whole_new(game) && said.empty());
  }
}
#endif
