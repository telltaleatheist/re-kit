#include "file_list.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <exception>
#include <mutex>
#include <thread>

#include "../narrow.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace rekit::sdl::detail {
namespace {

constexpr auto kEvery = 2s;        // the places, and a folder that reads quickly, looked at again
constexpr auto kQuick = 300ms;     // a folder that took longer isn't read again by itself
constexpr auto kSlow = 4s;         // then the list says so
constexpr auto kPublish = 200ms;   // a big folder's rows shown as they come
constexpr size_t kMost = 200000;   // rows

std::string u8(const fs::path& p) {
  try {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
  } catch (const std::exception&) {
    return kUnnarrowed;
  }
}
std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool ends(const std::string& s, const std::string& x) { return s.size() > x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0; }

bool system_only(const fs::directory_entry& e, const std::string& name) {  // hidden: never a player's download
  if (name.rfind('.', 0) == 0) return true;
#if defined(_WIN32)
  const DWORD a = GetFileAttributesW(e.path().c_str());
  return a != INVALID_FILE_ATTRIBUTES && (a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
#else
  (void)e;
  return false;
#endif
}

bool row_before(const ListRow& a, const ListRow& b) {
  if (a.kind != b.kind) return a.kind < b.kind;
  const std::string x = lower(a.name), y = lower(b.name);
  return x != y ? x < y : a.name < b.name;
}

}  // namespace

bool shown(const ListFilter& f, const std::string& name) {
  if (f.folders_only) return false;
  if (f.endings.empty() && f.names.empty()) return true;
  const std::string n = lower(name);
  return std::any_of(f.endings.begin(), f.endings.end(), [&](const std::string& e) { return ends(n, e); }) ||
         std::find(f.names.begin(), f.names.end(), n) != f.names.end();
}

// One folder's read, on its own thread. The thread holds only this.
struct FileList::Read {
  fs::path dir;
  ListFilter filter;
  bool again = false;  // the folder shown, looked at again
  std::atomic<bool> stop{false};
  std::mutex m;
  std::vector<ListRow> rows;  // sorted; more may come until `done`
  bool fresh = false, done = false;
  std::error_code failed;
  fs::path real;
  Clock::time_point began = Clock::now();
  Clock::duration took{};

