#include "frontend/sdl/sdl_update.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/launcher_settings.h"
#include "frontend/sdl/sdl_catalog.h"  // cache_dir
#include "frontend/sdl/run_log.h"    // hand_over
#include "frontend/sdl/sdl_games.h"  // detach_soon
#include "frontend/sdl/small_update.h"

#include "rekit/files.h"
#include "rekit/hash.h"
#include "rekit/player_files.h"
#include "rekit/update.h"  // own_traffic
#include "rekit/sign.h"
#include "rekit/portable.h"
#include "rekit/sdl/child.h"
#include "upgrades/update/sources.h"

#if defined(__APPLE__)
#include <libproc.h>
#include <mach-o/dyld.h>
#endif
#if !defined(_WIN32)
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#endif
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

#include <SDL3/SDL.h>

#include <cerrno>
#include <cstdio>
#include <cctype>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <cstring>
#include <ctime>
#include <vector>

namespace fs = std::filesystem;

namespace sdlfe {
namespace {

// A child's output read at least SDL's 1024-byte read-ahead at a time. A smaller read on Windows goes through it, and
// SDL 3.4.20 (SDL_iostream.c, windows_file_read's FIXME) drops what the read-ahead still held when the pipe then has
// nothing more: Revenge's 334-byte status came back as its first 256, unreadable (2026-11-28, docs/launcher.md).
constexpr size_t kPipeRead = 4096;

// A name part no other run of ours picks: the clock's nanoseconds and a count (SDL's ticks are 0 before its init).
std::string unique_part() {
  static std::atomic<int> n{0};  // asked from several threads at once: two once had one name, and each other's answer
  return std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++n);
}

// The system's curl: Windows' own in System32 (never one a folder on PATH puts first), the usual places elsewhere.
std::string curl_path() {
#if defined(_WIN32)
  if (const char* root = std::getenv("SystemRoot")) {
    const fs::path p = fs::path(root) / "System32" / "curl.exe";
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return p.string();
  }
  return {};
#else
  for (const char* p : {"/usr/bin/curl", "/bin/curl", "/usr/local/bin/curl"}) {
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) return p;
  }
  return {};
#endif
}

}  // namespace

namespace {
std::atomic<bool> g_stop_asking{false};  // stop_asking(): the launcher closing
}

void stop_asking(bool stop) { g_stop_asking = stop; }

namespace {
#if defined(_WIN32)
const char* const kExitHandle = "rekit.exit_handle";  // start_quiet's own handle on the process
void SDLCALL close_exit_handle(void*, void* h) { CloseHandle(static_cast<HANDLE>(h)); }
#endif
}  // namespace

namespace {
std::mutex g_starting;  // create_process: one start at a time
std::atomic<int> g_start_retries{0};
}  // namespace

int start_retries() { return g_start_retries.load(); }

int keep_files_from_children() {
#if defined(_WIN32)
  return 0;
#else
#if defined(__APPLE__)
  const char* const listing = "/dev/fd";
#else
  const char* const listing = "/proc/self/fd";
#endif
  std::vector<int> open;
  if (DIR* d = opendir(listing)) {
    const int own = dirfd(d);
    while (const dirent* e = readdir(d)) {
      char* end = nullptr;
      const long fd = std::strtol(e->d_name, &end, 10);
      if (end != e->d_name && *end == '\0' && fd > 2 && fd != own) open.push_back(static_cast<int>(fd));
    }
    closedir(d);
  }
  int marked = 0;
  for (const int fd : open) {
    const int flags = fcntl(fd, F_GETFD);
    if (flags >= 0 && !(flags & FD_CLOEXEC) && fcntl(fd, F_SETFD, flags | FD_CLOEXEC) == 0) ++marked;
  }
  return marked;
#endif
}

SDL_Process* create_process(SDL_PropertiesID props) {
  for (int tries = 1;; ++tries) {
    SDL_Process* p = nullptr;
    {
      std::lock_guard<std::mutex> one(g_starting);
      keep_files_from_children();
      p = rekit::sdl::create_process(props);  // on Windows the child inherits none of the launcher's files
    }
#if defined(_WIN32)
    return p;
#else
    if (p || tries == 4 || std::strncmp(SDL_GetError(), "posix_spawn() failed", 20) != 0) return p;
    ++g_start_retries;
    std::printf(REKIT_LOG "launcher: a program did not start (%s): tried again\n", SDL_GetError());
    SDL_Delay(static_cast<Uint32>(10 * tries));
#endif
  }
}

SDL_Process* start_quiet(SDL_PropertiesID props) {
#if defined(_WIN32)
  SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);  // CREATE_NO_WINDOW
#endif
  SDL_Process* p = create_process(props);
#if defined(_WIN32)
  if (p) {
    const SDL_PropertiesID pp = SDL_GetProcessProperties(p);
    const DWORD pid = static_cast<DWORD>(SDL_GetNumberProperty(pp, SDL_PROP_PROCESS_PID_NUMBER, 0));
    if (HANDLE h = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr)
      SDL_SetPointerPropertyWithCleanup(pp, kExitHandle, h, close_exit_handle, nullptr);
  }
#endif
  return p;
}

bool wait_quiet(SDL_Process* p, bool block, int* code) {
  int c = -1;
  if (!SDL_WaitProcess(p, block, &c)) return false;
#if defined(_WIN32)
  DWORD rc = 0;
  const HANDLE h = static_cast<HANDLE>(SDL_GetPointerProperty(SDL_GetProcessProperties(p), kExitHandle, nullptr));
  c = h && GetExitCodeProcess(h, &rc) ? static_cast<int>(rc) : -1;
#endif
  if (code) *code = c;
  return true;
}

bool live_check() {
  const char* v = sdlfe::family::env("LIVE_CHECK");
  return v && std::string(v) == "1";
}

namespace {
// curl's exit 23, "Failure writing output": the same words for a full disk and a file it can't write. Told apart by the
// room left where `file` goes (BT-176): under 1 MB, or less than `needs`. curl's own words and a ")" follow it.
std::string write_failure(const fs::path& file, uint64_t needs) {
  std::error_code ec;
  const uint64_t left = rekit::free_space(file.parent_path(), ec);
  const bool full = !ec && left < std::max<uint64_t>(needs, 1u << 20);
  return full ? "no space left on the disk for it (" : "its file could not be written (";
}
}  // namespace

bool curl_get(const std::string& url, int seconds, std::string* out, std::string* error, bool allow_file, bool fresh,
              const std::atomic<bool>* stop, uint64_t most) {
  out->clear();
  if (g_stop_asking) return *error = "not asked: the launcher is closing", false;
  if (stop && *stop) return *error = "not waited for", false;
  const std::string curl = curl_path();
  if (curl.empty()) return *error = "this computer has no curl to ask for releases with", false;
  const bool file = url.rfind("file://", 0) == 0;
  if (file && !allow_file) return *error = "not an https address", false;
  // MW3_DOWNLOAD_LOCAL_HTTP (checks): plain http to this computer only, a stand-in server (curl_download's rule).
  const bool local = sdlfe::family::sdl_env("DOWNLOAD_LOCAL_HTTP") && url.rfind("http://127.0.0.1:", 0) == 0;
  std::error_code ec;
  const fs::path body = fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "answer-" + unique_part() + ".json");
  const std::string limit = std::to_string(seconds);
  std::vector<std::string> args = {curl, "--silent", "--show-error", "--fail", "--location", "--max-time", limit,
                                   "--proto", file ? "=file" : local ? "=http" : "=https", "--proto-redir", "=https",
                                   "--header", "Accept: application/vnd.github+json", "--user-agent", user_agent()};
  if (fresh) args.insert(args.end(), {"--header", "Cache-Control: no-cache", "--header", "Pragma: no-cache"});
  args.insert(args.end(), {"--output", body.string(), url});
  if (const char* to = sdlfe::family::env("CURL_ARGS_TO"))  // checks: the arguments written, a line each
    if (std::ofstream f(to, std::ios::app); f)
      for (const std::string& a : args) f << a << "\n";
  std::vector<const char*> argv;
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);  // curl's reason
  SDL_Process* p = start_quiet(props);
  SDL_DestroyProperties(props);
  if (!p) return *error = std::string("curl could not be started (") + SDL_GetError() + ")", false;
  // Its few lines read as they come (a full pipe would stall it), until it ends or our own limit passes.
  std::string said;
  int code = -1;
  bool ended = false;
  const Uint64 until = SDL_GetTicks() + static_cast<Uint64>(seconds + 5) * 1000;
  SDL_IOStream* io = SDL_GetProcessOutput(p);
  const auto too_much = [&] { return most && fs::file_size(body, ec) > most && !ec; };
  while (!(ended = wait_quiet(p, false, &code)) && SDL_GetTicks() < until && !g_stop_asking && !(stop && *stop) && !too_much()) {
    char buf[kPipeRead];
    if (io) {
      const size_t n = SDL_ReadIO(io, buf, sizeof buf);
      said.append(buf, n);
      if (n == 0) SDL_Delay(20);
    } else {
      SDL_Delay(20);
    }
  }
  if (!ended) {  // past our limit, or the launcher closing: curl stopped, never waited out
    SDL_KillProcess(p, true);
    wait_quiet(p, true, &code);
    SDL_DestroyProcess(p);
    const bool large = too_much();
    fs::remove(body, ec);
    return *error = g_stop_asking ? "stopped: the launcher is closing" : stop && *stop ? "not waited for" : large ? "larger than it should be" : "the server did not answer in time", false;
  }
  if (io)
    for (char buf[kPipeRead]; const size_t n = SDL_ReadIO(io, buf, sizeof buf);) said.append(buf, n);
  SDL_DestroyProcess(p);
  if (too_much()) return fs::remove(body, ec), *error = "larger than it should be", false;
  {
    std::ifstream f(body, std::ios::binary);
    out->assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }
  const std::string unwritten = code == 23 ? write_failure(body, 0) : "";  // before the file goes: its room is not free yet
  fs::remove(body, ec);
  if (code != 0) {
    while (!said.empty() && (said.back() == '\n' || said.back() == '\r')) said.pop_back();
    if (said.rfind("curl: ", 0) == 0) said.erase(0, 6);
    if (const size_t paren = said.find(") "); said.rfind("(", 0) == 0 && paren != std::string::npos) said.erase(0, paren + 2);
    out->clear();
    if (code == 23) said = unwritten + said + ")";
    return *error = said.empty() ? "curl stopped (" + std::to_string(code) + ")" : said, false;
  }
  return true;
}

bool curl_get_pages(const std::string& url, int seconds, uint64_t most, const std::atomic<bool>* stop, std::string* out, std::string* error) {
  const bool got = curl_get(url, seconds, out, error, false, false, stop, most);
  SDL_CleanupTLS();
  return got;
}

