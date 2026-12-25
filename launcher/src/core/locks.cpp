#include "core/locks.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace sdlfe::core {
namespace fs = std::filesystem;

namespace {
constexpr const char* kCounts = "changed";
std::string file_name(const std::string& name) {
  std::string s = name;
  for (char& c : s)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) c = '_';
  return s;
}
// "game-" keeps a game's key off the names of the locks that are no game's.
std::string of_game(const std::string& key) { return "game-" + file_name(key); }
}  // namespace

// An open file of the folder's, and the lock on it. Not passed on to a program started from here (O_CLOEXEC; a Windows
// handle isn't, unless asked), so a game that outlives the launcher holds nothing.
struct Locks::File {
#if defined(_WIN32)
  HANDLE h = INVALID_HANDLE_VALUE;
#else
  int fd = -1;
#endif
  How how = kShared;
  bool says = false;  // its text is ours to take out again
  std::function<void()> freed;  // once it is

  File() = default;
  File(const File&) = delete;
  File& operator=(const File&) = delete;
  ~File() {
    if (says) write("");
#if defined(_WIN32)
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
#else
    if (fd >= 0) ::close(fd);
#endif
    if (freed) freed();
  }

  bool open(const std::string& at, std::string* why) {
#if defined(_WIN32)
    h = CreateFileW(fs::path(at).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) *why = "error " + std::to_string(GetLastError());
    return h != INVALID_HANDLE_VALUE;
#else
    fd = ::open(at.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) *why = std::strerror(errno);
    return fd >= 0;
#endif
  }

  enum Try { kGot, kHeld, kNone };  // kNone: the system can't lock here
  Try lock(How want, std::string* why) {
#if defined(_WIN32)
    OVERLAPPED at{};
    at.OffsetHigh = 0x40000000;  // one byte far past the text: a lock keeps others from reading what it covers
    if (LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY | (want == kAlone ? LOCKFILE_EXCLUSIVE_LOCK : 0), 0, 1, 0, &at)) return how = want, kGot;
    const DWORD e = GetLastError();
    if (e == ERROR_LOCK_VIOLATION || e == ERROR_IO_PENDING) return kHeld;
    return *why = "error " + std::to_string(e), kNone;
#else
    int r = 0;
    do r = ::flock(fd, (want == kAlone ? LOCK_EX : LOCK_SH) | LOCK_NB);
    while (r != 0 && errno == EINTR);
    if (r == 0) return how = want, kGot;
    if (errno == EWOULDBLOCK) return kHeld;
    return *why = std::strerror(errno), kNone;
#endif
  }

  std::string read() const {
    char b[4096];
#if defined(_WIN32)
    DWORD n = 0;
    OVERLAPPED at{};
    if (!ReadFile(h, b, sizeof b, &n, &at)) n = 0;
#else
    const ssize_t r = ::pread(fd, b, sizeof b, 0);
    const size_t n = r > 0 ? static_cast<size_t>(r) : 0;
#endif
    return std::string(b, n);
  }

  // Over what is there, then cut to its length: a reader never meets an empty file on the way.
  void write(const std::string& text) const {
#if defined(_WIN32)
    DWORD n = 0;
    OVERLAPPED at{};
    if (!text.empty()) WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &n, &at);
    LARGE_INTEGER end{};
    end.QuadPart = static_cast<LONGLONG>(text.size());
    if (SetFilePointerEx(h, end, nullptr, FILE_BEGIN)) SetEndOfFile(h);
#else
    if (!text.empty() && ::pwrite(fd, text.data(), text.size(), 0) < 0) return;
    if (::ftruncate(fd, static_cast<off_t>(text.size())) != 0) return;
#endif
  }
};

Locks::~Locks() {
  for (auto& [name, f] : mine_)
    if (const std::shared_ptr<File> x = f.lock()) x->freed = nullptr;
}

std::string Locks::path(const std::string& name) const { return (fs::path(folder_) / kFolder / (name + (name == kCounts ? "" : ".lock"))).string(); }

