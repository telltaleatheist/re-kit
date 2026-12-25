#include "rekit/search.h"

#include "rekit/archive.h"
#include "rekit/places.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include "narrow.h"
#include "search_stop.h"
#include "source_modules.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>
#endif

namespace rekit {
namespace fs = std::filesystem;
namespace {

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
std::string trimmed(std::string s) {
  while (!s.empty() && (s.back() == '/' || s.back() == '\\' || s.back() == ' ')) s.pop_back();
  return s;
}
#if !defined(_WIN32)
// A folder's entries, those whose names are text.
std::vector<std::string> entries(const std::string& dir) {
  std::vector<std::string> out;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    std::string at;
    if (narrow(it->path(), &at)) out.push_back(at);
  }
  return out;
}
#endif

std::string parent(const std::string& p) { return fs::path(p).parent_path().string(); }

#if defined(_WIN32)
// A string value, empty when the key or value is not there. `flags` picks the
// registry view (RRF_SUBKEY_WOW6432KEY: a 32-bit installer's).
std::string reg_string(HKEY root, const std::string& key, const char* name, DWORD flags) {
  char buf[1024];
  DWORD size = sizeof(buf);
  if (RegGetValueA(root, key.c_str(), name, RRF_RT_REG_SZ | flags, nullptr, buf, &size) != ERROR_SUCCESS) return {};
  return buf;
}
std::string win(std::string n) {
  for (char& c : n) c = c == '/' ? '\\' : c;
  return n;
}
#endif

bool ends(const std::string& s, const char* suffix) {
  const std::string x(suffix);
  return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}
bool image_name(const std::string& l) { return ends(l, ".iso") || ends(l, ".bin") || ends(l, ".img") || ends(l, ".nrg"); }

// One of the game's own endings (SearchHints::endings).
bool named_ending(const SearchHints& h, const std::string& lname) {
  return std::any_of(h.endings.begin(), h.endings.end(), [&](const std::string& e) {
    return !e.empty() && ends(lname, ((e[0] == '.' ? "" : ".") + lower(e)).c_str());
  });
}

constexpr size_t kMostDropIns = 200;  // a caller may read each whole, all the way down

// A folder's files and folders, as the directory gives them: names, sizes and kinds only.
struct Entry {
  std::string path, lname;
  uint64_t size = 0;
  bool dir = false;
};
std::vector<Entry> listing(const fs::path& dir) {
  std::vector<Entry> out;
  std::error_code ec;
  for (auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
       !ec && it != fs::directory_iterator() && out.size() < 200; it.increment(ec)) {
    std::error_code e;
    if (it->is_symlink(e)) continue;
    Entry en;
    std::string name;
    if (!narrow(it->path().filename(), &name) || !narrow(it->path(), &en.path)) continue;
    en.lname = lower(name);
    if (it->is_directory(e)) {
      if (name.rfind('.', 0) == 0) continue;
      en.dir = true;
    } else if (it->is_regular_file(e)) {
      en.size = it->file_size(e);
      if (e) continue;
    } else {
      continue;
    }
    out.push_back(en);
  }
  std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.lname < b.lname; });
  return out;
}

// A file that may be the game's. `rank`: 0 a known file's name and size, 1 one of the two, 2 the rest.
struct Candidate {
  std::string path;
  int rank = 2;
};

int known_rank(const SearchHints& h, const std::string& lname, uint64_t size) {
  int best = 2;
  for (const SearchHints::KnownFile& k : h.known_files) {
    const bool name = !k.name.empty() && lower(k.name) == lname, same = k.size != 0 && k.size == size;
    if ((name || k.name.empty()) && (same || k.size == 0) && (name || same)) return 0;
    if (name || same) best = 1;
  }
  return best;
}

constexpr std::chrono::hours kNoLimit{24};

// REKIT_SEARCH_STALL (checks): this folder and those in it answer nothing for a minute.
void stall_at(const fs::path& place) {
  const char* s = std::getenv("RE_KIT_TEST") ? std::getenv("REKIT_SEARCH_STALL") : nullptr;
  if (s && *s && (place == fs::path(s) || place.parent_path() == fs::path(s))) std::this_thread::sleep_for(std::chrono::minutes(1));
}
void say_left(const std::string& place) {
  if (!detail::search_stopped()) std::fprintf(stderr, "rekit: %s didn't answer in time: the search went on without it\n", place.c_str());
}