bool curl_download(const std::string& url, const std::string& to, uint64_t size, const DownloadFn& progress,
                   std::string* error, bool* cancelled, bool allow_file, const std::string& kept) {
  *cancelled = false;
  const std::string curl = curl_path();
  if (curl.empty()) return *error = "this computer has no curl to download with", false;
  const bool file = url.rfind("file://", 0) == 0;
  if (file && !allow_file) return *error = "not an https address", false;
  // MW3_DOWNLOAD_LOCAL_HTTP (checks): plain http to this computer only, a stand-in server that drops the connection.
  const bool local = sdlfe::family::sdl_env("DOWNLOAD_LOCAL_HTTP") && url.rfind("http://127.0.0.1:", 0) == 0;
  std::error_code ec;
  const std::string part = kept.empty() ? to + ".part" : kept;
  const auto drop = [&] { if (kept.empty()) fs::remove(part, ec); };
  drop();
  const auto got_bytes = [&]() { return fs::exists(part, ec) ? static_cast<uint64_t>(fs::file_size(part, ec)) : uint64_t{0}; };
  const auto stop = [&]() {  // a cancel, or the launcher closing
    return g_stop_asking || (progress && !progress(size ? std::min(1.0, static_cast<double>(got_bytes()) / static_cast<double>(size)) : 0.0, got_bytes(), false));
  };
  // One curl run, from the part's end when `resume` (curl's --continue-at -): its exit code, -2 for a cancel.
  const auto attempt = [&](bool resume, std::string* said) {
    std::vector<std::string> args = {curl, "--silent", "--show-error", "--fail", "--location", "--connect-timeout",
                                     std::to_string(settings::whole(settings::kConnectSeconds)), "--speed-limit",
                                     std::to_string(settings::whole(settings::kSlowBytesPerSecond)), "--speed-time",
                                     std::to_string(settings::whole(settings::kSlowSeconds)), "--proto", file ? "=file" : local ? "=http" : "=https",
                                     "--proto-redir", "=https", "--user-agent", sdlfe::family::get().user_agent, "--output", part};
    if (resume) args.push_back("--continue-at"), args.push_back("-");
    args.push_back(url);
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_Process* p = start_quiet(props);
    SDL_DestroyProperties(props);
    if (!p) return *said = std::string("curl could not be started (") + SDL_GetError() + ")", -1;
    int code = -1;
    SDL_IOStream* io = SDL_GetProcessOutput(p);
    for (;;) {  // the bar (and a cancel) asked before each wait, so even a quick copy can be stopped
      if (stop()) {
        SDL_KillProcess(p, true);
        wait_quiet(p, true, &code);
        SDL_DestroyProcess(p);
        return -2;
      }
      if (wait_quiet(p, false, &code)) break;
      char buf[kPipeRead];
      const size_t n = io ? SDL_ReadIO(io, buf, sizeof buf) : 0;
      said->append(buf, n);
      if (n == 0) SDL_Delay(50);
    }
    if (io)
      for (char buf[kPipeRead]; const size_t n = SDL_ReadIO(io, buf, sizeof buf);) said->append(buf, n);
    SDL_DestroyProcess(p);
    return code;
  };
  // A dropped connection (2026-11-27): tried again after 5 s from where the part ends, while each try gets further
  // (at most 5, the first retry always); a server that will not resume (curl 33, or HTTP 416) starts it over once.
  // Whatever arrives is still checked whole by the caller (size, SHA-256), so a resume never installs a bad file.
  std::string said;
  int code = -1;
  bool resume = got_bytes() > 0, restarted = false;
  uint64_t before = 0;
  for (int tries = 1;; ++tries) {
    if (tries == 1 && resume && got_bytes() == size) { code = 0; break; }  // stopped between its last byte and its check
    said.clear();
    code = attempt(resume, &said);
    if (code == -2) return drop(), *cancelled = true, *error = "canceled", false;
    const bool came_short = code == 0 && size > 0 && got_bytes() < size;  // whatever curl said: as its partial file
    if (code == 0 && !came_short) break;
    if (code == -1 || file) break;
    if (came_short) code = 18;
    const bool no_resume = code == 33 || (code == 22 && said.find("416") != std::string::npos);
    const bool dropped = code == 6 || code == 7 || code == 18 || code == 28 || code == 35 || code == 52 || code == 55 || code == 56;
    if (resume && no_resume && !restarted) {  // the server will not continue it: once more from the start
      restarted = true, resume = false, fs::remove(part, ec);
      std::printf(REKIT_LOG "launcher: download: %s will not resume; starting it over\n", url.c_str());
      continue;
    }
    const uint64_t now = got_bytes();
    if (!dropped || tries >= 5 || (tries > 1 && now <= before)) {
      if (came_short) code = 0;  // kept: the caller says how short (its size check)
      break;
    }
    before = now, resume = now > 0;
    std::printf(REKIT_LOG "launcher: download: %s stopped at %llu bytes (curl %d); trying again in 5 s\n", url.c_str(),
                static_cast<unsigned long long>(now), code);
    for (int w = 0; w < 50; ++w) {  // 5 s, a cancel still heard
      if (stop()) return drop(), *cancelled = true, *error = "canceled", false;
      SDL_Delay(100);
    }
  }
  if (code != 0) {
    const uint64_t came = got_bytes();
    while (!said.empty() && (said.back() == '\n' || said.back() == '\r')) said.pop_back();
    if (said.rfind("curl: ", 0) == 0) said.erase(0, 6);
    if (const size_t paren = said.find(") "); said.rfind("(", 0) == 0 && paren != std::string::npos) said.erase(0, paren + 2);
    if (code == 23) said = write_failure(part, size > came ? size - came : 0) + said + ")";  // before the part goes: its room is not free yet
    if (code == 23) fs::remove(part, ec);
    drop();
    return *error = said.empty() ? "curl stopped (" + std::to_string(code) + ")" : said, false;
  }
  std::error_code gone;
  fs::remove(to, ec);
  fs::rename(part, to, ec);
  if (ec && !kept.empty()) fs::copy_file(part, to, fs::copy_options::overwrite_existing, ec), fs::remove(ec ? to : part, gone);  // another disk's
  if (ec) {
    drop();
    return *error = "its file could not be written (" + ec.message() + ")", false;
  }
  return true;
}

namespace {
// An address's host for the log: "github.com" from "https://github.com/...", "file" for a fixture.
std::string host_of(const std::string& url) {
  if (url.rfind("file://", 0) == 0) return "file";
  const size_t at = url.find("://");
  if (at == std::string::npos) return url;
  const size_t end = url.find('/', at + 3);
  return url.substr(at + 3, end == std::string::npos ? std::string::npos : end - at - 3);
}
}  // namespace

std::string fetched_words(const Fetched& f, const std::string& name) {
  static const char* const kWhy[] = {"ok", "canceled", "no SHA256SUMS", "SHA256SUMS not fetched", "no SHA256SUMS line",
                                     "stopped", "does not match its sum", "SHA256SUMS not trusted"};  // its sum: SHA256SUMS' or the signed catalog's (BT-97)
  std::printf(REKIT_LOG "launcher: download of %s: %s%s%s\n", name.c_str(), kWhy[f.why], f.error.empty() ? "" : ": ", f.error.c_str());
  switch (f.why) {
    case Fetched::kCancelled: return "The download was canceled. Nothing was installed.";
    case Fetched::kMismatch: return "The download arrived damaged, so nothing was installed. Try again.";
    case Fetched::kSumsFailed:
    case Fetched::kStopped: return failure_words(f.error) + ". Nothing was installed.";
    default: return "This release can't be checked, so nothing was downloaded. Try again later.";
  }
}

bool says_full(const std::string& detail) {
  std::string d;
  for (char c : detail) d += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (const char* w : {"no space", "space left", "free space", "disk full", "enospc"})
    if (d.find(w) != std::string::npos) return true;
  return false;
}

std::string failure_words(const std::string& detail) {
  std::string d;
  for (char c : detail) d += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  auto has = [&](const char* w) { return d.find(w) != std::string::npos; };
  if (says_full(d)) return "There is no room for it on the disk";
  if (has("could not be written") || has("permission") || has("denied") || has("read-only")) return "Its folder can't be written";
  // Ours alone, never curl's words: a site's certificate for another name says "matches" too (BT-176).
  if (has("does not match its sha-256") || has("bytes, not") || has("damaged") || has("checksum")) return "The file arrived damaged";
  if (has("cancel")) return "It was canceled";
  return "It can't be downloaded right now (check the internet connection)";
}

std::string exit_words(int code) {
  if (code > 0 && code < 256) return "closed with an error";  // its own exit(N): what it said is in its log
  switch (static_cast<unsigned>(code)) {
    case 0xC0000135u:  // a DLL not found
    case 0xC000007Bu:  // not a program for this computer (a 32-bit DLL)
      return "is missing a file it needs; reinstalling it may help";
    default:  // 0xC0000005 (a crash), 0xC0000409, 0xC00000FD, a signal: the same to a player
      return "stopped unexpectedly";
  }
}

namespace {
// The part kept in `keep` for the file `is` (its sum and size): true when there is one to go on with. One of another
// file, or of more bytes than it has, goes with the folder's rest. One still growing (a crashed launcher's curl goes on
// by itself) is waited for, so that two never write it at once.
bool take_kept(const std::string& keep, const std::string& part, const std::string& is, uint64_t size, const DownloadFn& progress) {
  std::error_code ec;
  const std::string note = part + ".txt";
  std::string line;
  if (std::ifstream f(note, std::ios::binary); f) std::getline(f, line);
  const auto bytes = [&] { return fs::exists(part, ec) ? static_cast<uint64_t>(fs::file_size(part, ec)) : uint64_t{0}; };
  if (line == is && bytes() > 0) {
    for (uint64_t last = bytes(), now = 0;; last = now) {
      for (int i = 0; i < 10; ++i) {
        if (g_stop_asking || (progress && !progress(size ? std::min(1.0, static_cast<double>(last) / static_cast<double>(size)) : 0.0, last, false))) return true;
        SDL_Delay(100);
      }
      if ((now = bytes()) == last) break;
    }
    if (!size || bytes() <= size) {
      std::printf(REKIT_LOG "launcher: download: going on from the %llu bytes kept\n", static_cast<unsigned long long>(bytes()));
      return true;
    }
  }
  fs::remove_all(keep, ec);
  fs::create_directories(keep, ec);
  std::ofstream(note, std::ios::binary | std::ios::trunc) << is << "\n";
  return false;
}
}  // namespace

Fetched download_checked(const upgrades::update::Release& r, const std::string& name, const std::string& path,
                         const DownloadFn& progress, bool allow_file, const char* log, const std::string& keep) {
  namespace u = upgrades::update;
  std::vector<const std::vector<u::Asset>*> homes = {&r.assets};
  std::vector<bool> unsigned_ok = {r.unsigned_sums};
  for (size_t i = 0; i < r.other_homes.size(); ++i)
    homes.push_back(&r.other_homes[i]), unsigned_ok.push_back(i < r.other_unsigned_sums.size() && r.other_unsigned_sums[i]);
  const auto find = [](const std::vector<u::Asset>& assets, const std::string& n) -> const u::Asset* {
    for (const u::Asset& a : assets)
      if (a.name == n && !a.url.empty()) return &a;
    return nullptr;
  };
  // Each home's SHA256SUMS line for `name`, asked once and only when needed (why: what stopped it).
  struct Line {
    bool asked = false;
    Fetched::Why why = Fetched::kOk;
    std::string line, error;
  };
  std::vector<Line> lines(homes.size());
  const auto line_of = [&](size_t k) -> Line& {
    Line& l = lines[k];
    if (l.asked) return l;
    l.asked = true;
    if (const u::Asset* f = find(*homes[k], name); f && !f->sha256.empty()) {  // the signed catalog's sum (BT-97)
      l.line = f->sha256;
      return l;
    }
    const u::Asset* sums = find(*homes[k], "SHA256SUMS");
    std::string list;
    if (!sums) l.why = Fetched::kNoSums;
    else if (!curl_get(sums->url, sdlfe::settings::whole(sdlfe::settings::kSumsSeconds), &list, &l.error, allow_file)) l.why = Fetched::kSumsFailed;
    else if ((l.line = u::sums_line(list, name)).empty()) l.why = Fetched::kNoLine;
    if (!l.line.empty()) {  // signed (SHA256SUMS.sig, any home), or unsigned from a home sources.json allows that of
      const u::Asset* sig = find(*homes[k], "SHA256SUMS.sig");
      std::string sig_text, sig_error;
      const bool signed_ok = sig && curl_get(sig->url, sdlfe::settings::whole(sdlfe::settings::kSumsSigSeconds), &sig_text, &sig_error, allow_file) && !rekit::signed_by(list, sig_text, u::signing_keys()).empty();
      if (!signed_ok && !unsigned_ok[k]) {
        l.why = Fetched::kUnsigned, l.line.clear();
        l.error = sig ? "its SHA256SUMS.sig does not check against the launcher's keys" : "its SHA256SUMS is not signed";
        std::printf(REKIT_LOG "launcher: %s: %s from %s: %s\n", log, name.c_str(), host_of(sums->url).c_str(), l.error.c_str());
      } else if (!signed_ok) {
        std::printf(REKIT_LOG "launcher: %s: %s's SHA256SUMS from %s: unsigned, taken (a home sources.json allows that of)\n", log, name.c_str(), host_of(sums->url).c_str());
      }
    }
    return l;
  };
  std::error_code ec;
  Fetched first;
  bool failed_once = false;
  const auto fail = [&](const Fetched& f, size_t k, const std::string& what) {
    std::printf(REKIT_LOG "launcher: %s: %s from %s: %s%s\n", log, name.c_str(), host_of(find(*homes[k], name)->url).c_str(), what.c_str(),
                k + 1 < homes.size() ? "; trying the next home" : "");
    if (!failed_once) first = f, failed_once = true;
  };
  for (size_t k = 0; k < homes.size(); ++k) {
    const u::Asset* file = find(*homes[k], name);
    if (!file) continue;
    // This home's line, else the others' when every one that has one agrees.
    Fetched f;
    std::string want = line_of(k).line;
    if (want.empty()) {
      f.why = lines[k].why, f.error = lines[k].error;
      std::string agreed;
      bool clash = false;
      for (size_t j = 0; j < homes.size(); ++j) {
        if (j == k) continue;
        const std::string& o = line_of(j).line;
        if (o.empty()) continue;
        if (!agreed.empty() && o != agreed) clash = true;
        agreed = o;
      }
      if (agreed.empty() || clash) {
        fail(f, k, clash ? "the other homes' SHA256SUMS disagree" : "no SHA256SUMS line for it");
        continue;
      }
      want = agreed;
    }
    std::string error;
    bool cancelled = false;
    const std::string part = keep.empty() ? "" : (fs::path(keep) / (name + ".part")).string();
    const bool resumed = !part.empty() && take_kept(keep, part, want + " " + std::to_string(file->size), file->size, progress);
    // Not its file after going on with a kept part: this home once more, from its start (none is kept now).
    const auto again = [&](const std::string& is) {
      if (resumed) std::printf(REKIT_LOG "launcher: %s: %s, gone on with from what was kept, is %s, not %s: got again from its start\n", log, name.c_str(), is.c_str(), want.c_str()), --k;
      return resumed;
    };
    if (!curl_download(file->url, path, file->size, progress, &error, &cancelled, allow_file, part)) {
      if (cancelled) {
        Fetched c;
        c.why = Fetched::kCancelled;
        return c;
      }
      f.why = Fetched::kStopped, f.error = error;
      fail(f, k, "the download stopped: " + error);
      continue;
    }
    if (progress && !progress(1.0, file->size, true)) {  // its bytes in: checked next (a cancel here keeps nothing but `keep`'s)
      if (!part.empty()) fs::rename(path, part, ec);
      fs::remove(path, ec);
      Fetched c;
      c.why = Fetched::kCancelled;
      return c;
    }
    if (const uint64_t came = fs::file_size(path, ec); !r.next.empty() && (ec || came != file->size)) {  // BT-206: its size too
      fs::remove(path, ec);
      if (again(std::to_string(came) + " bytes")) continue;
      f.why = Fetched::kMismatch, f.want = want;
      fail(f, k, "it has " + std::to_string(came) + " bytes, the signed catalog says " + std::to_string(file->size));
      continue;
    }
    const std::string got = rekit::sha256_path_hex(fs::path(path));  // made by path.string(): back the same way, as curl wrote it
    if (got != want) {
      fs::remove(path, ec);
      if (again(got)) continue;
      f.why = Fetched::kMismatch, f.want = want, f.got = got;
      fail(f, k, "it is " + got + (file->sha256.empty() ? ", SHA256SUMS says " : ", the signed catalog says ") + want);
      continue;
    }
    if (k > 0) std::printf(REKIT_LOG "launcher: %s: %s downloaded from %s\n", log, name.c_str(), host_of(file->url).c_str());
    Fetched ok;
    ok.why = Fetched::kOk, ok.sha256 = got, ok.github = k == 0 && r.first_home;
    return ok;
  }
  fs::remove(path, ec);
  return first;
}