LockGot Locks::take(const std::string& name, How how, int wait_ms, const char* doing) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
  for (;; std::this_thread::sleep_for(std::chrono::milliseconds(10))) {
    std::lock_guard<std::recursive_mutex> g(m_);
    if (folder_.empty()) return {};
    if (const std::shared_ptr<File> had = mine_[name].lock()) return {had, false, false, ""};
    auto f = std::make_shared<File>();
    std::string why;
    std::error_code ec;
    fs::create_directories(fs::path(folder_) / kFolder, ec);
    const File::Try got = f->open(path(name), &why) ? f->lock(how, &why) : File::kNone;
    if (got == File::kGot) {
      mine_[name] = f;
      if (how == kAlone && *doing) {
#if defined(_WIN32)
        const unsigned long pid = GetCurrentProcessId();
#else
        const long pid = static_cast<long>(::getpid());
#endif
        f->says = true, f->write(std::to_string(pid) + "\t" + doing + "\n");
      }
      return {f, false, false, ""};
    }
    if (got == File::kNone) {
      if (!std::exchange(said_, true))
        std::printf(REKIT_LOG "launcher: locks: none in %s (%s): two launchers at once are not kept apart\n", (fs::path(folder_) / kFolder).string().c_str(), why.c_str());
      return {};
    }
    if (std::chrono::steady_clock::now() < until) continue;
    LockGot no;
    no.refused = true, no.shared = how == kAlone && f->lock(kShared, &why) == File::kGot;
    std::string said = f->read();
    if (const size_t t = said.find('\t'); t != std::string::npos) {
      said = said.substr(t + 1, said.find('\n') - t - 1);
      for (const char* known : {kInstalled, kUpdated, kRemoved, kSetUp, kMoved})  // anyone may write there: no words but ours are shown
        if (said == known) no.doing = said;
    }
    return no;
  }
}

LockGot Locks::change(const std::string& game, const char* doing) {
  LockGot got = take(of_game(game), kAlone, 250, doing);
  if (got.refused && !got.shared) {
    std::lock_guard<std::recursive_mutex> g(m_);
    others_[game] = got.doing;
  }
  if (!got.hold) return got;
  // The count goes up when the last of these goes, once the lock itself is free: whoever looks then finds it so.
  const auto file = std::static_pointer_cast<File>(got.hold);
  if (!file->freed) {
    file->freed = [this, game, in = folder_] {
      if (in == folder()) raise(game);
    };
    raise(game);
  }
  return got;
}

LockGot Locks::mend(const std::string& game) {
  LockGot got = take(of_game(game), kAlone, 250, kUpdated);
  if (got.refused && !got.shared) {
    std::lock_guard<std::recursive_mutex> g(m_);
    others_[game] = got.doing;
  }
  return got;
}

LockGot Locks::play(const std::string& game) {
  LockGot got = take(of_game(game), kShared, 250);
  if (got.refused) {
    std::lock_guard<std::recursive_mutex> g(m_);
    others_[game] = got.doing;
  }
  return got;
}

LockGot Locks::download(const std::string& game) { return take(of_game(game) + ".download", kAlone, 250, kUpdated); }
LockGot Locks::own_update(int wait_ms) { return take("update", kAlone, wait_ms); }

bool Locks::open(const std::string& data_folder, int wait_ms) {
  bool moved = false;
  {
    std::lock_guard<std::recursive_mutex> g(m_);
    if (folder_ != data_folder) {
      moved = true;
      folder_ = data_folder;
      mine_.clear(), others_.clear(), owed_.clear(), said_ = false;
      seen_ = counts();
    }
    open_.reset();
  }
  LockGot got = take("open", kShared, wait_ms);
  if (!got.refused && window_ && moved && !only_window(0)) std::printf(REKIT_LOG "launcher: locks: another launcher has its window in %s too\n", folder_.c_str());
  std::lock_guard<std::recursive_mutex> g(m_);
  open_ = std::move(got.hold);
  return !got.refused;
}

bool Locks::only_window(int wait_ms) {
  LockGot got = take("window", kAlone, wait_ms);
  std::lock_guard<std::recursive_mutex> g(m_);
  window_ = std::move(got.hold);
  return !got.refused;
}

void Locks::window_closed() {
  std::lock_guard<std::recursive_mutex> g(m_);
  window_.reset();
}

// From shared to alone is no single step (flock lets go in between), so only one launcher at a time tries it: the one that
// has move.lock. Every other one only ever shares open.lock, so the shared hold is always to be had again.
LockGot Locks::everything() {
  LockGot gate = take("move", kAlone, 250);
  if (gate.refused || !gate.hold) return gate;
  open_.reset();
  LockGot got = take("open", kAlone, 250);
  if (got.refused) return open(folder_), got;
  struct All {
    Locks* locks;
    LockHold gate, open;
    std::string folder;
    ~All() {
      open.reset();
      if (locks->folder() == folder) locks->open(folder);  // not moved: open in it as before
    }
  };
  LockGot all;
  all.hold = std::shared_ptr<All>(new All{this, std::move(gate.hold), std::move(got.hold), folder_});
  return all;
}

bool Locks::elsewhere(const std::string& game, std::string* doing) const {
  std::lock_guard<std::recursive_mutex> g(m_);
  const auto at = others_.find(game);
  if (at == others_.end()) return false;
  if (doing) *doing = at->second;
  return true;
}