// `ask` on a thread of its own, waited for `ms` at most: false (nothing given) when it took longer.
template <class T, class Ask>
bool in_time(int ms, Ask ask, T* out) {
  struct Answer {
    std::mutex m;
    std::condition_variable cv;
    bool done = false;
    T value;
  };
  auto a = std::make_shared<Answer>();
  std::thread([a, ask, stop = detail::search_stop()] {
    detail::search_stop() = stop;
    T value;
    try {
      value = ask();
    } catch (const std::exception&) {
    }
    std::lock_guard<std::mutex> g(a->m);
    a->value = std::move(value), a->done = true;
    a->cv.notify_all();
  }).detach();
  std::unique_lock<std::mutex> g(a->m);
  if (!detail::wait_search(a->cv, g, std::chrono::steady_clock::now() + std::chrono::milliseconds(ms), [&] { return a->done; })) return false;
  *out = std::move(a->value);
  return true;
}

// The game's rules for looks on threads that may be left behind: its judges and readers run one at a time, and none once this is gone.
struct Judges {
  struct Gate {
    std::recursive_mutex m;  // a reader asks the judges itself
    std::atomic<bool> shut{false};
  };
  std::shared_ptr<Gate> gate = std::make_shared<Gate>();
  SourceRules rules;
  explicit Judges(const SourceRules& r) : rules(r) {
    for (Clue& c : rules.clues)
      c.judge = [gate = gate, judge = c.judge](const std::vector<uint8_t>& b) {
        std::lock_guard<std::recursive_mutex> g(gate->m);
        return gate->shut ? Identity{} : judge(b);
      };
    for (auto& read : rules.readers)
      read = [gate = gate, read](const std::string& path, const SourceRules& r, Found* f, std::string* refused) {
        std::lock_guard<std::recursive_mutex> g(gate->m);
        return !gate->shut && read(path, r, f, refused);
      };
  }
  Judges(const Judges&) = delete;
  Judges& operator=(const Judges&) = delete;
  ~Judges() {
    gate->shut = true;
    std::lock_guard<std::recursive_mutex> g(gate->m);  // one at work ends first
  }
};

// One drive's look for the game: its top, then its folders (BT-279).
struct DriveLook {
  SourceRules rules;
  std::string game, place;
  std::vector<std::string> others;  // the drives, not looked at again as a folder of this one
  bool disc = false;
  detail::SearchStop stop = detail::search_stop();
  std::mutex m;
  std::condition_variable cv;
  bool done = false;
  std::string top, below;

  bool ours(const std::string& at) {
    stall_at(at);
    const Found f = find_source(at, rules);
    return f.kind != Found::kNothing && f.game == game;
  }
  // The drive's folders by name: no links, none hidden.
  std::vector<std::string> folders() {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto it = fs::directory_iterator(place, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
      std::error_code e;
      std::string name, at;
      if (!it->is_symlink(e) && it->is_directory(e) && narrow(it->path().filename(), &name) && name.rfind('.', 0) != 0 && narrow(it->path(), &at)) out.push_back(at);
    }
    std::sort(out.begin(), out.end());
    return out;
  }
  void run() {
    detail::search_stop() = stop;
#if defined(_WIN32)
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);
#endif
    std::string at_top, in;
    try {
      if (ours(place)) at_top = place;
      if (at_top.empty())
        for (const std::string& at : folders())
          if (std::find(others.begin(), others.end(), at) == others.end() && ours(at)) {
            in = at;
            break;
          }
    } catch (const std::exception&) {
    }
    std::lock_guard<std::mutex> g(m);
    top = at_top, below = in, done = true;
    cv.notify_all();
  }
};