namespace {
std::mutex g_next_mutex;
bool g_next_known = false;
std::string g_next_id;
const char* const kWithdrawn = "This version was taken back, so nothing was installed.";
}  // namespace

void note_next(const std::string& id) {
  std::lock_guard<std::mutex> lock(g_next_mutex);
  g_next_known = true, g_next_id = id;
}

bool next_withdrawn(const upgrades::update::Release& r) {
  std::lock_guard<std::mutex> lock(g_next_mutex);
  return !r.next.empty() && g_next_known && g_next_id != r.next;
}

std::string too_old_said(const std::string& dir, const upgrades::update::Verdict& v, bool asked) {
  if (asked) return v.too_old.substr(0, v.too_old.find(" You keep "));  // after "Everything is up to date."
  if (v.too_old.empty() || dir.empty()) return {};
  const fs::path p = fs::u8path(dir) / "launcher-too-old.txt";
  const std::string said = v.too_old.substr(0, v.too_old.find(" needs "));  // the version, not the system's own
  std::string line;
  if (std::ifstream f(p, std::ios::binary); std::getline(f, line) && line == said) return {};
  std::ofstream(p, std::ios::binary | std::ios::trunc) << said << "\n";
  return v.too_old;
}

namespace {
#if defined(_WIN32)
std::string portable_dir();
#else
std::string running_package();
#endif
bool is_our_app(const fs::path& app);
fs::path keep_folder(const std::string& data) { return fs::u8path(data) / "launcher-download"; }

// Which disk a folder is on; one not there yet: its nearest one's.
std::string disk_of(fs::path* at) {
  std::error_code ec;
  while (!fs::exists(*at, ec) && at->has_parent_path() && at->parent_path() != *at) *at = at->parent_path();
#if defined(_WIN32)
  std::string root = fs::absolute(*at, ec).root_name().u8string();
  for (char& c : root) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return root;
#else
  struct stat st {};
  return ::stat(at->c_str(), &st) == 0 ? std::to_string(st.st_dev) : std::string();
#endif
}

// What the launcher's folder gets beside its old copy: the installed size, as the catalog says or as far as a package grows.
uint64_t installed_size(const upgrades::update::Asset& a) {
  if (a.unpacked) return a.unpacked;
  return fs::path(a.name).extension() == ".AppImage" ? a.size : a.size * 3;
}

fs::path target_folder() {
#if defined(_WIN32)
  return fs::u8path(portable_dir());
#else
  return fs::path(running_package()).parent_path();
#endif
}

std::mutex g_small_mutex;
std::map<std::string, bool> g_small_fits;  // by tag and `keeps`: whether this copy's list is that one; false once it went wrong
std::string fits_key(const upgrades::update::Release& r, const upgrades::update::Asset& whole) { return r.tag + " " + whole.small_file.keeps; }
std::string g_small_setup, g_small_tag;  // the small Setup downloaded last: its path, its release
bool is_small_setup(const std::string& path) {
  std::lock_guard<std::mutex> lock(g_small_mutex);
  return !path.empty() && path == g_small_setup;
}
void set_small_setup(const std::string& path, const std::string& tag) {
  std::lock_guard<std::mutex> lock(g_small_mutex);
  g_small_setup = path, g_small_tag = tag;
}

// This copy, as a small package needs it. MW3_UPDATE_FILES (checks): where an AppImage's program is.
small_update::Copy own_copy() {
#if defined(_WIN32)
  if (portable_copy()) return {small_update::Kind::kFolder, fs::u8path(portable_dir()), {}};
  return {registered_scope() ? small_update::Kind::kSetup : small_update::Kind::kNone, fs::u8path(portable_dir()), {}};
#else
  if (portable_copy()) return {small_update::Kind::kFolder, fs::u8path(sdlfe::family::env("UPDATE_PORTABLE")), {}};  // checks
  const fs::path package = running_package();
#if defined(__APPLE__)
  return {is_our_app(package) ? small_update::Kind::kApp : small_update::Kind::kNone, package, package};
#else
  const char* given = sdlfe::family::env("UPDATE_FILES");
  const char* base = given ? given : SDL_GetBasePath();
  return {package.extension() == ".AppImage" && base ? small_update::Kind::kAppImage : small_update::Kind::kNone, base ? base : "", package};
#endif
#endif
}

bool small_started(const std::string& data, const std::string& tag, const fs::path& target) {
  std::ifstream f(fs::u8path(data) / kSmallStarted, std::ios::binary);
  std::string t, at;
  std::error_code ec;
  return !data.empty() && std::getline(f, t) && std::getline(f, at) && t == tag && (fs::equivalent(fs::u8path(at), target, ec) || fs::u8path(at) == target);
}
[[maybe_unused]] void note_small_started(const std::string& data, const std::string& tag, const std::string& target) {
  if (!data.empty()) std::ofstream(fs::u8path(data) / kSmallStarted, std::ios::binary | std::ios::trunc) << tag << "\n" << target << "\n";
}

// The small package's file for `whole`, when this copy looks fit for it; its files are read only as it is downloaded.
// `data`: where it is noted that a small Setup was started for this release already (kSmallStarted).
const upgrades::update::Asset* small_for(const upgrades::update::Release& r, const upgrades::update::Asset& whole, const std::string& data) {
  if (r.next.empty() || whole.small_file.name.empty() || whole.sha256.empty()) return nullptr;
  const auto f = std::find_if(r.assets.begin(), r.assets.end(), [&](const upgrades::update::Asset& a) { return a.name == whole.small_file.name; });
  if (f == r.assets.end() || f->sha256.empty() || !f->size || f->size >= whole.size) return nullptr;
  std::lock_guard<std::mutex> lock(g_small_mutex);
  auto fits = g_small_fits.find(fits_key(r, whole));
  if (fits == g_small_fits.end()) {
    small_update::List list;
    const small_update::Copy copy = own_copy();
    const bool before = small_started(data, r.tag, copy.files);
    if (before) std::printf(REKIT_LOG "launcher: update: %s's small Setup was started before and it isn't in: the whole one now\n", r.tag.c_str());
    fits = g_small_fits.emplace(fits_key(r, whole), !before && small_update::list_of(copy, whole.small_file.keeps, &list)).first;
  }
  return fits->second ? &*f : nullptr;
}

// A download done with: the file, or what a join made.
void drop_download(const fs::path& p) {
  std::error_code ec;
  if (p.parent_path().filename() == small_update::kJoined) small_update::clear_joined(p.parent_path().parent_path());
  else fs::remove(p, ec);
}
}  // namespace

uint64_t self_size(const upgrades::update::Release& r, const std::string& data) {
  const upgrades::update::Asset* a = self_asset(r);
  if (!a) return 0;
  const upgrades::update::Asset* s = small_for(r, *a, data);
  return s ? s->size : a->size;
}

void forget_download(const std::string& data) {
  std::error_code ec;
  if (!data.empty()) fs::remove_all(keep_folder(data), ec);  // ours alone
}

namespace {
struct Held {
  Wants asked, left;  // left: yet to be written
};
std::recursive_mutex g_rooms_m;
std::map<const Room*, Held> g_rooms;
}  // namespace

Room::~Room() { wrote_all(); }

std::string Room::take(const Wants& wants, const std::string& what) {
  std::lock_guard<std::recursive_mutex> l(g_rooms_m);  // looked at and held in one
  g_rooms.erase(this);
  std::string no = no_room(wants, what);
  if (no.empty()) g_rooms[this] = {wants, wants};
  return no;
}

void Room::wrote(size_t want, uint64_t bytes) {
  std::lock_guard<std::recursive_mutex> l(g_rooms_m);
  const auto r = g_rooms.find(this);
  if (r == g_rooms.end() || want >= r->second.left.size()) return;
  const uint64_t all = r->second.asked[want].second;
  r->second.left[want].second = all - std::min(all, bytes);
}

void Room::wrote_all() {
  std::lock_guard<std::recursive_mutex> l(g_rooms_m);
  g_rooms.erase(this);
}

std::string no_room(const Wants& wants, const std::string& what) {
  struct Disk {
    std::string key;
    fs::path at;
    uint64_t bytes, others = 0;
  };
  std::vector<Disk> disks;
  for (const auto& [folder, bytes] : wants) {
    fs::path at = folder;
    const std::string key = disk_of(&at);
    const auto d = std::find_if(disks.begin(), disks.end(), [&](const Disk& x) { return x.key == key; });
    if (d == disks.end()) disks.push_back({key, folder, bytes});
    else d->bytes += bytes;
  }
  {
    std::lock_guard<std::recursive_mutex> l(g_rooms_m);
    for (const auto& [room, held] : g_rooms)
      for (const auto& [folder, bytes] : held.left) {
        fs::path at = folder;
        const std::string key = disk_of(&at);
        for (Disk& d : disks)
          if (d.key == key) d.others += bytes;
      }
  }
  for (Disk& d : disks) {
    fs::path at = d.at;
    disk_of(&at);
    std::error_code ec;
    const char* const said = sdlfe::family::env("FREE_SPACE");
    const uint64_t left = said ? std::strtoull(said, nullptr, 10) : rekit::free_space(at, ec), needs = d.bytes + rekit::space_spare();
    if (ec || left >= needs + d.others) continue;
    using upgrades::update::size_words;
#if defined(_WIN32)
    const std::string where = "drive " + d.key;
#else
    std::string where = "your disk";
    if (auto p = d.at.begin(); std::distance(p, d.at.end()) > 2 && *++p == "Volumes") where = "the disk " + (++p)->string();  // the Mac's others
#endif
    std::printf(REKIT_LOG "launcher: update: no room: %s: %llu bytes wanted, %llu free, %llu of them for other downloads\n", d.at.string().c_str(),
                static_cast<unsigned long long>(needs), static_cast<unsigned long long>(left), static_cast<unsigned long long>(d.others));
    return "There isn't enough free space for " + what + ". It needs " + size_words(needs) + " on " + where + ", which has " + size_words(left) + " free" +
           (d.others ? ", and another download needs " + size_words(d.others) + " of that." : ".");
  }
  return {};
}

namespace {
// The small package got and joined. Neither ok nor cancelled: `detail` says why, and the whole one is to come.
Downloaded download_small(const upgrades::update::Release& r, const upgrades::update::Asset& whole, const upgrades::update::Asset& file, const std::string& dir,
                          const DownloadFn& asked, const std::string& data) {
  Downloaded d;
  std::error_code ec;
  const bool allow_file = sdlfe::family::env("UPDATE_API") != nullptr;
  const small_update::Copy copy = own_copy();
  small_update::List list;
  bool on = true;
  const small_update::Going going = [&] { return on = on && !g_stop_asking && !next_withdrawn(r) && (!asked || asked(0, 0, false)); };
  const auto stopped = [&] { return d.cancelled = true, d.detail.clear(), d.words = "The download was canceled. Nothing was installed.", d; };
  if (!small_update::list_of(copy, whole.small_file.keeps, &list)) return d.detail = "this copy has another list", d;
  d.detail = small_update::wrong_with(copy, list, going);
  if (!on) return stopped();
  if (!d.detail.empty()) return d;
  const std::string keep = data.empty() ? "" : keep_folder(data).string(), path = (fs::path(dir) / whole.name).string();
  const fs::path part = fs::path(keep) / (file.name + ".part");
  const uint64_t have = !keep.empty() && fs::exists(part, ec) ? static_cast<uint64_t>(fs::file_size(part, ec)) : 0;
  const uint64_t all = installed_size(whole), kept = small_update::bytes_of(copy, list), own = all - std::min(all, kept);
  Wants wants{{keep.empty() ? fs::path(dir) : fs::path(keep), file.size - std::min(have, file.size)}, {dir, file.size}};
  if (copy.kind == small_update::Kind::kAppImage) wants.emplace_back(dir, whole.size), wants.emplace_back(target_folder(), whole.size);
  else if (copy.kind == small_update::Kind::kApp) wants.emplace_back(dir, own), wants.emplace_back(target_folder(), all);
  else wants.emplace_back(dir, own), wants.emplace_back(target_folder(), own);
  Room room;
  if (d.detail = room.take(wants); !d.detail.empty()) return d;
  const DownloadFn progress = [&](double x, uint64_t got, bool checking) { return room.wrote(0, got - std::min(got, have)), !next_withdrawn(r) && (!asked || asked(x, got, checking)); };
  const Fetched f = download_checked(r, file.name, path, progress, allow_file, "update download", keep);
  if (f.why == Fetched::kCancelled || next_withdrawn(r)) return fs::remove(path, ec), stopped();
  if (f.why == Fetched::kOk || f.why == Fetched::kMismatch) forget_download(data);
  if (f.why != Fetched::kOk) return d.detail = f.why == Fetched::kMismatch ? "it is not the file the signed catalog names" : fetched_words(f, file.name) + " " + f.error, d;
  const small_update::Going checking = [&] { return on = on && !g_stop_asking && progress(1.0, file.size, true); };
  d.detail = small_update::join(copy, list, whole, path, dir, checking, &d.path);
  if (d.detail.empty() && copy.kind == small_update::Kind::kSetup) set_small_setup(d.path, r.tag);
  if (d.detail.empty() && checking()) return d.ok = true, d.github = f.github, d.words = "Downloaded and checked: " + whole.name + ".", d;
  drop_download(d.path), fs::remove(path, ec), d.path.clear();
  return on ? d : stopped();
}
}  // namespace