bool Locks::look(const std::string& game) {
  const std::string name = of_game(game);
  std::shared_ptr<File> had;  // let go of outside the maps' mutex: it may be the last, and says so then
  {
    std::lock_guard<std::recursive_mutex> g(m_);
    std::error_code ec;
    if (folder_.empty() || (had = mine_[name].lock()) || !fs::exists(path(name), ec)) return others_.erase(game), false;
  }
  const LockGot got = take(name, kShared, 0);
  std::lock_guard<std::recursive_mutex> g(m_);
  if (!got.refused) return others_.erase(game), false;
  others_[game] = got.doing;
  return true;
}

std::vector<std::string> Locks::news() {
  std::vector<std::string> owed, look_at;
  {
    std::lock_guard<std::recursive_mutex> g(m_);
    if (folder_.empty()) return {};
    owed.swap(owed_);
  }
  for (const std::string& game : owed) raise(game);
  {
    std::lock_guard<std::recursive_mutex> g(m_);
    for (const auto& [game, doing] : others_) look_at.push_back(game);
    for (const auto& [game, n] : counts())
      if (std::string& was = seen_[game]; was != n) was = n, look_at.push_back(game);
  }
  std::sort(look_at.begin(), look_at.end());
  look_at.erase(std::unique(look_at.begin(), look_at.end()), look_at.end());
  std::vector<std::string> out;
  for (const std::string& game : look_at) {
    const bool had = elsewhere(game);
    if (!look(game) || !had) out.push_back(game);  // one still at it is no news
  }
  return out;
}

std::map<std::string, std::string> Locks::counts() const {
  std::map<std::string, std::string> out;
  std::error_code ec;
  if (folder_.empty() || !fs::exists(path(kCounts), ec)) return out;
  File f;
  std::string why;
  if (!f.open(path(kCounts), &why)) return out;
  const std::string text = f.read();
  for (size_t at = 0, end; (end = text.find('\n', at)) != std::string::npos; at = end + 1) {
    const std::string line = text.substr(at, end - at);
    if (const size_t t = line.find('\t'); t != std::string::npos && t > 0) out[line.substr(0, t)] = line.substr(t + 1);
  }
  return out;
}

bool Locks::raise_now(const std::string& game) {
  std::lock_guard<std::recursive_mutex> one(saving_);
  const LockGot got = take("launcher", kAlone, 250);
  if (got.refused) return false;
  std::lock_guard<std::recursive_mutex> g(m_);
  auto all = counts();
  std::string& n = all[game];
  const bool mine = seen_[game] == n;  // else another raised it since: still news
  n = std::to_string(std::strtoull(n.c_str(), nullptr, 10) + 1);
  if (mine) seen_[game] = n;
  std::string text, why;
  for (const auto& [key, count] : all) text += key + "\t" + count + "\n";
  if (File f; text.size() < 4096 && f.open(path(kCounts), &why)) f.write(text);
  return true;
}

void Locks::raise(const std::string& game) {
  if (raise_now(game)) return;
  std::lock_guard<std::recursive_mutex> g(m_);
  owed_.push_back(game);
}

bool Locks::save(std::function<void()> write) {
  std::lock_guard<std::recursive_mutex> one(saving_);
  if (!kept_.empty()) return kept_.push_back(std::move(write)), write_kept();  // in their order
  const LockGot got = take("launcher", kAlone, kSaveWaitMs);
  if (!got.refused) return write(), true;
  std::printf(REKIT_LOG "launcher: locks: another launcher has the settings: a change is kept, and saved once it lets go\n");
  kept_.push_back(std::move(write));
  return false;
}

bool Locks::save_now(const std::function<void()>& write) {
  std::lock_guard<std::recursive_mutex> one(saving_);
  const LockGot got = take("launcher", kAlone, kept_.empty() ? kSaveWaitMs : 0);
  if (got.refused) return false;
  return write(), true;
}

bool Locks::saves_kept() const {
  std::lock_guard<std::recursive_mutex> one(const_cast<std::recursive_mutex&>(saving_));
  return !kept_.empty();
}

bool Locks::write_kept() {
  std::lock_guard<std::recursive_mutex> one(saving_);
  if (kept_.empty()) return false;
  const LockGot got = take("launcher", kAlone, 0);
  if (got.refused) return false;
  const auto all = std::exchange(kept_, {});
  for (const auto& write : all) write();
  std::printf(REKIT_LOG "launcher: locks: %zu kept changes saved\n", all.size());
  return true;
}

void Locks::write_kept_at_end() {
  std::lock_guard<std::recursive_mutex> one(saving_);
  if (kept_.empty()) return;
  const LockGot got = take("launcher", kAlone, kSaveWaitMs);
  const auto all = std::exchange(kept_, {});
  for (const auto& write : all) write();
  std::printf(REKIT_LOG "launcher: locks: %zu kept changes saved at the end%s\n", all.size(), got.refused ? ", the other launcher still at it" : "");
}

}  // namespace sdlfe::core