// One place's look (Downloads, a drive), read on a thread nothing waits for past its time: a network folder that stopped
// answering holds the thread, not the search.
struct PlaceLook {
  using Clock = std::chrono::steady_clock;
  SearchHints h;
  fs::path place;
  fs::path stalls;  // checks (REKIT_SEARCH_STALL): this folder answers nothing for a minute
  std::mutex m;
  std::condition_variable cv;
  std::vector<Candidate> found;
  bool opened = false, done = false, cut = false;
  Clock::time_point until;  // from the place's opening (`opened`)
  detail::SearchStop stop = detail::search_stop();

  bool late() {
    std::lock_guard<std::mutex> g(m);
    return (opened && Clock::now() >= until) || (stop && *stop);
  }
  // Every entry's name is looked at; only an image's, an archive's or a file with one of the game's endings is asked for
  // its size. No links, no hidden folders. `subs` gets the folders. False: out of time (what was read is kept).
  bool read(const fs::path& dir, std::vector<fs::path>* subs) {
    std::error_code ec;
    auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
    {
      std::lock_guard<std::mutex> g(m);
      if (!opened) opened = true, until = Clock::now() + std::chrono::milliseconds(h.place_ms);
    }
    cv.notify_all();
    if (dir == stalls) std::this_thread::sleep_for(std::chrono::minutes(1));
    std::vector<Entry> files;
    std::map<std::string, size_t> bins;  // a .bin by its stem
    std::set<std::string> cues;
    const auto stem = [](const std::string& l) { return l.substr(0, l.rfind('.')); };
    bool whole = true;
    size_t n = 0;
    for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
      if (++n % 64 == 0 && late()) {
        whole = false;
        break;
      }
      std::error_code e;
      std::string name;
      Entry en;
      if (!narrow(it->path().filename(), &name)) continue;
      en.lname = lower(name);
      const bool cue = ends(en.lname, ".cue"), bin = ends(en.lname, ".bin");
      const bool wanted = cue || image_name(en.lname) || ends(en.lname, ".zip") || ends(en.lname, ".7z") || named_ending(h, en.lname);
      if (it->is_symlink(e) || !narrow(it->path(), &en.path)) continue;
      if (it->is_directory(e)) {
        if (subs && name.rfind('.', 0) != 0) subs->push_back(it->path());
        continue;
      }
      if (!wanted || !it->is_regular_file(e)) continue;
      en.size = it->file_size(e);
      if (e) continue;
      if (bin) bins[stem(en.lname)] = files.size();
      if (cue) cues.insert(stem(en.lname));
      files.push_back(std::move(en));
    }
    std::vector<Candidate> got;
    for (const Entry& e : files) {
      int rank = known_rank(h, e.lname, e.size);
      const bool own = named_ending(h, e.lname);
      if (ends(e.lname, ".cue")) {
        // Its .bin is the track data: it is the one whose name or size is known (a cue is a few hundred bytes).
        const auto b = bins.find(stem(e.lname));
        if (b == bins.end()) continue;
        rank = std::min(rank, known_rank(h, files[b->second].lname, files[b->second].size));
      } else if (ends(e.lname, ".bin") && cues.count(stem(e.lname))) {
        continue;
      }
      if (rank < 2 || own || (h.known_files.empty() && (image_name(e.lname) || ends(e.lname, ".cue")))) got.push_back({e.path, rank});
    }
    std::sort(got.begin(), got.end(), [](const Candidate& a, const Candidate& b) { return lower(a.path) < lower(b.path); });
    std::lock_guard<std::mutex> g(m);
    found.insert(found.end(), got.begin(), got.end());
    return whole;
  }
  void run() {
#if defined(_WIN32)
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);  // no "There is no disk in the drive" box
#endif
    bool whole = false;
    try {
      std::vector<fs::path> subs;
      whole = read(place, &subs);
      std::sort(subs.begin(), subs.end());
      for (const fs::path& d : subs) {
        if (!whole) break;
        whole = !late() && read(d, nullptr);
      }
    } catch (const std::exception&) {  // what was read before it is kept
      whole = false;
    }
    std::lock_guard<std::mutex> g(m);
    opened = done = true, cut = !whole;
    cv.notify_all();
  }
};

#if defined(_WIN32)
std::vector<fs::path> known_folder(const KNOWNFOLDERID& id) {
  std::vector<fs::path> r;
  PWSTR w = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &w)) && w) r.push_back(fs::path(w));
  CoTaskMemFree(w);
  return r;
}
#endif

}  // namespace