Downloaded download_update(const upgrades::update::Release& r, const std::string& dir, const DownloadFn& asked, const std::string& data) {
  namespace u = upgrades::update;
  Downloaded d;
  const bool allow_file = sdlfe::family::env("UPDATE_API") != nullptr;  // checks: a fixture's file:// assets
  const u::Platform platform = u::this_platform();
  const u::Asset* package = self_asset(r);  // a portable copy's zip, else the platform's own
  if (!package)
    return d.words = std::string("This release has no ") + (portable_copy() ? "Windows zip" : u::platform_package_words(platform)) + " to download.", d;
  std::error_code ec;
  fs::create_directories(dir, ec);
  set_small_setup("", "");
  if (const u::Asset* file = small_for(r, *package, data)) {
    Downloaded s = download_small(r, *package, *file, dir, asked, data);
    if (next_withdrawn(r)) return drop_download(s.path), forget_download(data), d.words = kWithdrawn, d;
    if (s.ok || s.cancelled) return s;
    std::printf(REKIT_LOG "launcher: update: %s left: %s: %s instead\n", file->name.c_str(), s.detail.c_str(), package->name.c_str());
    std::lock_guard<std::mutex> lock(g_small_mutex);
    g_small_fits[fits_key(r, *package)] = false;
  }
  const std::string path = (fs::path(dir) / package->name).string();
  const std::string keep = data.empty() ? "" : keep_folder(data).string();
  Room room;
  uint64_t kept = 0;
  if (package->size) {
    const fs::path part = fs::path(keep) / (package->name + ".part");
    const uint64_t have = !keep.empty() && fs::exists(part, ec) ? static_cast<uint64_t>(fs::file_size(part, ec)) : 0;
    fs::path first = fs::path(keep.empty() ? dir : keep), then = fs::path(dir);
    kept = have;
    Wants wants{{first, package->size - std::min(have, package->size)}};
    if (disk_of(&first) != disk_of(&then)) wants.emplace_back(dir, package->size);
    if (const fs::path target = target_folder(); !target.empty()) wants.emplace_back(target, installed_size(*package));
    if (d.words = room.take(wants); !d.words.empty()) return d;
  }
  const DownloadFn progress = [&](double x, uint64_t got, bool checking) { return room.wrote(0, got - std::min(got, kept)), !next_withdrawn(r) && (!asked || asked(x, got, checking)); };
  const Fetched f = download_checked(r, package->name, path, progress, allow_file, "update download", keep);
  if (next_withdrawn(r)) return fs::remove(path, ec), forget_download(data), d.words = kWithdrawn, d;
  if (f.why == Fetched::kOk || f.why == Fetched::kMismatch) forget_download(data);
  switch (f.why) {
    case Fetched::kOk:
      d.ok = true, d.path = path, d.github = f.github;
      d.words = "Downloaded and checked: " + package->name + ".";
      break;
    case Fetched::kCancelled: d.cancelled = true, d.words = "The download was canceled. Nothing was installed."; break;
    case Fetched::kMismatch:
      d.damaged = true;
      d.words = "The download arrived damaged, so nothing was installed. Try again; if it happens again, download it from the release's page.";
      break;
    default: d.words = fetched_words(f, package->name), d.detail = f.error; break;
  }
  return d;
}

namespace {
// A tool run to its end with its arguments as an array (hdiutil): its exit code, its output in `said`.
int run_tool(const std::vector<std::string>& args, int seconds, std::string* said, Ran* ran = nullptr, bool quits = false,
             const std::atomic<bool>* stop = nullptr, std::function<void()>* see_out = nullptr) {
  std::vector<const char*> argv;
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
  SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
  SDL_Process* p = nullptr;
  {
    const ChildEnv own(props, args.empty() ? std::string() : args.front());
    p = start_quiet(props);
  }
  SDL_DestroyProperties(props);
  if (ran) *ran = p ? Ran::kEnded : Ran::kNotStarted;
  if (!p) return -1;
  int code = -1;
  bool ended = false;
  SDL_IOStream* io = SDL_GetProcessOutput(p);
  const Uint64 until = SDL_GetTicks() + static_cast<Uint64>(seconds) * 1000;
  while (!(ended = wait_quiet(p, false, &code)) && SDL_GetTicks() < until && !(quits && g_stop_asking) && !(stop && *stop)) {
    char buf[kPipeRead];
    const size_t n = io ? SDL_ReadIO(io, buf, sizeof buf) : 0;
    said->append(buf, n);
    if (n == 0) SDL_Delay(20);
  }
  if (!ended) {  // killed, and given 5 s to go: one the system can't end never holds the launcher (BT-199)
    SDL_KillProcess(p, true);
    bool gone = false;
    for (int n = 0; n < 250 && !(gone = wait_quiet(p, false, &code)); ++n) SDL_Delay(20);
    code = -1;
    if (ran) *ran = Ran::kTimedOut;
    if (!gone && see_out) {  // its handle kept, for the caller to wait on
      *see_out = [p] {
        for (int c = 0; !g_stop_asking;) {
          if (wait_quiet(p, false, &c)) return SDL_DestroyProcess(p);
          SDL_Delay(200);
        }
      };
      return code;
    }
  }
  if (io)
    for (char buf[kPipeRead]; const size_t n = SDL_ReadIO(io, buf, sizeof buf);) said->append(buf, n);
  SDL_DestroyProcess(p);
  return code;
}

// Our running program's package: the Mac app holding this executable, Linux's $APPIMAGE; empty when not one.
std::string running_package() {
  if (const char* t = sdlfe::family::env("UPDATE_TARGET")) return t;  // checks
#if defined(__APPLE__)
  char buf[4096];
  uint32_t n = sizeof buf;
  if (_NSGetExecutablePath(buf, &n) != 0) return {};
  std::error_code ec;
  const fs::path exe = fs::weakly_canonical(fs::path(buf), ec);
  const fs::path app = exe.parent_path().parent_path().parent_path();  // X.app/Contents/MacOS/mw3launcher
  return app.extension() == ".app" ? app.string() : std::string();
#elif defined(_WIN32)
  return {};
#else
  const char* a = std::getenv("APPIMAGE");
  return a ? a : std::string();
#endif
}

bool is_our_app(const fs::path& app) {
  std::error_code ec;
  return app.extension() == ".app" && fs::is_regular_file(app / "Contents" / "MacOS" / sdlfe::family::get().program, ec);
}
// An old copy of our app taken away: what its seal doesn't name is the player's and goes to `dir`'s "kept files" (BT-193).
void take_old_app(const fs::path& old, const std::string& target, const std::string& dir) {
  std::error_code ec;
  if (dir.empty()) fs::remove_all(old, ec);
  else rekit::keep::drop_app(old, "Contents/MacOS/" + sdlfe::family::get().program, target, dir, fs::path(target).filename(), REKIT_LOG "launcher: update");
}
}  // namespace

namespace {
std::vector<std::pair<std::string, std::string>> g_appimage_vars;  // what keep_appimage_from_children took out
}  // namespace

std::string keep_appimage_from_children() {
  std::string names;
#if !defined(_WIN32)
  SDL_Environment* env = SDL_GetEnvironment();
  const char* d = SDL_GetEnvironmentVariable(env, "APPDIR");
  const std::string dir = d && *d ? d : "";
  char** all = SDL_GetEnvironmentVariables(env);
  for (char** v = all; v && *v; ++v) {
    const std::string kv = *v;
    const size_t eq = kv.find('=');
    if (eq == std::string::npos || eq == 0) continue;
    const std::string name = kv.substr(0, eq), value = kv.substr(eq + 1);
    const bool runtime = name == "APPIMAGE" || name == "APPDIR" || name == "ARGV0" || name == "OWD";
    if (!runtime && (dir.empty() || value.find(dir) == std::string::npos)) continue;
    std::string kept;  // a list's entries outside the mount (a value that is one path: a list of one)
    if (!runtime) {
      size_t at = 0;
      for (;;) {
        const size_t colon = value.find(':', at);
        const std::string e = value.substr(at, colon == std::string::npos ? std::string::npos : colon - at);
        if (!e.empty() && e != dir && e.rfind(dir + "/", 0) != 0) kept += (kept.empty() ? "" : ":") + e;
        if (colon == std::string::npos) break;
        at = colon + 1;
      }
      if (kept == value) continue;  // only a longer name that starts like the mount's
    }
    g_appimage_vars.emplace_back(name, value);
    if (kept.empty()) SDL_UnsetEnvironmentVariable(env, name.c_str());
    else SDL_SetEnvironmentVariable(env, name.c_str(), kept.c_str(), true);
    names += (names.empty() ? "" : ", ") + name;
  }
  SDL_free(all);
#endif
  return names;
}

ChildEnv::ChildEnv(SDL_PropertiesID props, const std::string& bin, const std::string& update_tag) {
  const char* dir = std::getenv("APPDIR");  // this process's own, kept
  const bool own_mount = !g_appimage_vars.empty() && dir && *dir && bin.rfind(std::string(dir) + "/", 0) == 0;
  if (!own_mount && update_tag.empty()) return;
  env = SDL_CreateEnvironment(false);
  char** all = SDL_GetEnvironmentVariables(SDL_GetEnvironment());  // as the others get it (MW3_LAUNCHER_WATCHES too)
  for (char** v = all; env && v && *v; ++v) {
    const std::string kv = *v;
    const size_t eq = kv.find('=');
    if (eq != std::string::npos) SDL_SetEnvironmentVariable(env, kv.substr(0, eq).c_str(), kv.c_str() + eq + 1, true);
  }
  SDL_free(all);
  if (own_mount)
    for (const auto& [name, value] : g_appimage_vars) SDL_SetEnvironmentVariable(env, name.c_str(), value.c_str(), true);
  if (env && !update_tag.empty()) SDL_SetEnvironmentVariable(env, kUpdateAvailableEnv, update_tag.c_str(), true);
  if (env) SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
}

ChildEnv::~ChildEnv() {
  if (env) SDL_DestroyEnvironment(env);
}

int run_program(const std::vector<std::string>& args, int seconds, std::string* said, Ran* ran, bool quits, const std::atomic<bool>* stop,
                std::function<void()>* see_out) {
  return run_tool(args, seconds, said, ran, quits, stop, see_out);
}

bool start_detached(const std::string& program, const std::vector<std::string>& args) {
  std::vector<const char*> argv = {program.c_str()};
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  const SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, const_cast<char**>(argv.data()));
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
  SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
  SDL_Process* p = create_process(props);
  SDL_DestroyProperties(props);
  if (!p) return std::printf(REKIT_LOG "launcher: %s didn't start: %s\n", program.c_str(), SDL_GetError()), false;
  SDL_DestroyProcess(p);
  return true;
}

namespace {
constexpr const char* kAside = ".update-old";             // a portable copy's file replaced, until it can go
constexpr const char* kPortableStaging = ".launcher-update";  // the zip unpacked inside the copy (sdl_games marks it)
constexpr const char* kAsideList = ".launcher-update-old.txt";  // the asides still held, removed at the next start
#if defined(_WIN32)
const std::string kLauncherExe = sdlfe::family::get().program + ".exe";
#else
const std::string kLauncherExe = sdlfe::family::get().program;
#endif

std::string portable_dir() {
  if (const char* d = sdlfe::family::env("UPDATE_PORTABLE"); d && *d) return d;
  const char* base = SDL_GetBasePath();  // the folder of the running program
  return base ? base : "";
}

bool ends_with_lower(std::string s, const std::string& end) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// The asides an update could not remove, or had not yet when it was cut short (a running program's own file), one path per line relative to the copy.
std::vector<std::string> read_aside_list(const fs::path& base) {
  std::vector<std::string> out;
  std::ifstream in(base / kAsideList, std::ios::binary);
  for (std::string line; std::getline(in, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty()) out.push_back(line);
  }
  return out;
}
void write_aside_list(const fs::path& base, const std::vector<std::string>& list) {
  std::error_code ec;
  if (list.empty()) return void(fs::remove(base / kAsideList, ec));
  std::ofstream out(base / kAsideList, std::ios::binary | std::ios::trunc);
  for (const std::string& l : list) out << l << '\n';
}
}  // namespace

bool portable_copy_in(const std::string& dir) {
#if defined(_WIN32)
  if (dir.empty()) return false;
  std::error_code ec;
  for (const fs::directory_entry& e : fs::directory_iterator(fs::u8path(dir), ec)) {
    std::string n = e.path().filename().u8string();
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (n.rfind("unins", 0) == 0 && ends_with_lower(n, ".exe")) return false;  // a Setup's install (Inno's uninstaller)
  }
  return true;
#else
  (void)dir;
  return false;
#endif
}

