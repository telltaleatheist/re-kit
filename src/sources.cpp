#include "rekit/sources.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <thread>

#include "rekit/archive.h"
#include "rekit/files.h"
#include "narrow.h"
#include "search_stop.h"
#include "source_modules.h"
#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace rekit {
namespace {
constexpr const char* kUnpackedName = "rekit-dump-";  // then 16 hex digits and the entry's ending

// The walk's name for an unpacked entry.
bool unpacked_name(const std::string& n) {
  const size_t k = std::strlen(kUnpackedName);
  return n.rfind(kUnpackedName, 0) == 0 && n.size() > k + 16 && n[k + 16] == '.' &&
         n.find_first_not_of("0123456789abcdef", k) == k + 16;
}

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
bool ends(const std::string& s, const std::string& e) {
  return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}
std::string base_of(const std::string& p) {
  const size_t k = p.find_last_of('/');
  return k == std::string::npos ? p : p.substr(k + 1);
}
std::string dir_of(const std::string& p) {
  const size_t k = p.find_last_of('/');
  return k == std::string::npos ? "" : p.substr(0, k + 1);
}
// `l` (an entry's path, lower case) is the clue at some folder: the clue's whole path or "<folder>/<clue>".
bool is_clue(const std::string& l, const std::string& clue) {
  return l == clue || (ends(l, clue) && l[l.size() - clue.size() - 1] == '/');
}

struct Walk {
  const SourceRules* rules = nullptr;
  Found best;
  std::string detail;
  std::string refused;  // a reader's plain message when it refused a file
  SourceProgress progress;
  ArchiveReader* top = nullptr;  // the picked file's reader: its place for the fraction
  uint64_t top_size = 1;
  bool stopped = false;
  bool go(const std::string& entry) {
    if (stopped) return false;
    if (progress && !progress(top ? std::min(1.0, static_cast<double>(top->position()) / top_size) : 0.0, entry))
      stopped = true;
    return !stopped;
  }
  // `read` asking go() every 4 MB: a stop ends the stream.
  ArchiveReader::ReadFn watched(ArchiveReader::ReadFn read, const std::string& entry) {
    auto since = std::make_shared<uint64_t>(0);
    return [this, read, entry, since](uint8_t* buf, size_t n) -> int64_t {
      if ((*since += n) >= (4u << 20)) {
        *since = 0;
        if (!go(entry)) return -1;
      }
      return read(buf, n);
    };
  }
  // The recipe's rank, an installed copy over a disc; the first of equals kept.
  void consider(const Found& f) {
    auto rank = [](const Found& x) { return x.kind == Found::kNothing ? 0 : x.rank + (x.kind == Found::kInstall ? 1 : 0); };
    if (rank(f) > rank(best)) best = f;
  }
  std::vector<const Clue*> disc_clues() const {
    std::vector<const Clue*> out;
    for (const Clue& c : rules->clues)
      if (c.kind == Clue::kDisc && c.path.find('/') == std::string::npos) out.push_back(&c);
    return out;
  }
};

void take(Found& f, const Identity& id) {
  f.game = id.game, f.version = id.version, f.rank = id.rank;
}

std::vector<uint8_t> read_whole(ArchiveReader& r, size_t limit) {
  std::vector<uint8_t> out;
  uint8_t buf[1 << 16];
  for (int64_t n; (n = r.read(buf, sizeof buf)) > 0;) {
    out.insert(out.end(), buf, buf + n);
    if (out.size() > limit) break;
  }
  return out;
}

// Offers a plain file to the module readers, in order; the first to find the game ends it. A reader's plain message
// (an encrypted dump) is kept for the player. True when one found the game (`f` filled; the caller places it).
bool run_readers(const std::string& file, Walk& w, Found* f) {
  for (const SourceReader& read : w.rules->readers) {
    std::string why;
    *f = Found();
    if (read(file, *w.rules, f, &why)) return true;
    if (!why.empty()) w.refused = why;
    w.detail += f->detail;
  }
  return false;
}

// A name (lower case) one of the kit's modules reads besides the disc module: the 3DS module's (rekit/ds_dump.h).
bool module_name(const std::string& lower_name) {
  for (const char* e : {".3ds", ".cci", ".cxi", ".cia"})
    if (ends(lower_name, e)) return true;
  return false;
}

bool has_reader_extension(const SourceRules& rules, const std::string& lower_name) {
  for (const std::string& e : rules.reader_extensions)
    if (ends(lower_name, e)) return true;
  return false;
}

// The picked folder's files (and the folders under it, two deep, no links, nothing hidden) go to the readers before the
// walk's own rules: a dump kept in a folder.
void walk_folder_for_readers(const fs::path& dir, Walk& w) {
  if (w.rules->readers.empty()) return;
  std::error_code ec;
  size_t seen = 0;
  const std::string top = dir.generic_string();
  fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
  for (; !ec && it != end && seen < 20000; it.increment(ec)) {
    std::string name;
    if (!narrow(it->path().filename(), &name) || name.empty() || name[0] == '.') {
      if (it->is_directory(ec)) it.disable_recursion_pending();
      continue;
    }
    if (it->is_symlink(ec)) continue;
    if (it->is_directory(ec)) {
      if (it.depth() >= 2) it.disable_recursion_pending();
      continue;
    }
    if (!it->is_regular_file(ec)) continue;
    ++seen;
    std::string lname = name;
    for (char& c : lname) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (!has_reader_extension(*w.rules, lname)) continue;
    const std::string full = it->path().generic_string();
    if (!w.go(name)) return;
    Found f;
    if (!run_readers(full, w, &f)) continue;
    Step s;
    s.kind = Step::kDump;
    s.entry = full.size() > top.size() ? full.substr(top.size() + (top.back() == '/' ? 0 : 1)) : name;
    f.steps = {s}, f.on_disk = true;
    w.detail += f.detail;
    w.consider(f);
  }
}

// A new file at `p` for writing, made only if nothing is there (nothing, not even a link, is followed or overwritten);
// null when one is, or it cannot be made.
std::FILE* create_new_file(const fs::path& p) {
#if defined(_WIN32)
  int fd = -1;
  if (_wsopen_s(&fd, p.c_str(), _O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY | _O_NOINHERIT, _SH_DENYWR, _S_IWRITE) != 0 || fd < 0) return nullptr;
  std::FILE* f = _fdopen(fd, "wb");
  if (!f) _close(fd);
  return f;
#else
  const int fd = ::open(p.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600);
  if (fd < 0) return nullptr;
  std::FILE* f = ::fdopen(fd, "wb");
  if (!f) ::close(fd);
  return f;
#endif
}

}  // namespace