std::vector<std::string> download_candidates(const SearchHints& h, const std::string& given) {
  std::vector<std::string> out;
  std::vector<fs::path> places;
  std::string home = given;
  const std::vector<std::string> usb = given.empty() && h.scan_usb ? usb_places() : std::vector<std::string>();
  if (const char* stand_in = std::getenv("RE_KIT_TEST") ? std::getenv("REKIT_SEARCH_HOME") : nullptr; home.empty() && stand_in && *stand_in)
    home = stand_in;
#if defined(__APPLE__)
  if (!h.mac_downloads) return out;
  if (home.empty())
    if (const char* h_env = std::getenv("HOME")) home = h_env;
  if (!home.empty()) places.push_back(fs::path(home) / "Downloads");
#else
  if (!home.empty()) {
    for (const char* n : {"Downloads", "Desktop", "Documents"}) places.push_back(fs::path(home) / n);
  } else {
#if defined(_WIN32)
    for (const KNOWNFOLDERID* id : {&FOLDERID_Downloads, &FOLDERID_Desktop, &FOLDERID_Documents})
      for (const fs::path& p : known_folder(*id)) places.push_back(p);
#else
    const char* h_env = std::getenv("HOME");
    if (h_env && *h_env)
      for (const char* n : {"Downloads", "Desktop", "Documents"}) places.push_back(fs::path(h_env) / n);
#endif
  }
#endif
  places.insert(places.end(), usb.begin(), usb.end());
  std::set<std::string> seen;
  std::vector<std::shared_ptr<PlaceLook>> looks;  // side by side: a slow one takes no time from the others
  for (const fs::path& place : places) {
    std::string at;
    if (!narrow(place, &at) || !seen.insert(at).second) continue;
    auto look = std::make_shared<PlaceLook>();
    look->h = h, look->place = place;
    if (const char* s = std::getenv("RE_KIT_TEST") ? std::getenv("REKIT_SEARCH_STALL") : nullptr; s && *s) look->stalls = s;
    std::thread([look] { look->run(); }).detach();
    looks.push_back(look);
  }
  std::vector<Candidate> all;
  const auto began = PlaceLook::Clock::now();
  const auto time = std::chrono::milliseconds(h.place_ms), grace = std::chrono::milliseconds(300);
  for (const auto& look : looks) {
    std::unique_lock<std::mutex> g(look->m);
#if defined(__APPLE__)
    detail::wait_search(look->cv, g, PlaceLook::Clock::now() + kNoLimit, [&] { return look->opened; });  // macOS asks the player about Downloads: their answer has no limit
#else
    detail::wait_search(look->cv, g, began + time + grace, [&] { return look->opened; });
#endif
    // The thread stops by itself at `until` and keeps what it read; one that hangs is left behind.
    detail::wait_search(look->cv, g, look->opened ? look->until + grace : began + time + grace, [&] { return look->done; });
    if ((!look->done || look->cut) && !detail::search_stopped()) {
      std::string at;
      narrow(look->place, &at);
      std::fprintf(stderr, "rekit: %s took over %d ms to look through: not all of it was\n", at.c_str(), h.place_ms);
    }
    all.insert(all.end(), look->found.begin(), look->found.end());
  }
  std::stable_sort(all.begin(), all.end(), [](const Candidate& a, const Candidate& b) { return a.rank < b.rank; });
  for (const Candidate& c : all)
    if (std::find(out.begin(), out.end(), c.path) == out.end()) out.push_back(c.path);
  return out;
}