bool portable_copy() {
  if (const char* d = sdlfe::family::env("UPDATE_PORTABLE"); d && *d) return true;
  return portable_copy_in(portable_dir());
}

const upgrades::update::Asset* self_asset_in(const upgrades::update::Release& r, const std::string& dir) {
  namespace u = upgrades::update;
  return portable_copy_in(dir) ? u::portable_zip(r) : u::platform_asset(r, u::this_platform());
}

const upgrades::update::Asset* self_asset(const upgrades::update::Release& r) {
  namespace u = upgrades::update;
  return portable_copy() ? u::portable_zip(r) : u::platform_asset(r, u::this_platform());
}

namespace {
// A file Windows holds for a moment: a scanner reading what was just unzipped (2026-12-01, release gate case 19:
// "being used by another process"). Sharing or lock violation, or access denied; nothing elsewhere.
bool held_for_now(const std::error_code& ec) {
#if defined(_WIN32)
  if (ec.category() == std::system_category()) return ec.value() == ERROR_ACCESS_DENIED || ec.value() == ERROR_SHARING_VIOLATION || ec.value() == ERROR_LOCK_VIOLATION;
  return ec == std::errc::permission_denied || ec == std::errc::device_or_resource_busy;
#else
  (void)ec;
  return false;
#endif
}
// fs::rename, tried again while the file is held: waits of 0.1, 0.25, 0.5 s, then 1 s, about 10 s in all, each one
// logged (a slow scanner shows in the launcher's log). Anything else fails at once, as before.
void rename_waiting(const fs::path& from, const fs::path& to, std::error_code& ec) {
  static constexpr int kWaitMs[] = {100, 250, 500, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000};
  for (size_t i = 0;; ++i) {
    fs::rename(from, to, ec);
    if (!ec || !held_for_now(ec) || i == std::size(kWaitMs)) return;
    std::printf(REKIT_LOG "launcher: update: %s is held (%s): try %zu failed, waiting %d ms\n", from.filename().u8string().c_str(),
                ec.message().c_str(), i + 1, kWaitMs[i]);
    std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::milliseconds(kWaitMs[i]));
  }
}
}  // namespace

Installed put_portable(const fs::path& staged, const fs::path& base);

Installed install_portable(const std::string& zip, const std::string& dir) {
  Installed in;
  std::error_code ec;
  const fs::path base = fs::u8path(dir), staged = base / kPortableStaging;
  std::string error;
  std::printf(REKIT_LOG "launcher: update: a portable copy at %s, replaced from %s\n", dir.c_str(), fs::path(zip).filename().string().c_str());
  if (!games::unzip_staged(zip, staged.string(), &error)) {
    games::clear_staged(staged.string());
    return in.words = "The update could not be unpacked (" + error + "): nothing was changed.", in;
  }
  // unzip takes off the zip's one top folder (BattleTech; MW3-Rebuild-<v>-win64 before).
  if (!fs::is_regular_file(staged / kLauncherExe, ec)) {
    games::clear_staged(staged.string());
    return in.words = std::string("The downloaded zip holds no ") + kLauncherExe + ": nothing was changed.", in;
  }
  return put_portable(staged, base);
}

// An unpacked portable update (`staged`, inside the copy) put in place, file by file (BT-136: also at a start).
Installed put_portable(const fs::path& staged, const fs::path& base) {
  Installed in;
  std::error_code ec;
  std::vector<fs::path> files;
  for (fs::recursive_directory_iterator it(staged, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_regular_file(ec) && it->path().filename() != ".rebuild-staging")  // sdl_games' mark, not the package's
      files.push_back(it->path().lexically_relative(staged));
  // The zip's portable.txt (every Windows zip ships it) is never put in place: the copy stays as it was, portable with
  // its own mark or not without one, as a game's update keeps what its folder had (sdl_games; rekit/portable.h).
  files.erase(std::remove(files.begin(), files.end(), fs::path(rekit::kPortableMark)), files.end());
  // In name order, the launcher itself last: a failure leaves the running program untouched as long as it can.
  std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) {
    const bool ae = a == kLauncherExe, be = b == kLauncherExe;
    return ae != be ? be : a < b;
  });
  struct Step {
    fs::path target, aside;
    bool had = false;
  };
  std::vector<Step> done;
  std::vector<std::string> held = read_aside_list(base);
  const auto keep_held = [&] {  // the list: the asides still there
    held.erase(std::remove_if(held.begin(), held.end(), [&](const std::string& l) { return !fs::exists(fs::symlink_status(base / fs::u8path(l), ec)); }), held.end());
    write_aside_list(base, held);
  };
  auto undo = [&](const std::string& why) {
    for (auto s = done.rbegin(); s != done.rend(); ++s) {
      std::error_code e;
      rename_waiting(s->target, staged / s->target.lexically_relative(base), e);
      if (s->had) rename_waiting(s->aside, s->target, e);
    }
    keep_held();
    games::clear_staged(staged.string());
    std::printf(REKIT_LOG "launcher: update: undone: %s\n", why.c_str());
    return in.words = "The update could not be put in place (" + why + "): this copy is as it was.", in;
  };
  for (const fs::path& rel : files) {
    Step s;
    s.target = base / rel;
    s.had = fs::exists(fs::symlink_status(s.target, ec));
    if (s.had) {
      s.aside = s.target;
      s.aside += kAside;
      for (int n = 1; fs::exists(fs::symlink_status(s.aside, ec)); ++n) {  // a leftover still held: another name
        fs::remove(s.aside, ec);
        if (!fs::exists(fs::symlink_status(s.aside, ec))) break;
        s.aside = s.target, s.aside += kAside + std::to_string(n);
      }
      held.push_back(s.aside.lexically_relative(base).generic_u8string());  // listed first: cut short, it is still found
      write_aside_list(base, held);
      rename_waiting(s.target, s.aside, ec);
      if (ec) return undo(rel.u8string() + " could not be moved aside: " + ec.message());
    } else {
      fs::create_directories(s.target.parent_path(), ec);
    }
    rename_waiting(staged / rel, s.target, ec);
    if (ec) {
      std::error_code e;
      if (s.had) rename_waiting(s.aside, s.target, e);
      return undo(rel.u8string() + " could not be put in place: " + ec.message());
    }
    done.push_back(s);
  }
  // Only what this update set aside is removed, now or at the next start (the list): the launcher may sit at the family
  // folder's root, beside the games' folders, and nothing else there is its to remove.
  for (const Step& s : done)
    if (s.had) fs::remove(s.aside, ec);
  keep_held();
  const size_t left = held.size();
  games::clear_staged(staged.string());
  std::printf(REKIT_LOG "launcher: update: %zu files put in place, %zu old ones left for the next start\n", done.size(), left);
  in.ok = true;
  in.words = "Updated in place: the " + sdlfe::family::get().launcher + " starts again now.";
  in.restart = (base / kLauncherExe).u8string();
  return in;
}

// A download folder of ours in the temp folder (2026-11-28, no clutter): a file in it an hour old is done with (a Setup
// run from it, a download a crash or a failed install left), one still being written stays; then the folder, when
// nothing but its mark (if it has one) is left. Its subfolders are never walked.
static void clear_old_downloads(const fs::path& dl, const char* mark, int hours = 1) {
  std::error_code ec;
  if (mark && fs::is_directory(dl, ec) && !fs::is_regular_file(dl / mark, ec)) return;  // not the launcher's
  const auto hour_ago = fs::file_time_type::clock::now() - std::chrono::hours(hours);
  size_t left = 0;
  for (const auto& e : fs::directory_iterator(dl, ec)) {
    if (mark && e.path().filename() == mark) continue;
    if (e.is_regular_file(ec) && e.last_write_time(ec) < hour_ago && fs::remove(e.path(), ec))
      std::printf(REKIT_LOG "launcher: the old download %s removed\n", e.path().string().c_str());
    else ++left;
  }
  if (left == 0 && fs::is_directory(dl, ec)) {
    if (mark) fs::remove(dl / mark, ec);
    fs::remove(dl, ec);  // only when empty
  }
}

// At the start of a portable copy: what an update left (a running program's old file, an unpacking stopped short).
void clear_update_leftovers(const std::string& dir) {
  std::error_code ec;
  const fs::path tmp = fs::temp_directory_path(ec);
  const fs::path own = tmp / (sdlfe::family::get().temp_stem + "update");
  if (const auto at = fs::last_write_time(own / small_update::kJoined, ec); !ec && at < fs::file_time_type::clock::now() - std::chrono::hours(1)) small_update::clear_joined(own);
  clear_old_downloads(own, nullptr);  // the launcher's own update
  clear_old_downloads(tmp / (sdlfe::family::get().temp_stem + "games"), nullptr);   // games' packages (games::install)
  if (!dir.empty()) clear_old_downloads(keep_folder(dir), nullptr, 14 * 24);  // a stopped download's part nothing went on with
  clear_old_downloads(fs::u8path(games::originals_dir()), games::kOriginalMark);  // original game files (games::get_original)
#if !defined(_WIN32)
  // An app's or AppImage's swap that could not remove its old copy (swap_in's .old, .new): only ours, as swap_in tells.
  if (const std::string target = running_package(); !target.empty())
    for (const char* end : {".old", ".new"}) {
      const fs::path left = target + end;
      const bool ours = fs::is_regular_file(fs::symlink_status(left, ec)) ? fs::path(target).extension() == ".AppImage"
                                                                           : fs::is_regular_file(left / "Contents" / "MacOS" / sdlfe::family::get().program, ec);
      if (!ours) continue;
      if (fs::is_directory(left, ec)) take_old_app(left, target, dir);
      else fs::remove(left, ec);
      if (!fs::exists(fs::symlink_status(left, ec))) std::printf(REKIT_LOG "launcher: update: the old copy %s removed\n", left.string().c_str());
    }
#endif
  if (!portable_copy()) return;
  const fs::path base = fs::u8path(portable_dir());
  // Only the files the last update listed (never a walk of the folder: the games' folders may be beside it), each a
  // path inside the copy whose name is an aside's.
  size_t removed = 0;
  std::vector<std::string> still;
  for (const std::string& line : read_aside_list(base)) {
    const fs::path rel = fs::u8path(line).lexically_normal();
    const bool ours = !rel.empty() && rel.is_relative() && *rel.begin() != ".." && rel.filename().u8string().find(kAside) != std::string::npos;
    if (!ours || !fs::is_regular_file(fs::symlink_status(base / rel, ec))) continue;
    if (fs::remove(base / rel, ec)) ++removed;
    else still.push_back(line);  // still held: tried again at the next start
  }
  write_aside_list(base, still);
  games::clear_staged((base / kPortableStaging).string());
  if (removed) std::printf(REKIT_LOG "launcher: update: %zu files the last update replaced, removed\n", removed);
}

#if defined(_WIN32)
namespace {
// The launcher's own Setup registration (tools/windows/installer.iss, LauncherAppId). MW3_LAUNCHER_APP_ID (checks: a
// twin built with a stand-in AppId) names another.
std::string launcher_uninstall_key() {
  const char* id = sdlfe::family::env("LAUNCHER_APP_ID");
  const std::string guid = id && *id ? id : sdlfe::family::get().setup_app_id;
  return "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\{" + guid + "}_is1";
}
bool same_dir(const fs::path& a, const fs::path& b) {
  std::error_code ec;
  if (fs::exists(a, ec) && fs::exists(b, ec)) return fs::equivalent(a, b, ec);
  return a.lexically_normal() == b.lexically_normal();
}

// The running program's folder, without a trailing separator (no \" at a quote's end).
std::string own_folder() {
  std::string dir = portable_dir();
  while (dir.size() > 3 && (dir.back() == '\\' || dir.back() == '/')) dir.pop_back();
  return dir;
}

bool silent_setup_args(std::vector<std::string>* args) {
  const std::string dir = own_folder();
  if (dir.empty()) return false;
  const char* scope = registered_scope();
  if (!scope) {
    std::printf(REKIT_LOG "launcher: update: this copy (%s) is not a Setup's registered install: the Setup shows its pages\n", dir.c_str());
    return false;
  }
  // /SILENT: its progress window only (so an all-users copy's administrator prompt has a window behind it).
  *args = {"/SILENT", "/SUPPRESSMSGBOXES", "/NORESTART", scope, "/DIR=" + dir, "/RELAUNCH"};
  std::printf(REKIT_LOG "launcher: update: the Setup runs without its pages (%s, into %s), then this launcher opens again\n", scope, dir.c_str());
  return true;
}
}  // namespace

const char* registered_scope() {
  const std::string dir = own_folder();
  if (dir.empty() || rekit::portable().on) return nullptr;  // a portable copy reads no registry (rekit/portable.h)
  // Which registration is this copy's: an all-users one (HKLM) and an only-for-me one (HKCU) may both be there
  // (6e1840e62 leaves the all-users copy), so the scope is the one whose folder this is.
  const std::string key = launcher_uninstall_key();
  for (HKEY hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
    for (DWORD view : {static_cast<DWORD>(KEY_WOW64_64KEY), static_cast<DWORD>(KEY_WOW64_32KEY)}) {
      wchar_t buf[2048];
      DWORD size = sizeof buf;
      if (RegGetValueW(hive, fs::u8path(key).wstring().c_str(), L"InstallLocation", RRF_RT_REG_SZ | view, nullptr, buf, &size) != ERROR_SUCCESS) continue;
      if (same_dir(fs::path(buf), fs::u8path(dir))) return hive == HKEY_CURRENT_USER ? "/CURRENTUSER" : "/ALLUSERS";
    }
  }
  return nullptr;
}
#else
const char* registered_scope() { return nullptr; }
#endif