struct Unpacked::Maker {
  // A new file in `dir` under `name`; null when something is there or it can't be made.
  static std::FILE* make(const fs::path& at, std::shared_ptr<Unpacked>* u) {
    std::FILE* f = create_new_file(at);
    if (!f) return nullptr;
    auto made = std::make_shared<Unpacked>();
    made->path_ = at.string();
#if !defined(_WIN32)
    // The lock outlives fclose on a second descriptor. A clear_unpacked that came between the two took the file: another
    // name then. A file system without locks: the file can't be told from a leftover there, nor is it taken for one.
    struct stat st{};
    made->held_ = ::fcntl(::fileno(f), F_DUPFD_CLOEXEC, 0);
    if (made->held_ < 0 || (::flock(made->held_, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) || ::fstat(made->held_, &st) != 0 ||
        st.st_nlink == 0) {
      std::fclose(f);
      return nullptr;
    }
#endif
    *u = made;
    return f;
  }
  // Written and closed: held for reading (Windows, where the open handle is what keeps it; no share to delete). A virus
  // scanner may have a file just written open: tried for a quarter of a second. False: the file is only this look's.
  static bool hold(Unpacked& u) {
#if defined(_WIN32)
    for (int i = 0; i < 10; ++i) {
      if (i > 0) std::this_thread::sleep_for(std::chrono::milliseconds(25));
      if (_wsopen_s(&u.held_, fs::path(u.path_).c_str(), _O_RDONLY | _O_BINARY | _O_NOINHERIT, _SH_DENYWR, 0) == 0 && u.held_ >= 0) return true;
      u.held_ = -1;
    }
    return false;
#else
    return u.held_ >= 0;
#endif
  }
};

Unpacked::~Unpacked() {
#if defined(_WIN32)
  if (held_ >= 0) _close(held_);
#endif
  std::error_code ec;
  if (!path_.empty()) fs::remove(path_, ec);
#if !defined(_WIN32)
  if (held_ >= 0) ::close(held_);
#endif
}

int clear_unpacked(const std::string& temp_dir) {
  std::error_code ec;
  const fs::path dir = temp_dir.empty() ? fs::temp_directory_path(ec) : fs::path(temp_dir);
  std::vector<fs::path> left;
  if (ec) return 0;
  for (auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
    std::string name;
    std::error_code e;
    if (narrow(it->path().filename(), &name) && unpacked_name(name) && !it->is_symlink(e) && it->is_regular_file(e)) left.push_back(it->path());
  }
  int gone = 0;
  for (const fs::path& p : left) {
    std::error_code e;
#if defined(_WIN32)
    gone += fs::remove(p, e) ? 1 : 0;  // refused while a program holds it
#else
    const int fd = ::open(p.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    struct stat st{};
    if (fd < 0) continue;
    if (::fstat(fd, &st) == 0 && st.st_uid == ::geteuid() && ::flock(fd, LOCK_EX | LOCK_NB) == 0) gone += fs::remove(p, e) ? 1 : 0;
    ::close(fd);
#endif
  }
  return gone;
}

namespace {

// An archive entry a module's reader reads (a 3DS dump): copied to a temporary file (a reader seeks; the archive is
// forward only), judged, and deleted, or kept with the find (Found::unpacked) when a copy of it still fits beside it. The free space is checked first, and every 64 MB of an entry whose size the archive
// does not say.
void read_entry_with_readers(ArchiveReader& r, const ArchiveReader::Entry& e, const std::string& archive, const std::vector<Step>& steps,
                             const std::string& base, Walk& w) {
  std::error_code ec;
  fs::path dir = w.rules->temp_dir.empty() ? fs::temp_directory_path(ec) : fs::path(w.rules->temp_dir);
  const uint64_t margin = w.rules->temp_margin;
  auto fits = [&](uint64_t need) {
    std::error_code e2;
    const uint64_t left = w.rules->temp_space ? w.rules->temp_space() : free_space(dir, e2);
    return !e2 && left >= margin && left - margin >= need;
  };
  auto room = [&](uint64_t need) {
    if (fits(need)) return true;
    if (!w.best.unpacked) return false;
    w.best.unpacked.reset();  // an earlier entry's makes way
    return fits(need);
  };
  auto no_room = [&](uint64_t need) {
    w.detail += "  " + e.path + ": not enough free space to look inside it\n";
    w.refused = "There is not enough free space to look inside " + base + ". It needs " + std::to_string((need + margin + (1u << 20) - 1) >> 20) +
                " MB free in the temporary folder.";
  };
  if (ec || !room(e.size > 0 ? static_cast<uint64_t>(e.size) : 0)) return no_room(e.size > 0 ? static_cast<uint64_t>(e.size) : 0);
  std::shared_ptr<Unpacked> tmp;
  std::FILE* out = nullptr;
  {
    // An unguessable name, made exclusively: a name someone else has put there first (a link to another file) is skipped.
    std::random_device rd;
    const std::string ext = base.substr(base.find_last_of('.'));
    for (int attempt = 0; attempt < 8 && !out; ++attempt) {
      const uint64_t n = w.rules->temp_random ? w.rules->temp_random() : (static_cast<uint64_t>(rd()) << 32 | rd());
      char hex[17];
      std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(n));
      const fs::path at = dir / (kUnpackedName + std::string(hex) + ext);
      out = Unpacked::Maker::make(at, &tmp);
    }
  }
  uint64_t done = 0;
  {
    if (!out) {
      w.detail += "  " + e.path + ": a temporary file could not be made\n";
      return;
    }
    ArchiveReader::ReadFn stream = w.watched(r.entry_stream(), e.path);
    std::vector<uint8_t> buf(1u << 20);
    bool ok = true;
    for (int64_t n; ok && (n = stream(buf.data(), buf.size())) > 0;) {
      ok = std::fwrite(buf.data(), 1, static_cast<size_t>(n), out) == static_cast<size_t>(n);
      done += static_cast<uint64_t>(n);
      if (ok && e.size < 0 && (done & ((64ull << 20) - 1)) < static_cast<uint64_t>(n) && !room(0)) {
        std::fclose(out);
        return no_room(done);
      }
    }
    ok = std::fclose(out) == 0 && ok;
    if (w.stopped) return;
    if (!ok) {
      w.detail += "  " + e.path + ": copying it out failed (no room, or the archive is damaged)\n";
      return;
    }
  }
  const bool held = (!w.rules->temp_hold || w.rules->temp_hold()) && Unpacked::Maker::hold(*tmp);
  Found f;
  if (!run_readers(tmp->path(), w, &f)) return;
  // The reader's log names the temporary copy; the player's file is the entry.
  const std::string t = tmp->path();
  for (size_t at; (at = f.detail.find(t)) != std::string::npos;) f.detail.replace(at, t.size(), e.path);
  Step s;
  s.kind = Step::kDump, s.entry = e.path;
  f.path = archive, f.steps = steps, f.steps.push_back(s), f.on_disk = false;
  w.detail += f.detail;
  if (held && fits(done)) f.unpacked = tmp;
  w.consider(f);
}

void walk_archive(ArchiveReader& r, const std::string& path, const std::vector<Step>& steps, int depth, Walk& w) {
  const detail::DiscModule* disc = detail::disc_module();
  std::vector<std::pair<std::string, detail::CueText>> cues;  // their folder, what they say
  std::vector<std::pair<std::string, Found>> images;                  // the data tracks found, by entry
  std::map<std::string, detail::CueSound> wavs;                       // the .wav entries'
  const std::vector<const Clue*> image_clues = w.disc_clues();
  ArchiveReader::Entry e;
  while (r.next(&e) && w.go(e.path)) {
    if (e.dir) continue;
    const std::string l = lower(e.path), base = base_of(l);
    const Clue* clue = nullptr;
    for (const Clue& c : w.rules->clues)
      if (is_clue(l, c.path)) {
        clue = &c;
        break;
      }
    if (clue) {
      const Identity id = clue->judge(read_whole(r, clue->limit));
      if (id.game.empty()) {
        if (!id.why.empty()) w.detail += "  " + e.path + ": " + id.why + "\n";
        continue;
      }
      Found f;
      take(f, id);
      f.kind = clue->kind == Clue::kInstall ? Found::kInstall : Found::kDisc;
      f.path = path, f.steps = steps;
      f.root = e.path.substr(0, e.path.size() - clue->path.size());
      w.detail += std::string(f.kind == Found::kInstall ? "  an installed copy at " : "  a disc's files at ") +
                  (f.root.empty() ? "the top" : f.root) + "\n";
      w.consider(f);
    } else if (detail::disc_name(base) && !disc) {
      w.detail += "  " + e.path + ": a disc image or cue sheet, which this game doesn't read\n";
    } else if (ends(base, ".cue")) {
      const std::vector<uint8_t> b = read_whole(r, 1u << 20);
      cues.emplace_back(dir_of(e.path), disc->cue_text(std::string(b.begin(), b.end())));
      if (const std::string& why = cues.back().second.error; !why.empty()) w.detail += "  " + e.path + ": " + why + "\n";
    } else if (detail::disc_name(base)) {
      Found f;
      if (!disc->entry(w.watched(r.entry_stream(), e.path), e.path, base, image_clues, &f, &w.detail)) continue;
      f.path = path;
      std::vector<Step> next = steps;
      next.push_back(f.steps.front());
      f.steps = next;
      images.emplace_back(e.path, f);
    } else if (disc && ends(base, ".wav")) {
      std::vector<uint8_t> head(detail::kCueWavHead);
      size_t got = 0;
      for (int64_t n; got < head.size() && (n = r.read(head.data() + got, head.size() - got)) > 0;) got += static_cast<size_t>(n);
      head.resize(got);
      wavs[l] = disc->wav_sound(head);
    } else if (has_reader_extension(*w.rules, base)) {
      read_entry_with_readers(r, e, path, steps, base, w);
    } else if (archive_name(base) && depth < 4) {
      ArchiveReader inner;
      if (!inner.open_stream(w.watched(r.entry_stream(), e.path))) continue;
      std::vector<Step> next = steps;
      Step s;
      s.entry = e.path;
      next.push_back(s);
      w.detail += "  into " + e.path + "\n";
      walk_archive(inner, path, next, depth + 1, w);
    }
  }
  // The images with their cue's audio tracks (a cue may come after its .bins).
  for (auto& [entry, f] : images) {
    for (const auto& [dir, cue] : cues) {
      if (std::none_of(cue.files.begin(), cue.files.end(), [&, &dir = dir, &entry = entry](const std::string& n) { return lower(dir + n) == lower(entry); })) continue;
      for (const detail::CueTrackAt& t : cue.audio) {
        const auto wav = wavs.find(lower(dir + t.file));
        const detail::CueSound s = t.kind == "wav" && wav != wavs.end() ? wav->second : detail::CueSound{t.kind, 0, -1};
        if (s.kind.empty()) disc->list_audio(&f, t, dir + t.file, s);
        else f.audio_other.push_back({dir + t.file, t.number, s.kind, t.alone});
      }
      if (!cue.audio.empty()) break;  // a second cue sheet of the same image
    }
    if (const std::string left = f.audio_other.empty() ? "" : disc->left_words(f.audio_other, {}); !left.empty()) w.detail += "  " + left + "\n";
    w.consider(f);
  }
}

bool read_file(const std::string& p, size_t limit, std::vector<uint8_t>* out) {
  std::FILE* fh = std::fopen(p.c_str(), "rb");
  if (!fh) return false;
  uint8_t buf[1 << 16];
  for (size_t n; out->size() <= limit && (n = std::fread(buf, 1, sizeof buf, fh)) > 0;) out->insert(out->end(), buf, buf + n);
  std::fclose(fh);
  return true;
}

}  // namespace

std::string any_case_path(const std::string& dir, const std::string& rel) {
  std::error_code ec;
  fs::path at(dir);
  for (size_t i = 0; i < rel.size();) {
    const size_t end = std::min(rel.find('/', i), rel.size());
    const std::string part = rel.substr(i, end - i);
    i = end + 1;
    if (part.empty()) continue;
    if (fs::exists(at / part, ec)) {
      at /= part;
      continue;
    }
    const std::string want = lower(part);
    fs::path hit;
    for (auto it = fs::directory_iterator(at, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
      std::string name;
      if (narrow(it->path().filename(), &name) && lower(name) == want) {
        hit = it->path();
        break;
      }
    }
    if (hit.empty()) return {};
    at = hit;
  }
  return fs::exists(at, ec) ? at.string() : std::string{};
}

namespace detail {
const DiscModule*& disc_module() {
  static const DiscModule* m = nullptr;
  return m;
}
bool disc_name(const std::string& lower_name) {
  for (const char* e : {".iso", ".bin", ".img", ".nrg", ".cue"})
    if (ends(lower_name, e)) return true;
  return false;
}
}  // namespace detail

Found find_source(const std::string& path, const SourceRules& rules, const SourceProgress& progress) {
  detail::default_modules();
  if (detail::search_stopped()) {
    Found f;
    f.path = path, f.cancelled = true;
    return f;
  }
  Walk w;
  w.rules = &rules;
  w.progress = progress;
  if (const detail::SearchStop stop = detail::search_stop())
    w.progress = [stop, progress](double at, const std::string& entry) { return !*stop && (!progress || progress(at, entry)); };
  std::error_code ec;
  fs::path p(path);
  if (fs::is_regular_file(p, ec)) {
    const std::string name = lower(p.filename().string());
    if (std::find(rules.programs.begin(), rules.programs.end(), name) != rules.programs.end()) p = p.parent_path();
  }
  const std::string ps = p.string();
  // A dump a module's reader finds among a picked folder's files.
  if (fs::is_directory(p, ec)) walk_folder_for_readers(p, w);
  // An installed copy, on disk: its folder holds an install clue.
  bool install_clue = false;
  if (fs::is_directory(p, ec))
    for (const Clue& c : rules.clues) {
      if (c.kind != Clue::kInstall) continue;
      const std::string at = any_case_path(ps, c.path);
      if (at.empty() || !fs::is_regular_file(at, ec)) continue;
      install_clue = true;
      std::vector<uint8_t> b;
      read_file(at, c.limit, &b);
      const Identity id = c.judge(b);
      if (id.game.empty()) {
        if (!id.why.empty()) w.detail += "  " + c.path + ": " + id.why + "\n";
        continue;
      }
      Found f;
      take(f, id);
      f.kind = Found::kInstall, f.path = ps, f.on_disk = true;
      w.consider(f);
    }
  if (!install_clue) {
    // A disc, a drive, an .iso or a .cue on disk: the disc module's; with none, a folder's disc clues are read here and
    // a disc image is refused.
    const detail::DiscModule* disc = detail::disc_module();
    const bool folder = fs::is_directory(p, ec);
    const bool image = !folder && detail::disc_name(lower(ps));
    bool done = false;
    if ((folder || image) && disc) {
      std::vector<Found> finds;
      done = disc->on_disk(ps, rules, &finds, &w.detail);
      for (Found& f : finds) {
        f.path = ps, f.on_disk = true;
        w.consider(f);
      }
    } else if (folder) {
      done = true;
      for (const Clue& c : rules.clues) {
        if (c.kind != Clue::kDisc) continue;
        const std::string at = any_case_path(ps, c.path);
        if (at.empty() || !fs::is_regular_file(at, ec) || fs::file_size(at, ec) > c.limit) continue;
        std::vector<uint8_t> b;
        Identity id;
        if (read_file(at, c.limit, &b)) id = c.judge(b);
        else id.why = c.path + " could not be read";
        if (id.game.empty()) {
          if (!id.why.empty()) w.detail += "  " + id.why + "\n";
          continue;
        }
        Found f;
        take(f, id);
        f.kind = Found::kDisc, f.path = ps, f.on_disk = true;
        w.consider(f);
      }
    } else if (image) {
      done = true;
      w.detail += "  a disc image or cue sheet, which this game doesn't read\n";
      w.refused = kCantReadMessage;
    }
    if (!done && fs::is_regular_file(p, ec)) {
      // A file a module's reader knows (rules.readers), else an archive, perhaps.
      bool by_reader = false;
      std::string refused;
      Found f;
      if (run_readers(ps, w, &f)) {
        f.path = ps, f.on_disk = true;
        w.consider(f);
        by_reader = true;
        w.detail += f.detail;
      }
      refused = w.refused;
      if (by_reader) w.refused.clear();
      ArchiveReader r;
      if (!by_reader && refused.empty() && module_name(lower(ps)) && !has_reader_extension(rules, lower(ps))) {
        // A kind of file a module reads (a 3DS dump) that this game didn't register.
        w.detail += "  a kind of file this game doesn't read\n";
        w.refused = kCantReadMessage;
      } else if (!by_reader && refused.empty() && r.open_file(ps)) {
        w.top = &r, w.top_size = std::max<uint64_t>(1, fs::file_size(p, ec));
        walk_archive(r, ps, {}, 0, w);
        if (!r.error().empty()) w.detail += "  " + r.error() + "\n";
      } else if (!by_reader && refused.empty()) {
        w.detail += "  not an archive this reads: " + r.error() + "\n";
      }
    }
  }
  if (w.stopped) {
    Found f;
    f.path = ps, f.cancelled = true, f.detail = w.detail;
    return f;
  }
  Found f = w.best;
  f.path = ps;
  f.detail = w.detail;
  if (f.kind == Found::kNothing) f.refused = w.refused;
  return f;
}

}  // namespace rekit