std::string find_download(const SearchHints& h, const std::function<bool(const std::string&)>& accept) {
  if (!h.scan_downloads || !accept) return {};
  const auto zipped = [](const SearchHints::KnownFile& k) {
    std::string n = k.name;
    for (char& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ends(n, ".zip") || ends(n, ".7z");
  };
  const auto other = [&](const std::string& e) { return !e.empty() && !zipped({"x" + std::string(e[0] == '.' ? "" : ".") + e, 0}); };
  if (!archives_supported() && !h.known_files.empty() && std::none_of(h.endings.begin(), h.endings.end(), other) && std::all_of(h.known_files.begin(), h.known_files.end(), zipped))
    return {};
  for (const std::string& place : download_candidates(h)) {
    if (detail::search_stopped()) break;
    try {
      if (accept(place)) return place;
    } catch (const std::exception& e) {
      std::fprintf(stderr, "rekit: %s can't be looked at: %s\n", place.c_str(), e.what());
    }
  }
  return {};
}

std::vector<std::string> disc_drive_candidates(int place_ms) {
  (void)place_ms;
  std::vector<std::string> out;
  auto add = [&](const std::string& d) {
    if (!d.empty() && std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d);
  };
  if (const char* at = std::getenv("REKIT_DISC_DRIVES")) {
    for (const Entry& e : listing(at))
      if (e.dir) add(e.path);
    return out;
  }
#if defined(_WIN32)
  // An empty drive would raise the system's "There is no disk in the drive" box: the thread's error mode stops that.
  DWORD old_mode = 0;
  const BOOL moded = SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode);
  const DWORD drives = GetLogicalDrives();
  for (int i = 0; i < 26; ++i) {
    if (!(drives & (1u << i))) continue;
    const char root[4] = {static_cast<char>('A' + i), ':', '\\', 0};
    if (GetDriveTypeA(root) != DRIVE_CDROM) continue;
    // An empty drive fails here (no disc) and is skipped.
    if (GetVolumeInformationA(root, nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0)) add(root);
  }
  if (moded) SetThreadErrorMode(old_mode, nullptr);
#elif defined(__APPLE__)
  return out;
#else
  std::vector<std::string> parents;
  if (const char* user = std::getenv("USER"); user && *user) {
    parents.push_back(std::string("/media/") + user);
    parents.push_back(std::string("/run/media/") + user);
  }
  parents.push_back("/media");
  parents.push_back("/mnt");
  for (const std::string& p : parents) {
    std::vector<Entry> in;
    if (!in_time(place_ms, [p] { return stall_at(p), listing(p); }, &in)) say_left(p);
    for (const Entry& e : in)
      if (e.dir) add(e.path);
  }
#endif
  return out;
}

std::string find_on_drives(const SourceRules& rules, const std::string& game, int place_ms) {
  detail::default_modules();
  std::vector<std::string> places = disc_drive_candidates(place_ms);
  const Judges judges(rules);
  SourceRules ours = judges.rules;
  ours.readers.clear(), ours.reader_extensions.clear();
  std::vector<std::shared_ptr<DriveLook>> looks;
  const auto began = std::chrono::steady_clock::now();
  std::string mounts;
#if defined(__linux__)
  mounts = [] {
    std::ifstream f("/proc/self/mountinfo", std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }();
#endif
  for (const std::string& place : places) {
    auto look = std::make_shared<DriveLook>();
    look->rules = ours, look->game = game, look->place = place, look->others = places;
#if defined(_WIN32)
    look->disc = std::getenv("REKIT_DISC_DRIVES") == nullptr;
#else
    look->disc = disc_mounted(mounts, place);
#endif
    std::thread([look] { look->run(); }).detach();
    looks.push_back(look);
  }
  std::string below;
  for (const auto& look : looks) {
    std::unique_lock<std::mutex> g(look->m);
    if (!detail::wait_search(look->cv, g, began + std::chrono::milliseconds(place_ms) * (look->disc ? 4 : 1), [&] { return look->done; })) say_left(look->place);
    if (!look->top.empty()) return look->top;
    if (below.empty()) below = look->below;
  }
  return below;
}

std::string find_in_places(const std::vector<std::string>& places, const SourceRules& rules, const std::string& game, int place_ms) {
  detail::default_modules();
  const Judges judges(rules);
  struct Look {
    std::mutex m;
    std::condition_variable cv;
    bool answered = false, done = false, ours = false;
  };
  const auto beside = [](const std::string& p) {
    const fs::path at(p);
    return at.root_name().empty() ? at.parent_path() : at.root_path();  // on Windows the drive or the share
  };
  std::set<fs::path> dead;
  for (const std::string& place : places) {
    if (detail::search_stopped()) break;
    if (dead.count(beside(place))) continue;
    auto look = std::make_shared<Look>();
    std::thread([look, place, game, ours = judges.rules, stop = detail::search_stop()] {
      detail::search_stop() = stop;
#if defined(_WIN32)
      SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);
#endif
      bool found = false;
      try {
        stall_at(place);
        std::error_code ec;
        const fs::directory_iterator first(fs::path(place), fs::directory_options::skip_permission_denied, ec);
        {
          std::lock_guard<std::mutex> g(look->m);
          look->answered = true;
        }
        look->cv.notify_all();
        const Found f = find_source(place, ours);
        found = f.kind != Found::kNothing && f.game == game;
      } catch (const std::exception&) {
      }
      std::lock_guard<std::mutex> g(look->m);
      look->answered = look->done = true, look->ours = found;
      look->cv.notify_all();
    }).detach();
    std::unique_lock<std::mutex> g(look->m);
    using Clock = std::chrono::steady_clock;
    const auto done = [&] { return look->done; };
    const auto time = std::chrono::milliseconds(place_ms);
    bool in = detail::wait_search(look->cv, g, Clock::now() + time, [&] { return look->answered; });
    // A reader may read a whole dump: no limit.
    if (in) in = detail::wait_search(look->cv, g, rules.readers.empty() ? Clock::now() + time * 4 : Clock::now() + kNoLimit, done);
    if (!in) dead.insert(beside(place)), say_left(place);
    else if (look->ours) return place;
  }
  return {};
}