std::vector<std::string> dmg_attach_args(const std::string& mount, const std::string& file, bool sum_checked) {
  std::vector<std::string> out{"/usr/bin/hdiutil", "attach", "-nobrowse", "-readonly", "-noautoopen"};
  if (sum_checked) out.push_back("-noverify");
  for (const std::string& a : {std::string("-mountpoint"), mount, file}) out.push_back(a);
  return out;
}

Installed install_update(const std::string& download, bool sum_checked, const std::string& dir) {
  (void)sum_checked;
  Installed in;
  std::error_code ec;
  if (!fs::is_regular_file(download, ec) && !is_our_app(download)) return in.words = "The downloaded file is gone: nothing was installed.", in;
  // A portable copy's zip (self_asset): its own files replaced in place, no Setup.
  if (ends_with_lower(download, ".zip")) return install_portable(download, portable_dir());
#if defined(_WIN32)
  // The new Setup, as a player would run it (Inno Setup, the same AppId: an upgrade in place); the launcher quits.
  // MW3_UPDATE_SETUP_ARGS (checks: setup_cases.ps1's window cases): the Setup's arguments, one per line, so a check
  // runs it silent into its scratch folders; a player's Setup gets none and shows its pages.
  std::vector<std::string> setup_args;
  if (const char* a = sdlfe::family::env("UPDATE_SETUP_ARGS"); a && *a) {
    const std::string all = a;
    for (size_t at = 0; at < all.size();) {
      const size_t nl = std::min(all.find('\n', at), all.size());
      if (nl > at) setup_args.push_back(all.substr(at, nl - at));
      at = nl + 1;
    }
    std::printf(REKIT_LOG "launcher: update: the Setup started with %zu arguments (%s)\n", setup_args.size(), sdlfe::family::var("UPDATE_SETUP_ARGS").c_str());
  }
  // A player's update (2026-11-29): the Setup without its pages, into this copy's own folder and scope, and the
  // launcher opened again by the Setup's own [Run] entry (installer.iss, /RELAUNCH). A copy not found in either
  // hive's registration gets the pages, as before.
  const bool silent = setup_args.empty() && silent_setup_args(&setup_args);
  if (!start_detached(download, setup_args)) return in.words = "The new Setup could not be started: run it yourself from " + download + ".", in;
  if (is_small_setup(download)) note_small_started(dir, g_small_tag, own_folder());
  in.ok = true;
  in.words = silent ? "The update is installing: the " + sdlfe::family::get().launcher + " opens again when it is done."
                    : "The new Setup is running: follow it, and the " + sdlfe::family::get().launcher + " opens again at its end (its last page's Launch box).";
  return in;
#else
  const std::string target = running_package();
#if defined(__APPLE__)
  if (target.empty() || !is_our_app(target))
    return in.words = "This copy is not running from the " + sdlfe::family::get().app + " app, so it cannot replace itself: open the downloaded " +
                      fs::path(download).filename().string() + " and drag the app over the old one.", in;
  // An app opened where it was downloaded runs from a read-only copy macOS makes (App Translocation).
  if (target.find("/AppTranslocation/") != std::string::npos)
    return in.words = "This copy runs from a read-only copy macOS made of the download, so it cannot replace itself: drag the app into Applications first, or open the downloaded " +
                      fs::path(download).filename().string() + " and drag the app into Applications.", in;
  if (is_our_app(download)) {  // joined and checked as one app (small_update.h)
    std::string error;
    const bool swapped = upgrades::update::swap_in(download, target, &error, dir);
    drop_download(download);
    if (!swapped) return in.words = "The new app could not be put in place: " + error + ".", in;
    in.ok = true, in.restart = (fs::path(target) / "Contents" / "MacOS" / sdlfe::family::get().program).string();
    in.words = "Installed. The " + sdlfe::family::get().launcher + " starts again now.";
    return in;
  }
  const fs::path mnt = fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "update-mount-" + unique_part());
  fs::create_directories(mnt, ec);
  std::string said;
  const std::vector<std::string> args = dmg_attach_args(mnt.string(), download, sum_checked);
  std::printf(REKIT_LOG "launcher: update: %s attached %s\n", fs::path(download).filename().string().c_str(),
              std::find(args.begin(), args.end(), "-noverify") != args.end() ? "without hdiutil's own check (its SHA-256 checked)" : "with hdiutil's own check");
  if (run_tool(args, sdlfe::settings::whole(sdlfe::settings::kDmgMountSeconds), &said) != 0) {
    fs::remove(mnt, ec);
    return in.words = "The downloaded disk image could not be opened, so nothing was installed.", in;
  }
  fs::path fresh;
  for (const auto& e : fs::directory_iterator(mnt, ec))
    if (is_our_app(e.path())) fresh = e.path();
  std::string error;
  const bool swapped = !fresh.empty() && upgrades::update::swap_in(fresh.string(), target, &error, dir);
  sdlfe::games::detach_soon(mnt.string());  // swapped in: the restart does not wait for the detach (2.0.1)
  if (fresh.empty()) return in.words = "The downloaded disk image holds no " + sdlfe::family::get().app + " app, so nothing was installed.", in;
  if (!swapped) return in.words = "The new app could not be put in place: " + error + ".", in;
  in.restart = (fs::path(target) / "Contents" / "MacOS" / sdlfe::family::get().program).string();
#else
  if (target.empty() || fs::path(target).extension() != ".AppImage" || !fs::is_regular_file(target, ec))
    return in.words = "This copy is not running as an AppImage, so it cannot replace itself: use the downloaded " + download + " instead.", in;
  fs::permissions(download, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
  std::string error;
  if (!upgrades::update::swap_in(download, target, &error)) return in.words = "The new AppImage could not be put in place: " + error + ".", in;
  in.restart = target;
#endif
  drop_download(download);
  in.ok = true;
  in.words = "Installed. The " + sdlfe::family::get().launcher + " starts again now.";
  return in;
#endif
}

std::vector<ReleaseList> release_lists(const char* env, const std::string& repo, int github_per_page) {
  std::vector<ReleaseList> out;
  const auto with_repo = [&](std::string url) {
    if (const size_t at = url.find("{repo}"); at != std::string::npos) url.replace(at, 6, repo);
    return url;
  };
  if (env) {
    const std::string s = env;
    const size_t bar = s.find('|');
    // Checks: one list, taken as a trusted first home; "UNTRUSTED|TRUSTED", the second downloaded from first.
    if (bar == std::string::npos) return {{with_repo(s), true, true}};
    return {{with_repo(s.substr(0, bar)), false, false}, {with_repo(s.substr(bar + 1)), true, true}};
  }
  return home_lists(upgrades::update::active_homes(), repo, github_per_page);
}

std::vector<ReleaseList> home_lists(const std::vector<upgrades::update::CatalogHome>& homes, const std::string& repo, int count) {
  std::vector<ReleaseList> out;
  for (const upgrades::update::CatalogHome& h : homes) {
    std::string url = h.releases;
    for (const auto& [mark, value] : {std::pair<std::string, std::string>{"{repo}", repo}, {"{count}", std::to_string(count)}})
      for (size_t at; (at = url.find(mark)) != std::string::npos;) url.replace(at, mark.size(), value);
    const bool first = out.empty();
    out.push_back({url, first, upgrades::update::takes_unsigned_sums(url)});
  }
  return out;
}

std::vector<upgrades::update::Answer> ask_lists(const std::vector<ReleaseList>& lists, int seconds, bool allow_file, const std::string& log) {
  std::vector<upgrades::update::Answer> answers(lists.size());
  std::vector<std::thread> asks;  // all at once (BT-96): as long as the slowest, not the sum
  for (size_t i = 0; i < lists.size(); ++i) {
    answers[i].download_first = lists[i].download_first, answers[i].unsigned_sums = lists[i].unsigned_sums;
    asks.emplace_back([&, i] { curl_get(lists[i].url, seconds, &answers[i].json, &answers[i].fetch_error, allow_file); });
  }
  for (std::thread& t : asks) t.join();
  for (size_t i = 0; i < lists.size(); ++i)  // said in the lists' order
    std::printf(REKIT_LOG "launcher: %s at %s: %s\n", log.c_str(), lists[i].url.c_str(), answers[i].json.empty() ? answers[i].fetch_error.c_str() : "answered");
  return answers;
}

// Both repos of the package (2026-11-21): the hub mw3-re, where every copy up to 1.2.1 looks, and mech3-re,
// MechWarrior 3's own repo after the split; each in every home (the catalog's homes, then GitHub; 2026-11-26);
// the newest package on any of them wins. MW3_UPDATE_API: one list or two (release_lists), for checks.
upgrades::update::Verdict check_for_updates(const std::string& current) {
  std::string not_next, too_old;
  if (upgrades::update::Verdict v; upgrades::update::judge_launcher_next(current, upgrades::update::this_platform(), &v, &not_next, &too_old)) {
    std::printf(REKIT_LOG "launcher: update check: %s from the catalog's next, nothing asked\n", v.release.tag.c_str());  // BT-206
    return v;
  }
  if (!not_next.empty()) std::printf(REKIT_LOG "launcher: update check: the next one not offered: %s\n", not_next.c_str());
  if (upgrades::update::Verdict v; upgrades::update::judge_launcher_latest(current, upgrades::update::this_platform(), &v)) {
    std::printf(REKIT_LOG "launcher: update check: %s from the catalog, nothing asked\n", v.release.tag.c_str());  // BT-97
    return v.too_old = too_old, v;
  }
  const char* api = sdlfe::family::env("UPDATE_API");
  std::vector<upgrades::update::Answer> answers;
  if (api) {
    answers = ask_lists(release_lists(api, "", sdlfe::settings::whole(sdlfe::settings::kUpdateCount)), sdlfe::settings::whole(sdlfe::settings::kUpdateSeconds), true, "update check");
  } else {
    std::vector<ReleaseList> lists;  // both repos' lists asked together (BT-96)
    for (const std::string& repo : sdlfe::family::get().self_repos)
      for (ReleaseList& l : release_lists(nullptr, repo, sdlfe::settings::whole(sdlfe::settings::kUpdateCount))) lists.push_back(std::move(l));
    answers = ask_lists(lists, sdlfe::settings::whole(sdlfe::settings::kUpdateSeconds), false, "update check");
  }
  upgrades::update::Verdict v = upgrades::update::judge(current, answers);
  return v.too_old = too_old, v;
}

#ifndef REKIT_LAUNCHER_VERSION
#define REKIT_LAUNCHER_VERSION ""
#endif
std::string own_version() { return upgrades::update::plain_version(REKIT_LAUNCHER_VERSION); }
std::string user_agent() {
  const std::string a = own_version().empty() ? sdlfe::family::get().user_agent : sdlfe::family::get().user_agent + "/" + own_version();
  return rekit::own_traffic() ? a + " own" : a;  // BT-143
}

std::string count_url(const std::string& base, const std::string& family, const std::string& kind, const std::string& game,
                      const std::string& from, const std::string& to, const std::string& via, const std::string& src) {
  return rekit::count_url(base, kind, game, from, to, own_version(), via, src, family);
}

LauncherStart launcher_start(const std::string& dir, bool seen, bool noted, const std::string& version, std::string* last) {
  last->clear();
  if (dir.empty() || version.empty()) return LauncherStart::kNone;
  const fs::path p = fs::path(dir) / kVersionRecord;
  {
    std::ifstream f(p, std::ios::binary);
    for (std::string line; std::getline(f, line);) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.rfind("version=", 0) == 0) *last = line.substr(8);
    }
  }
  LauncherStart c = LauncherStart::kNone;
  if (noted) c = LauncherStart::kNone;  // the self-update's own count
  else if (last->empty()) c = seen ? LauncherStart::kNone : LauncherStart::kInstall;  // seen: a launcher before the record
  else if (upgrades::update::compare_game(*last, version) < 0) c = LauncherStart::kHand;
  if (last->empty() || upgrades::update::compare_game(*last, version) < 0) {  // the highest kept: an older launcher started in turn records nothing
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << "# The highest launcher version started here (docs/launcher.md, Counts)\nversion=" << version << "\n";
  }
  return c;
}

void write_update_note(const std::string& dir, const std::string& from, const std::string& to, bool github) {
  if (dir.empty()) return;
  std::ofstream f(fs::path(dir) / kUpdateNote, std::ios::binary | std::ios::trunc);
  f << "# The launcher's own update, reported once by the new launcher (docs/launcher.md, Counts)\nfrom=" << from << "\nto=" << to
    << "\nsrc=" << (github ? "github" : "mirror") << "\n";
}

bool take_update_note(const std::string& dir, std::string* from, std::string* to, bool* github) {
  if (dir.empty()) return false;
  const fs::path p = fs::path(dir) / kUpdateNote;
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  from->clear(), to->clear(), *github = false;
  for (std::string line; std::getline(f, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("from=", 0) == 0) *from = line.substr(5);
    else if (line.rfind("to=", 0) == 0) *to = line.substr(3);
    else if (line == "src=github") *github = true;
  }
  f.close();
  std::error_code ec;
  fs::remove(p, ec);  // taken: never reported twice, whatever comes of it
  return !to->empty();
}