  void publish(std::vector<ListRow> all, bool last) {
    std::sort(all.begin(), all.end(), row_before);
    std::lock_guard<std::mutex> g(m);
    rows = std::move(all), fresh = true;
    if (last) done = true, took = Clock::now() - began;
  }
  void run() {
    std::error_code ec;
    std::vector<ListRow> all;
    std::vector<fs::directory_entry> links;  // last: one may lead to a drive that doesn't answer
    const auto add = [&](const fs::directory_entry& e, bool folder) {
      ListRow r;
      r.name = u8(e.path().filename()), r.path = e.path(), r.kind = folder ? ListRow::kFolder : ListRow::kFile;
      if (!folder) {
        if (!shown(filter, r.name)) return;
        std::error_code x;
        r.size = e.file_size(x);
        if (x) r.size = 0;
      }
      all.push_back(std::move(r));
    };
    Clock::time_point said = began;
    auto it = fs::directory_iterator(dir, ec);
    for (; !ec && it != fs::directory_iterator() && !stop && all.size() < kMost; it.increment(ec)) {
      std::error_code x;
      if (system_only(*it, u8(it->path().filename()))) continue;
      if (it->is_symlink(x)) links.push_back(*it);
      else if (it->is_directory(x)) add(*it, true);
      else if (it->is_regular_file(x)) add(*it, false);
      if (!again && Clock::now() - said > kPublish) publish(all, false), said = Clock::now();
    }
    if (ec) {
      std::lock_guard<std::mutex> g(m);
      failed = ec, done = true, took = Clock::now() - began;
      return;
    }
    if (!links.empty() && !again) publish(all, false);
    for (const fs::directory_entry& e : links) {
      if (stop) return;
      std::error_code x;
      const fs::file_status s = fs::status(e.path(), x);  // one that leads nowhere, or round in a ring, has no status
      if (!x && fs::is_directory(s)) add(e, true);
      else if (!x && fs::is_regular_file(s)) add(e, false);
    }
    const fs::path r = fs::canonical(dir, ec);
    {
      std::lock_guard<std::mutex> g(m);
      real = ec ? dir : r;
    }
    publish(std::move(all), true);
  }
};

struct FileList::Asked {
  std::mutex m;
  std::vector<Place> places;  // first without the drives, which may be waited for
  bool fresh = false, done = false;
};

void FileList::open(const ListFilter& filter, Ask places) {
  if (filter.folders_only != filter_.folders_only) levels_.clear();
  filter_ = filter, ask_ = std::move(places), says_.clear(), slow_said_ = false;
  places_at_ = Clock::now();
  if (!asked_) ask_places();
  if (levels_.empty()) return show_places();
  rows_ = levels_.back().rows, at_ = 0;
  for (size_t i = 0; i < rows_.size(); ++i)
    if (rows_[i].path == levels_.back().at && rows_[i].kind != ListRow::kUse) at_ = static_cast<int>(i);
  start(levels_.back().whole);
}

void FileList::close() {
  if (!levels_.empty() && at_ < static_cast<int>(rows_.size())) levels_.back().at = rows_[static_cast<size_t>(at_)].path;
  if (reading_ && !levels_.empty()) levels_.pop_back();  // never read: not come back to
  if (read_) read_->stop = true;
  read_.reset(), reading_ = false;
}

void FileList::ask_places() {
  asked_ = std::make_shared<Asked>();
  std::thread([a = asked_, ask = ask_, first = places_.empty()] {
    for (const bool drives : {false, true}) {
      if (!drives && !first) continue;
      std::vector<Place> got;
      try {
        got = ask(drives);
      } catch (const std::exception&) {
      }
      std::lock_guard<std::mutex> g(a->m);
      a->places = std::move(got), a->fresh = true, a->done = drives;
    }
  }).detach();
}

// `again`: the folder shown, read once more, its rows staying meanwhile.
void FileList::start(bool again) {
  if (read_) read_->stop = true;
  read_ = std::make_shared<Read>();
  read_->dir = levels_.back().from.path, read_->filter = filter_, read_->again = again;
  reading_ = !again, slow_said_ = false;
  std::thread([r = read_, wait = before_read()] {
    try {
      if (wait) wait(r->dir);
      r->run();
    } catch (const std::exception&) {
      std::lock_guard<std::mutex> g(r->m);
      r->failed = std::make_error_code(std::errc::io_error), r->done = true;
    }
  }).detach();
}

// The rows, the selection staying on what it was on.
void FileList::show(std::vector<ListRow> rows) {
  if (!levels_.empty() && filter_.folders_only) {
    ListRow use;
    use.kind = ListRow::kUse, use.name = "USE THIS FOLDER", use.path = levels_.back().from.path;
    rows.insert(rows.begin(), use);
  }
  const bool had = at_ >= 0 && at_ < static_cast<int>(rows_.size());
  const fs::path on = had ? rows_[static_cast<size_t>(at_)].path : fs::path();
  rows_ = std::move(rows);
  const auto same = std::find_if(rows_.begin(), rows_.end(), [&](const ListRow& r) { return had && r.path == on; });
  at_ = same != rows_.end() ? static_cast<int>(same - rows_.begin()) : std::clamp(at_, 0, std::max(0, static_cast<int>(rows_.size()) - 1));
}

void FileList::show_places() {
  std::vector<ListRow> r;
  for (const Place& p : places_) {
    ListRow x;
    x.kind = ListRow::kPlace, x.name = p.name, x.path = p.path;
    r.push_back(x);
  }
  show(std::move(r));
}

void FileList::leave_drive(const std::string& says) {
  if (read_) read_->stop = true;
  read_.reset(), reading_ = false;
  levels_.clear(), rows_.clear(), at_ = 0;
  show_places();
  says_ = says;
}

bool FileList::take_read() {
  std::vector<ListRow> rows;
  bool fresh = false, done = false;
  std::error_code failed;
  fs::path real;
  {
    std::lock_guard<std::mutex> g(read_->m);
    fresh = read_->fresh, done = read_->done, failed = read_->failed, real = read_->real;
    if (fresh) rows = std::move(read_->rows), read_->fresh = false, read_->rows.clear();
    if (done) took_ = read_->took;
  }
  if (!fresh && !done) return false;
  const bool again = read_->again;
  if (done) read_.reset(), read_at_ = Clock::now();
  if (failed) {
    const Level gone = levels_.back();
    const std::string name = gone.from.name;
    if (again) {
      if (levels_.size() == 1) leave_drive(name + " can't be read any more. If it was taken out, put it back in.");
      else back(), says_ = name + " can't be read any more.";
      return true;
    }
    reading_ = false;
    back();
#if defined(__APPLE__)
    if (failed == std::errc::operation_not_permitted) {  // the player said no, or macOS was told to
      says_ = name + " can't be opened: macOS doesn't allow it. System Settings, Privacy & Security, Files and Folders changes that.";
      return true;
    }
#endif
    says_ = name + " can't be opened: " +
            (failed == std::errc::permission_denied ? std::string("this account isn't allowed to read it.")
             : failed == std::errc::no_such_file_or_directory || failed == std::errc::no_such_device ? "it is no longer there."
                                                                                                     : "it can't be read (" + failed.message() + ").");
    return true;
  }
  if (done && !again) {  // a link that leads back to a folder it is in: that one, so nobody goes round and round
    for (size_t i = 0; i + 1 < levels_.size(); ++i)
      if (levels_[i].real == real) {
        const std::string name = levels_.back().from.name;
        levels_.resize(i + 1);
        reading_ = false, rows_ = levels_.back().rows, at_ = 0;
        says_ = name + " leads back to this folder.";
        return true;
      }
  }
  if (done) levels_.back().real = real;
  if (done && slow_said_) says_.clear();
  const std::vector<ListRow> was = rows_;
  show(std::move(rows));
  levels_.back().rows = rows_, levels_.back().whole = levels_.back().whole || done;
  reading_ = !done && reading_;
  return !again || rows_ != was;
}

bool FileList::tick(Clock::time_point now) {
  bool changed = read_ && take_read();
  if (asked_) {
    std::vector<Place> got;
    bool fresh = false, done = false;
    {
      std::lock_guard<std::mutex> g(asked_->m);
      fresh = asked_->fresh, done = asked_->done, asked_->fresh = false;
      if (fresh) got = std::move(asked_->places);
    }
    if (done) asked_.reset(), places_at_ = now;
    if (fresh) {
      const std::vector<Place> was = std::move(places_);
      places_ = std::move(got);
      const auto there = [](const std::vector<Place>& l, const Place& x) {
        return std::any_of(l.begin(), l.end(), [&](const Place& p) { return p.path == x.path && p.name == x.name; });
      };
      if (levels_.empty()) {
        if (places_.size() != was.size() || !std::all_of(places_.begin(), places_.end(), [&](const Place& p) { return there(was, p); }))
          show_places(), changed = true;
      } else {
        const Place on{levels_.front().from.name, levels_.front().from.path};
        if (there(was, on) && !there(places_, on)) leave_drive(on.name + " was taken out."), changed = true;
      }
    }
  } else if (ask_ && now - places_at_ > kEvery) {
    ask_places();
  }
  if (read_ && !slow_said_ && now - read_->began > kSlow) {
#if defined(__APPLE__)
    const char* then = " isn't answering yet. If macOS asks whether to allow it, answer there. You can also go back.";
#else
    const char* then = " isn't answering. You can go back and pick another place.";
#endif
    slow_said_ = true, says_ = levels_.back().from.name + then, changed = true;
  } else if (!read_ && !levels_.empty() && took_ < kQuick && now - read_at_ > kEvery) {
    start(true);
  }
  return changed;
}

void FileList::move(int by) { select(at_ + by); }
void FileList::select(int row) { at_ = std::clamp(row, 0, std::max(0, static_cast<int>(rows_.size()) - 1)); }

bool FileList::press(fs::path* path) {
  if (at_ < 0 || at_ >= static_cast<int>(rows_.size())) return false;
  const ListRow r = rows_[static_cast<size_t>(at_)];
  says_.clear();
  if (r.kind == ListRow::kFile || r.kind == ListRow::kUse) return *path = r.path, true;
  if (!levels_.empty()) levels_.back().at = r.path;
  Level l;
  l.from = r;
  levels_.push_back(l);
  rows_.clear(), at_ = 0;
  start(false);
  return false;
}

bool FileList::back() {
  says_.clear();
  if (levels_.empty()) return false;
  const fs::path left = levels_.back().from.path;
  slow_said_ = false;
  if (read_) read_->stop = true;
  read_.reset(), reading_ = false;
  levels_.pop_back();
  rows_.clear(), at_ = 0;
  if (levels_.empty()) show_places();
  else rows_ = levels_.back().rows, read_at_ = Clock::now();
  for (size_t i = 0; i < rows_.size(); ++i)
    if (rows_[i].path == left && rows_[i].kind != ListRow::kUse) at_ = static_cast<int>(i);
  if (!levels_.empty() && !levels_.back().whole) start(false);  // left before all of it was read
  return true;
}

std::string FileList::where() const { return levels_.empty() ? std::string() : u8(levels_.back().from.path); }

std::vector<fs::path> picked_files(const fs::path& file) {
  std::vector<fs::path> out = {file};
  if (lower(u8(file.extension())) != ".cue") return out;
  std::error_code ec;
  for (auto it = fs::directory_iterator(file.parent_path(), ec); !ec && it != fs::directory_iterator(); it.increment(ec))
    if (it->path() != file && it->path().stem() == file.stem()) out.push_back(it->path());
  return out;
}

std::string stamp(const fs::path& file) {
  std::error_code ec;
  if (!fs::is_regular_file(file, ec)) return {};
  const uint64_t size = fs::file_size(file, ec);
  if (ec) return {};
  const auto t = fs::last_write_time(file, ec).time_since_epoch().count();
  return ec ? std::string() : std::to_string(size) + " " + std::to_string(static_cast<long long>(t));
}

namespace {
// Windows: another program has it open for writing (Explorer's copy sets the whole size first).
bool being_written(const fs::path& file) {
#if defined(_WIN32)
  const HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_SHARING_VIOLATION;
  CloseHandle(h);
#else
  (void)file;
#endif
  return false;
}
}  // namespace

bool wait_settled(const fs::path& file, const std::function<bool(uint64_t)>& go_on, const Settle& s) {
  std::error_code ec;
  std::string was = stamp(file);
  if (was.empty()) return true;
  if (fs::file_time_type::clock::now() - fs::last_write_time(file, ec) > s.old && !being_written(file)) return true;
  auto since = std::chrono::steady_clock::now();
  for (;;) {
    if (!go_on(fs::file_size(file, ec))) return false;
    std::this_thread::sleep_for(50ms);
    const std::string now = stamp(file);
    if (now.empty()) return true;
    const auto t = std::chrono::steady_clock::now();
    if (now != was) was = now, since = t;
    else if (t - since >= (being_written(file) ? s.held : s.quiet)) return true;
  }
}

}  // namespace rekit::sdl::detail