std::vector<std::string> install_candidates_in_time(const SearchHints& hints, const std::string& program_dir) {
  std::vector<std::string> out;
  if (!in_time(hints.place_ms * 4, [hints, program_dir] { return stall_at(program_dir), install_candidates(hints, program_dir); }, &out)) say_left("the installed games' folders");
  return out;
}

std::string install_of_program_value(std::string value) {
  if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
  value = trimmed(value);
  const std::string l = lower(value);
  if (l.size() > 4 && l.compare(l.size() - 4, 4, ".exe") == 0) value = parent(value);
  return value;
}

std::vector<std::string> install_candidates(const SearchHints& h, const std::string& program_dir) {
  std::vector<std::string> out;
  auto add = [&](const std::string& d) {
    if (!d.empty() && std::find(out.begin(), out.end(), d) == out.end()) out.push_back(d);
  };
  std::vector<std::string> all = h.installer_folders;
  all.insert(all.end(), h.other_folders.begin(), h.other_folders.end());
  auto installers = [&](const std::string& n) {
    return std::find(h.installer_folders.begin(), h.installer_folders.end(), n) != h.installer_folders.end();
  };
#if defined(_WIN32)
  // InstallShield's SOFTWARE\PUBLISHER\PRODUCT\VERSION values and App Paths
  // entry. A 32-bit installer on 64-bit Windows wrote the WOW6432Node view,
  // or, without admin rights, the user's VirtualStore copy.
  for (DWORD view : {static_cast<DWORD>(RRF_SUBKEY_WOW6432KEY), static_cast<DWORD>(RRF_SUBKEY_WOW6464KEY)}) {
    for (const SearchHints::RegistryValue& r : h.registry)
      add(install_of_program_value(reg_string(HKEY_LOCAL_MACHINE, "SOFTWARE\\" + r.key, r.value.c_str(), view)));
    for (const std::string& exe : h.app_paths) {
      const std::string app = "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + exe;
      add(install_of_program_value(reg_string(HKEY_LOCAL_MACHINE, app, "Path", view)));
      add(install_of_program_value(reg_string(HKEY_LOCAL_MACHINE, app, nullptr, view)));
    }
  }
  for (const char* store : {"Software\\Classes\\VirtualStore\\MACHINE\\SOFTWARE\\WOW6432Node\\",
                            "Software\\Classes\\VirtualStore\\MACHINE\\SOFTWARE\\"})
    for (const SearchHints::RegistryValue& r : h.registry)
      add(install_of_program_value(reg_string(HKEY_CURRENT_USER, store + r.key, r.value.c_str(), 0)));
  // The installer's defaults under Program Files, then the system drive's top.
  for (const char* env : {"ProgramFiles(x86)", "ProgramFiles", "ProgramW6432"})
    if (const char* pf = std::getenv(env))
      for (const std::string& n : h.installer_folders) add(std::string(pf) + "\\" + win(n));
  const char* sd = std::getenv("SystemDrive");
  const std::string drive = sd ? sd : "C:";
  for (const std::string& n : all) add(drive + "\\" + win(n));
#else
  // A Windows install under Wine, Proton or Lutris, and on the Mac CrossOver's
  // and Whisky's bottles: each prefix's drive_c with the installer's defaults
  // and the hand-picked folders. A Proton prefix is a non-Steam game's
  // (compatdata/<id>/pfx).
  const char* home_env = std::getenv("HOME");
  const std::string home = home_env ? home_env : "";
  std::vector<std::string> prefixes;
  if (const char* wp = std::getenv("WINEPREFIX")) prefixes.push_back(wp);
  std::error_code ec;
  if (!home.empty()) {
    prefixes.push_back(home + "/.wine");
    for (const char* many : {"/.steam/steam/steamapps/compatdata", "/.local/share/Steam/steamapps/compatdata",
                             "/.var/app/com.valvesoftware.Steam/data/Steam/steamapps/compatdata"})
      for (const std::string& d : entries(home + many)) prefixes.push_back(d + "/pfx");
    for (const char* many : {"/Games", "/Library/Application Support/CrossOver/Bottles"})
      for (const std::string& d : entries(home + many)) prefixes.push_back(d);
  }
  for (const std::string& pfx : prefixes)
    for (const std::string& n : all)
      for (const char* pf : {"/drive_c/Program Files (x86)/", "/drive_c/Program Files/", "/drive_c/"})
        if ((installers(n) || std::string(pf) == "/drive_c/") && fs::is_directory(pfx + pf + n, ec)) add(pfx + pf + n);
  if (!home.empty())
    for (const std::string& n : h.other_folders) add(home + "/" + n);
#endif
  (void)installers;
  // The program's places (the rebuild beside or inside the install): its folder and the one above, beside the
  // Mac's .app, the folder holding an AppImage (the program itself runs from a mount).
  std::vector<std::string> places;
  if (!program_dir.empty()) {
    const std::string b = trimmed(program_dir);
    places.push_back(b);
    places.push_back(parent(b));
    const size_t app = lower(b).find(".app/contents/");
    if (app != std::string::npos) places.push_back(parent(b.substr(0, app + 4)));
  }
#if !defined(_WIN32)
  if (const char* image = std::getenv("APPIMAGE"); image && *image) places.push_back(parent(image));
#endif
  for (const std::string& place : places) {
    if (place.empty()) continue;
    add(place);
    if (!h.drop_in) continue;
    std::vector<std::string> subs;
    std::error_code e;
    for (auto it = fs::directory_iterator(place, fs::directory_options::skip_permission_denied, e);
         !e && it != fs::directory_iterator(); it.increment(e)) {
      std::error_code e2;
      std::string name, at;
      if (it->is_directory(e2) && narrow(it->path().filename(), &name) && name.rfind('.', 0) != 0 && narrow(it->path(), &at)) subs.push_back(at);
    }
    // Those named as the game's folders first; then by name.
    const auto known = [&](const std::string& d) {
      const std::string n = lower(fs::path(d).filename().string());
      const auto same = [&](const std::string& f) { return lower(fs::path(f).filename().string()) == n; };
      return std::any_of(h.other_folders.begin(), h.other_folders.end(), same) || std::any_of(h.installer_folders.begin(), h.installer_folders.end(), same);
    };
    std::sort(subs.begin(), subs.end());
    std::stable_partition(subs.begin(), subs.end(), known);
    if (subs.size() > kMostDropIns) {
      std::fprintf(stderr, "rekit: %s holds %zu folders: the first %zu are looked in\n", place.c_str(), subs.size(), kMostDropIns);
      subs.resize(kMostDropIns);
    }
    for (const std::string& d : subs) add(d);
  }
  return out;
}

}  // namespace rekit