// BT-136 (docs/launcher.md, Updates on their own).
namespace {
const char* const kWayNames[] = {"none", "mac-app", "appimage", "portable", "setup"};
fs::path stage_note(const std::string& dir) { return fs::u8path(dir) / kStageNote; }
[[maybe_unused]] fs::path setup_stage_dir(const std::string& dir) { return fs::u8path(dir) / "staged-setup"; }

bool same_file(const std::string& a, const std::string& b) {
  std::error_code ec;
  if (a.empty() || b.empty()) return false;
  if (fs::equivalent(fs::u8path(a), fs::u8path(b), ec)) return true;
  return fs::weakly_canonical(fs::u8path(a), ec) == fs::weakly_canonical(fs::u8path(b), ec);
}

void write_stage(const std::string& dir, const Stage& s) {
  std::ofstream f(stage_note(dir), std::ios::binary | std::ios::trunc);
  f << "tag=" << s.tag << "\nway=" << s.way << "\nstaged=" << s.staged << "\ntarget=" << s.target << "\nprogram=" << s.program
    << "\nsha256=" << s.sha256 << (s.next.empty() ? "" : "\nnext=") << s.next << "\nstarted=" << (s.started ? 1 : 0) << (s.small_setup ? "\nsmall=1" : "") << "\n";
}

// A staged copy left by an earlier try, removed only when it is ours (an app with our program, a file, our staging).
void clear_staged_copy(const std::string& staged) {
  std::error_code ec;
  const fs::path p = fs::u8path(staged);
  const fs::file_status st = fs::symlink_status(p, ec);
  if (!fs::exists(st)) return;
  // "X.app.staged"; one whose copying was cut short has no program yet (BT-199).
  const bool app = fs::is_regular_file(p / "Contents" / "MacOS" / sdlfe::family::get().program, ec) ||
                   (ends_with_lower(staged, ".app.staged") && fs::is_directory(p / "Contents", ec));
  if (fs::is_regular_file(st) || app || p.filename() == kPortableStaging || p.parent_path().filename() == "staged-setup") fs::remove_all(p, ec);
}

// A staged Mac app out of the way. After a stop between its two moves it is the old app, whole with its seal: not only
// ours in it (BT-193). False: something of the player's is still in it.
bool clear_staged_app(const std::string& staged, const std::string& target, const std::string& dir) {
  std::error_code ec;
  const fs::path app = fs::u8path(staged);
  if (!fs::is_regular_file(app / "Contents" / "_CodeSignature" / "CodeResources", ec)) return clear_staged_copy(staged), true;
  take_old_app(app, target, dir);
  return !fs::exists(fs::symlink_status(app, ec));
}

struct StageFailed {
  std::string tag, target;
  int tries = 0;
  long long at = 0;  // UTC seconds
};
StageFailed read_failed(const std::string& dir) {
  StageFailed x;
  std::ifstream f(fs::u8path(dir) / kStageFailed, std::ios::binary);
  for (std::string line; std::getline(f, line);) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    if (k == "tag") x.tag = v;
    else if (k == "target") x.target = v;
    else if (k == "tries") x.tries = std::atoi(v.c_str());
    else if (k == "at") x.at = std::atoll(v.c_str());
  }
  return x;
}
void note_failed(const std::string& dir, const std::string& tag, const std::string& target) {
  const StageFailed was = read_failed(dir);
  const int tries = was.tag == tag && was.target == target ? was.tries + 1 : 1;
  std::ofstream f(fs::u8path(dir) / kStageFailed, std::ios::binary | std::ios::trunc);
  f << "tag=" << tag << "\ntarget=" << target << "\ntries=" << tries << "\nat=" << static_cast<long long>(std::time(nullptr)) << "\n";
}
// The days until `tag` is tried again for this copy; 0: now (another release, long enough ago, or a clock set back).
int days_to_wait(const std::string& dir, const std::string& tag, const std::string& target) {
  const StageFailed x = read_failed(dir);
  if (x.tag != tag || x.target != target || x.tries < 1) return 0;
  const long long day = 24 * 3600, wait = (x.tries > 3 ? 7 : 1 << (x.tries - 1)) * day, gone = static_cast<long long>(std::time(nullptr)) - x.at;
  return gone < 0 || gone >= wait ? 0 : static_cast<int>((wait - gone + day - 1) / day);
}

// A staged "next" (BT-206) the cached catalog, the newest signed one fetched, no longer names. No catalog read: not so.
// Read without its signature: whoever can write the cache can write the staged copy too.
bool stage_withdrawn(const std::string& dir, const Stage& s) {
  if (s.next.empty()) return false;
  std::ifstream f(fs::u8path(catalog::cache_dir(dir)) / "games.json", std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  rekit::Catalog c;
  std::string why;
  std::vector<std::string> ignored;
  return !text.empty() && rekit::read_catalog(text, &c, &why, &ignored) && upgrades::update::next_id(c.launcher_next) != s.next;
}

std::string stage_target(AutoWay w) {
#if defined(_WIN32)
  (void)w;
  return portable_dir();
#else
  (void)w;
  return running_package();
#endif
}
}  // namespace

// This copy's version as the auto-update sees it; MW3_STAGE_AS_VERSION (checks) stands in for a release build's.
std::string self_version() {
  const char* v = sdlfe::family::env("STAGE_AS_VERSION");
  return v && *v ? std::string(v) : own_version();
}

const char* auto_way_name(AutoWay w) { return kWayNames[static_cast<int>(w)]; }

#if defined(__APPLE__)
namespace {
// 0, or the error a change of the app's Contents would meet. MW3_UPDATE_ACCESS (checks): that error's number.
int contents_error(const std::string& app) {
  if (const char* e = sdlfe::family::env("UPDATE_ACCESS"); e && *e) return std::atoi(e);
  return access((app + "/Contents").c_str(), W_OK) == 0 ? 0 : errno;
}
}  // namespace
#endif

std::string mac_forbids() {
#if defined(__APPLE__)
  const std::string app = running_package();
  if (app.empty() || !is_our_app(fs::u8path(app)) || app.find("/AppTranslocation/") != std::string::npos) return {};
  // EPERM is macOS's own no; EACCES one of the folder's rights. A folder locked in the Finder gives EPERM too.
  struct stat st {};
  if (access(fs::u8path(app).parent_path().c_str(), W_OK) != 0 || contents_error(app) != EPERM) return {};
  if (::stat((app + "/Contents").c_str(), &st) != 0 || (st.st_flags & (UF_IMMUTABLE | SF_IMMUTABLE))) return {};
  return "macOS doesn't let the launcher change its own app. Allow it in System Settings, Privacy & Security, App Management, then open the launcher again. "
         "Or download the new version and drag it into Applications.";
#else
  return {};
#endif
}

AutoWay auto_way(std::string* why) {
  if (const std::string v = self_version(); v.empty() || !std::isdigit(static_cast<unsigned char>(v[0])) || v.find_first_not_of("0123456789.") != std::string::npos)
    return *why = "a development build (" + self_version() + ")", AutoWay::kNoWay;
#if defined(_WIN32)
  if (portable_copy()) return AutoWay::kPortable;
  const char* scope = registered_scope();
  if (!scope) return *why = "not a Setup's registered install", AutoWay::kNoWay;
  if (std::string(scope) != "/CURRENTUSER") return *why = "an all-users install: its Setup needs an administrator", AutoWay::kNoWay;
  return AutoWay::kSetup;
#else
  const std::string target = running_package();
  if (target.empty()) return *why = "not running from its app or AppImage", AutoWay::kNoWay;
  const std::string parent = fs::u8path(target).parent_path().u8string();
#if defined(__APPLE__)
  if (!is_our_app(fs::u8path(target))) return *why = "not running from its app", AutoWay::kNoWay;
  if (target.find("/AppTranslocation/") != std::string::npos) return *why = "running from a read-only copy macOS made", AutoWay::kNoWay;
  if (!mac_forbids().empty()) return *why = "macOS doesn't let it change its own app (App Management)", AutoWay::kNoWay;
  if (access(parent.c_str(), W_OK) != 0 || contents_error(target) != 0)
    return *why = "its app's folder can't be written by this user", AutoWay::kNoWay;
  return AutoWay::kMacApp;
#else
  if (fs::u8path(target).extension() != ".AppImage") return *why = "not running as an AppImage", AutoWay::kNoWay;
  if (access(parent.c_str(), W_OK) != 0 || access(target.c_str(), W_OK) != 0) return *why = "its AppImage can't be written by this user", AutoWay::kNoWay;
  return AutoWay::kAppImage;
#endif
#endif
}

bool read_stage(const std::string& dir, Stage* s) {
  *s = {};
  std::ifstream f(stage_note(dir), std::ios::binary);
  if (!f) return false;
  for (std::string line; std::getline(f, line);) {
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    if (k == "tag") s->tag = v;
    else if (k == "way") s->way = v;
    else if (k == "staged") s->staged = v;
    else if (k == "target") s->target = v;
    else if (k == "program") s->program = v;
    else if (k == "sha256") s->sha256 = v;
    else if (k == "next") s->next = v;
    else if (k == "started") s->started = v == "1";
    else if (k == "small") s->small_setup = v == "1";
  }
  return !s->tag.empty() && !s->way.empty() && !s->staged.empty();
}

void drop_stage(const std::string& dir, const std::string& why) {
  Stage s;
  std::error_code ec;
  if (read_stage(dir, &s)) clear_staged_app(s.staged, s.target, dir);
  fs::remove(stage_note(dir), ec);
  std::printf(REKIT_LOG "launcher: update: the staged %s thrown away: %s\n", s.tag.empty() ? "copy" : s.tag.c_str(), why.c_str());
}

bool stage_update(const std::string& dir, const upgrades::update::Release& r, const std::function<bool()>& go_on, std::string* words) {
  std::string why;
  const AutoWay way = auto_way(&why);
  if (way == AutoWay::kNoWay) return *words = "not staged: " + why, false;
  Stage s;
  if (read_stage(dir, &s) && s.tag == r.tag && s.next == r.next && s.way == auto_way_name(way)) return *words = r.tag + " is staged already", true;
  if (!s.tag.empty()) drop_stage(dir, "a newer release (" + r.tag + ") is staged in its place");
  if (const int days = days_to_wait(dir, r.tag, stage_target(way)); days > 0)
    return *words = "not staged: " + r.tag + " failed before: tried again in " + std::to_string(days) + (days == 1 ? " day" : " days") + " (UPDATE installs it now)", false;
  std::error_code ec;
  const std::string tmp = (fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "update")).string();
  const Downloaded d = download_update(r, tmp, [&](double, uint64_t, bool) { return go_on(); }, dir);
  if (d.damaged && !r.next.empty()) note_failed(dir, r.tag, stage_target(way));  // not the whole of it again at every start
  if (!d.ok) return *words = "not staged: " + (d.cancelled ? std::string("stopped") : d.words + (d.detail.empty() ? "" : " (" + d.detail + ")")), false;
  s = {};
  s.tag = r.tag, s.way = auto_way_name(way), s.target = stage_target(way), s.small_setup = is_small_setup(d.path);
  std::string error;
  const auto fail = [&](const std::string& w) {
    clear_staged_copy(s.staged);
    drop_download(fs::u8path(d.path));
    if (g_stop_asking || !go_on()) return *words = "not staged: stopped", false;  // the launcher closing
    note_failed(dir, r.tag, s.target);
    return *words = "not staged: " + w, false;
  };
  switch (way) {
#if defined(__APPLE__)
    case AutoWay::kMacApp: {  // the app copied out of its image exactly (ditto: its signature, staple and attributes)
      s.staged = s.target + ".staged", s.program = "Contents/MacOS/" + sdlfe::family::get().program;
      if (!clear_staged_app(s.staged, s.target, dir)) {  // never over the player's files
        drop_download(fs::u8path(d.path)), note_failed(dir, r.tag, s.target);
        return *words = "not staged: files of yours in " + s.staged + " could not be moved out", false;
      }
      if (is_our_app(d.path)) {  // joined and checked as one app
        fs::rename(d.path, s.staged, ec);
        std::string said;
        if (ec && run_tool({"/usr/bin/ditto", d.path, s.staged}, 120, &said, nullptr, true) != 0) return fail("its app could not be put beside the running one (" + said + ")");
        break;
      }
      const fs::path mnt = fs::temp_directory_path(ec) / (sdlfe::family::get().temp_stem + "stage-mount-" + unique_part());
      fs::create_directories(mnt, ec);
      std::string said;
      if (run_tool(dmg_attach_args(mnt.string(), d.path, true), sdlfe::settings::whole(sdlfe::settings::kDmgMountSeconds), &said) != 0) {
        fs::remove(mnt, ec);
        return fail("its disk image could not be opened");
      }
      fs::path fresh;
      for (const auto& e : fs::directory_iterator(mnt, ec))
        if (is_our_app(e.path())) fresh = e.path();
      const int copied = fresh.empty() ? -1 : run_tool({"/usr/bin/ditto", fresh.string(), s.staged}, 120, &said, nullptr, true);
      std::string detached;
      run_tool({"/usr/bin/hdiutil", "detach", mnt.string(), "-quiet"}, 30, &detached);
      fs::remove(mnt, ec);
      if (fresh.empty()) return fail("its disk image holds no " + sdlfe::family::get().app + " app");
      if (copied != 0) return fail("its app could not be copied out (" + said + ")");
      break;
    }
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
    case AutoWay::kAppImage:
      s.staged = s.target + ".staged";
      clear_staged_copy(s.staged);
      fs::copy_file(fs::u8path(d.path), fs::u8path(s.staged), fs::copy_options::overwrite_existing, ec);
      if (ec) return fail("it could not be written beside the running AppImage (" + ec.message() + ")");
      fs::permissions(fs::u8path(s.staged), fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec, fs::perm_options::add, ec);
      break;
#endif
#if defined(_WIN32)
    case AutoWay::kPortable:
      s.staged = (fs::u8path(s.target) / kPortableStaging).u8string(), s.program = kLauncherExe;
      games::clear_staged(s.staged);
      if (!games::unzip_staged(d.path, s.staged, &error)) return fail("it could not be unpacked (" + error + ")");
      if (!fs::is_regular_file(fs::u8path(s.staged) / kLauncherExe, ec)) return fail(std::string("its zip holds no ") + kLauncherExe);
      break;
    case AutoWay::kSetup:
      fs::create_directories(setup_stage_dir(dir), ec);
      s.staged = (setup_stage_dir(dir) / fs::u8path(d.path).filename()).u8string();
      fs::remove(fs::u8path(s.staged), ec);
      fs::rename(fs::u8path(d.path), fs::u8path(s.staged), ec);
      if (ec) fs::copy_file(fs::u8path(d.path), fs::u8path(s.staged), ec);  // another disk's
      if (ec) return fail("it could not be kept (" + ec.message() + ")");
      break;
#endif
    default: return fail("this system has no such way");
  }
  drop_download(fs::u8path(d.path));
  const fs::path program = s.program.empty() ? fs::u8path(s.staged) : fs::u8path(s.staged) / fs::u8path(s.program);
  if (way != AutoWay::kSetup) {  // it answers --version with its tag's version, or it is never put in place
    std::string said;
    // 60 s (BT-199, 10 before): macOS reads a whole new app before its first start. This thread waits, not the screen,
    // and a quit ends it.
    const int code = run_tool({program.u8string(), "--version"}, 60, &said, nullptr, true);
    if (code != 0 || said.find(upgrades::update::plain_version(r.tag)) == std::string::npos)
      return fail("it did not answer --version with " + upgrades::update::plain_version(r.tag) + " (exit " + std::to_string(code) + ")");
  }
  s.sha256 = rekit::sha256_path_hex(program);
  if (s.sha256.empty()) return fail("it could not be read back");
  if (next_withdrawn(r)) return clear_staged_copy(s.staged), *words = "not staged: " + r.tag + " was taken back", false;
  s.next = r.next;
  write_stage(dir, s);
  fs::remove(fs::u8path(dir) / kStageFailed, ec);
  return *words = r.tag + " staged (" + s.way + "): put in place at the next " + (way == AutoWay::kSetup ? "exit" : "start"), true;
}

#if defined(_WIN32)
namespace {
// BT-136 (12-18): a start while the Setup its last exit started runs leaves this note and quits; the Setup opens the
// launcher at its end when the note is there (installer.iss, /REOPENIF). No copy of the launcher runs from %TEMP%:
// Defender's model took that for a dropper (Trojan:Win32/Bearfoos!ml, docs/launcher.md, Updating itself at exit).
fs::path reopen_note(const std::string& dir) { return fs::u8path(dir) / "launcher-reopen.txt"; }
}  // namespace

void hold_running_mutex() {
  const char* id = sdlfe::family::env("LAUNCHER_APP_ID");
  const std::string name = "Local\\" + std::string(id && *id ? id : sdlfe::family::get().setup_app_id) + "-running";
  static HANDLE held = CreateMutexW(nullptr, FALSE, fs::u8path(name).wstring().c_str());  // released when the process ends
  (void)held;
}
#else
void hold_running_mutex() {}
#endif

bool apply_stage_at_start(const std::string& dir, int argc, char** argv) {
  (void)argc, (void)argv;
  Stage s;
  if (!read_stage(dir, &s)) return false;
  settings::load("", dir);  // the player's update_launcher_automatically (run_launcher reads them all again, logged)
  std::string why;
  const AutoWay way = auto_way(&why);
#if defined(_WIN32)
  if (s.way == "setup" && s.started) {  // its Setup was started at the last exit
    std::error_code ec;
    if (program_running(s.staged)) {
      wchar_t self[4096];
      const DWORD n = GetModuleFileNameW(nullptr, self, 4096);
      const fs::path me = n > 0 && n < 4096 ? fs::path(std::wstring(self, n)) : fs::path();
      if (me.empty() || !same_file(me.u8string(), (fs::u8path(s.target) / kLauncherExe).u8string())) return false;  // another copy: not the Setup's
      // This program is a file the Setup replaces: it quits at once, and the Setup opens the new one at its end.
      std::ofstream(reopen_note(dir), std::ios::binary) << "reopen\n";
      std::printf(REKIT_LOG "launcher: update: the Setup the last exit started is still running: it opens the launcher when it ends\n");
      return true;
    }
    fs::remove(reopen_note(dir), ec);
    fs::remove(stage_note(dir), ec);
    fs::remove_all(setup_stage_dir(dir), ec);
    // A small one that isn't in was refused or stopped: the whole one comes next (kSmallStarted), without the wait.
    if (!s.small_setup && way == AutoWay::kSetup && same_file(s.target, stage_target(way)) && upgrades::update::compare_versions(s.tag, self_version()) > 0)
      note_failed(dir, s.tag, s.target);
    return false;  // the new version, or the old one if the Setup failed
  }
#endif
  if (way == AutoWay::kNoWay) return drop_stage(dir, "this copy no longer updates on its own (" + why + ")"), false;
  if (stage_withdrawn(dir, s)) return drop_stage(dir, "it was taken back"), false;
  if (s.way != auto_way_name(way) || !same_file(s.target, stage_target(way))) return drop_stage(dir, "staged for another copy (" + s.target + ")"), false;
  if (upgrades::update::compare_versions(s.tag, self_version()) <= 0) return drop_stage(dir, "not newer than this copy (" + self_version() + ")"), false;
  if (!settings::on(settings::kAutoUpdateLauncher)) return drop_stage(dir, "update_launcher_automatically is off"), false;
  if (way == AutoWay::kSetup) return false;  // put in place at exit
  const auto failed = [&](const std::string& w) { return note_failed(dir, s.tag, s.target), drop_stage(dir, w), false; };
  const Uint64 t0 = SDL_GetTicks();
  const fs::path staged = fs::u8path(s.staged), target = fs::u8path(s.target);
  const fs::path program = s.program.empty() ? staged : staged / fs::u8path(s.program);
  if (rekit::sha256_path_hex(program) != s.sha256) return failed("its program does not match the sum taken when it was staged");
  std::printf(REKIT_LOG "launcher: update: updating the launcher to %s\n", upgrades::update::plain_version(s.tag).c_str());
  std::error_code ec;
  std::string restart;
  switch (way) {
#if defined(__APPLE__)
    case AutoWay::kMacApp: {  // the two Contents exchanged in one step (the Dock keeps the folder); the old one set aside
      if (renamex_np((staged / "Contents").c_str(), (target / "Contents").c_str(), RENAME_SWAP) != 0)
        return failed(std::string("its Contents could not be exchanged: ") + std::strerror(errno));
      const fs::path old = fs::u8path(s.target + ".old");
      if (fs::is_regular_file(old, ec)) fs::remove(old, ec);
      else if (fs::is_regular_file(old / "Contents" / "MacOS" / sdlfe::family::get().program, ec)) take_old_app(old, s.target, dir);
      fs::rename(staged, old, ec);
      if (ec) take_old_app(staged, s.target, dir);
      utimes(target.c_str(), nullptr);
      restart = (target / "Contents" / "MacOS" / sdlfe::family::get().program).string();
      break;
    }
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
    case AutoWay::kAppImage: {
      const fs::path old = fs::u8path(s.target + ".old");
      fs::remove(old, ec);
      fs::rename(target, old, ec);
      if (ec) return failed("the running AppImage could not be moved aside (" + ec.message() + ")");
      fs::rename(staged, target, ec);
      if (ec) {
        const std::string m = ec.message();
        fs::rename(old, target, ec);
        return failed("the new AppImage could not be put in place (" + m + ")");
      }
      restart = target.string();
      break;
    }
#endif
#if defined(_WIN32)
    case AutoWay::kPortable: {
      const Installed in = put_portable(staged, target);
      if (!in.ok) return failed(in.words);
      restart = in.restart;
      break;
    }
#endif
    default: return drop_stage(dir, "this system has no such way"), false;
  }
  fs::remove(stage_note(dir), ec);
  write_update_note(dir, own_version(), upgrades::update::plain_version(s.tag), true);
  std::printf(REKIT_LOG "launcher: update: %s put in place in %llu ms: starting it\n", s.tag.c_str(), static_cast<unsigned long long>(SDL_GetTicks() - t0));
  std::fflush(stdout);
  if (sdlfe::family::env("UPDATE_NO_RESTART")) return true;  // checks: nothing started
  std::vector<std::string> args(argv + 1, argv + argc);
#if !defined(_WIN32)
  std::vector<char*> av = {const_cast<char*>(restart.c_str())};
  for (std::string& a : args) av.push_back(a.data());
  av.push_back(nullptr);
  RunLog::hand_over();          // BT-199: its own stdout and stderr, not our log's pipes, which end here
  keep_files_from_children();  // nor any other file of ours
  execv(restart.c_str(), av.data());
  const int why_not = errno;
  RunLog::take_back();
  std::printf(REKIT_LOG "launcher: update: the new copy could not be started (%s): this one goes on\n", std::strerror(why_not));
  return false;
#else
  return start_detached(restart, args);
#endif
}

void apply_stage_at_exit(const std::string& dir) {
#if defined(_WIN32)
  Stage s;
  if (!read_stage(dir, &s) || s.way != "setup" || s.started) return;
  std::string why;
  if (auto_way(&why) != AutoWay::kSetup || !settings::on(settings::kAutoUpdateLauncher)) return drop_stage(dir, why.empty() ? "update_launcher_automatically is off" : why);
  if (upgrades::update::compare_versions(s.tag, self_version()) <= 0) return drop_stage(dir, "not newer than this copy");
  if (stage_withdrawn(dir, s)) return drop_stage(dir, "it was taken back");
  if (rekit::sha256_path_hex(fs::u8path(s.staged)) != s.sha256) return note_failed(dir, s.tag, s.target), drop_stage(dir, "its Setup does not match the sum taken when it was staged");
  std::vector<std::string> args;
  if (const char* a = sdlfe::family::env("UPDATE_SETUP_ARGS"); a && *a) {  // checks: the twin's scratch folders
    const std::string all = a;
    for (size_t at = 0; at < all.size();) {
      const size_t nl = std::min(all.find('\n', at), all.size());
      if (nl > at) args.push_back(all.substr(at, nl - at));
      at = nl + 1;
    }
  } else {
    args = {"/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CURRENTUSER", "/DIR=" + own_folder()};
  }
  // The Setup waits for this process to end (installer.iss, the running mutex), and opens the launcher at its end
  // if a start came while it ran.
  std::error_code ec;
  fs::remove(reopen_note(dir), ec);
  args.push_back("/AFTEREXIT");
  args.push_back("/REOPENIF=" + reopen_note(dir).u8string());
  if (!start_detached(s.staged, args)) return note_failed(dir, s.tag, s.target), drop_stage(dir, "its Setup could not be started");
  if (s.small_setup) note_small_started(dir, s.tag, s.target);
  s.started = true;
  write_stage(dir, s);
  write_update_note(dir, own_version(), upgrades::update::plain_version(s.tag), true);
  std::printf(REKIT_LOG "launcher: update: %s's Setup started silently at exit\n", s.tag.c_str());
#else
  (void)dir;
#endif
}

bool program_running(const std::string& path) {
  std::error_code ec;
  const fs::path want = fs::weakly_canonical(fs::u8path(path), ec);
#if defined(__APPLE__)
  std::vector<pid_t> pids(4096);
  const int bytes = proc_listpids(PROC_UID_ONLY, getuid(), pids.data(), static_cast<int>(pids.size() * sizeof(pid_t)));
  for (int i = 0; i < bytes / static_cast<int>(sizeof(pid_t)); ++i) {
    char buf[PROC_PIDPATHINFO_MAXSIZE];
    if (pids[i] > 0 && proc_pidpath(pids[i], buf, sizeof buf) > 0 && fs::weakly_canonical(fs::path(buf), ec) == want) return true;
  }
  return false;
#elif defined(_WIN32)
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  PROCESSENTRY32W e{};
  e.dwSize = sizeof e;
  bool found = false;
  for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e)) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
    if (!h) continue;
    wchar_t buf[4096];
    DWORD n = 4096;
    if (QueryFullProcessImageNameW(h, 0, buf, &n)) found = fs::weakly_canonical(fs::path(std::wstring(buf, n)), ec) == want;
    CloseHandle(h);
  }
  CloseHandle(snap);
  return found;
#else
  const uid_t me = getuid();
  for (const auto& e : fs::directory_iterator("/proc", ec)) {
    const std::string name = e.path().filename().string();
    if (name.empty() || name.find_first_not_of("0123456789") != std::string::npos) continue;
    struct stat st {};
    if (stat(e.path().c_str(), &st) != 0 || st.st_uid != me) continue;
    std::error_code e2;
    const fs::path exe = fs::read_symlink(e.path() / "exe", e2);
    if (!e2 && fs::weakly_canonical(exe, e2) == want) return true;
  }
  return false;
#endif
}

}  // namespace sdlfe
