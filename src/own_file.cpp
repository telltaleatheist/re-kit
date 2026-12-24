#include "rekit/own_file.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <vector>

#include "narrow.h"
#include "rekit/hash.h"
#include "rekit/places.h"

namespace fs = std::filesystem;

namespace rekit {
namespace {

struct Record {
  std::string path, mark;
  uint64_t size = 0;
  long long time = 0;
  std::string drive, root, inside;  // on a drive: its name and top, and the path below that; "" not on one
};

// The samples: the first and last 64 KB (a dump's headers are there) and 14 of 4 KB between, about 190 KB of any size.
constexpr uint64_t kEnd = 64 << 10, kPiece = 4 << 10;
constexpr int kPieces = 14;

long long time_of(const fs::path& p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  return ec ? 0 : static_cast<long long>(t.time_since_epoch().count());
}

struct Close {
  void operator()(std::FILE* f) const { std::fclose(f); }
};

// The samples' SHA-256, or "" with `err` (errno).
std::string mark_of(const fs::path& p, uint64_t size, int* err) {
  errno = 0;
#if defined(_WIN32)
  std::unique_ptr<std::FILE, Close> f(_wfopen(p.c_str(), L"rb"));
#else
  std::unique_ptr<std::FILE, Close> f(std::fopen(p.c_str(), "rb"));
#endif
  *err = errno ? errno : EIO;
  if (!f) return "";
  Sha256 sha;
  std::vector<uint8_t> buf(kEnd);
  auto add = [&](uint64_t at, uint64_t n) {
#if defined(_WIN32)
    if (_fseeki64(f.get(), static_cast<long long>(at), SEEK_SET) != 0) return false;
#else
    if (fseeko(f.get(), static_cast<off_t>(at), SEEK_SET) != 0) return false;
#endif
    n = std::min(n, size - at);
    if (std::fread(buf.data(), 1, static_cast<size_t>(n), f.get()) != n) return false;
    sha.add(buf.data(), static_cast<size_t>(n));
    return true;
  };
  bool ok = add(0, kEnd);
  if (size > 2 * kEnd)
    for (int i = 1; ok && i <= kPieces; ++i) ok = add(size / (kPieces + 1) * static_cast<uint64_t>(i), kPiece);
  if (ok && size > kEnd) ok = add(std::max(kEnd, size - kEnd), kEnd);
  *err = errno ? errno : EIO;
  return ok ? sha.hex() : std::string();
}

std::string escaped(const std::string& s) {  // a name may hold a line's end
  std::string o;
  for (const char c : s) o += c == '\\' ? "\\\\" : c == '\n' ? "\\n" : c == '\r' ? "\\r" : std::string(1, c);
  return o;
}
std::string unescaped(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\' || i + 1 == s.size()) o += s[i];
    else ++i, o += s[i] == 'n' ? '\n' : s[i] == 'r' ? '\r' : s[i];
  }
  return o;
}

bool read_record(const std::string& user_folder, Record* r) {
  if (user_folder.empty()) return false;
  std::ifstream in(fs::path(user_folder) / kOwnFileName, std::ios::binary);
  std::map<std::string, std::string> v;
  for (std::string line; std::getline(in, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (const size_t eq = line.find('='); eq != std::string::npos && line[0] != '#') v[line.substr(0, eq)] = unescaped(line.substr(eq + 1));
  }
  r->path = v["path"], r->mark = v["mark"], r->drive = v["drive"], r->root = v["root"], r->inside = v["inside"];
  r->size = std::strtoull(v["size"].c_str(), nullptr, 10), r->time = std::strtoll(v["time"].c_str(), nullptr, 10);
  return !r->path.empty() && !r->mark.empty();
}

bool write_record(const std::string& user_folder, const Record& r) {
  std::error_code ec;
  fs::create_directories(user_folder, ec);
  const fs::path at = fs::path(user_folder) / kOwnFileName, part = fs::path(user_folder) / (std::string(kOwnFileName) + ".part");
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    f << "# Your own game file, read where it is and never copied or changed (re-setup-kit)\n"
      << "path=" << escaped(r.path) << "\nsize=" << r.size << "\ntime=" << r.time << "\nmark=" << r.mark << "\n";
    if (!r.inside.empty()) f << "drive=" << escaped(r.drive) << "\nroot=" << escaped(r.root) << "\ninside=" << escaped(r.inside) << "\n";
    f.close();
    if (!f) return fs::remove(part, ec), false;
  }
  fs::rename(part, at, ec);
  if (ec) fs::remove(part, ec);
  return !ec;
}

// The drive `path` is on, among `places`: the deepest one holding it.
void set_drive(const std::string& path, const std::vector<Place>& places, Record* r) {
  size_t deepest = 0;
  for (const Place& p : places) {
    std::string root, inside;
    const fs::path in = fs::path(path).lexically_relative(p.path);
    if (!p.drive || in.empty() || *in.begin() == fs::path("..") || in == fs::path(".")) continue;
    if (!narrow(p.path, &root) || !narrow(in, &inside) || root.size() < deepest) continue;
    deepest = root.size(), r->drive = p.name, r->root = root, r->inside = inside;
  }
}

// Whether `path` is the remembered file; `err`: errno when it is there but can't be read.
enum Match { kAbsent, kSame, kOther, kUnread };
Match match(const std::string& path, const Record& r, bool trust_time, int* err) {
  std::error_code ec;
  const fs::file_status st = fs::status(path, ec);
  if (st.type() == fs::file_type::none && (ec == std::errc::operation_not_permitted || ec == std::errc::permission_denied))
    return *err = ec == std::errc::permission_denied ? EACCES : EPERM, kUnread;
  if (!fs::is_regular_file(st)) return kAbsent;
  const uint64_t size = fs::file_size(path, ec);
  if (ec || size != r.size) return kOther;
  if (trust_time && time_of(path) == r.time) return kSame;
  const std::string mark = mark_of(path, size, err);
  return mark.empty() ? kUnread : mark == r.mark ? kSame : kOther;
}

std::string unread_words(int err) {
#if defined(__APPLE__)
  if (err == EPERM)  // the privacy settings: a pick in the system's file window gives the file to the game for good
    return "macOS doesn't let this program read it. Pick it again, or allow it in System Settings, Privacy & Security, Files and Folders.";
#endif
  if (err == EACCES || err == EPERM) return "This account isn't allowed to read it, or another program is using it.";
  return std::string("It couldn't be read (") + std::strerror(err) + ").";
}

}  // namespace

OwnFile own_file(const std::string& user_folder, OwnFileLook look) {
  OwnFile f;
  Record r;
  if (!read_record(user_folder, &r)) return f;
  const bool status = look == OwnFileLook::kStatus;
  int err = 0;
  f.path = r.path;
  const Match here = match(r.path, r, status, &err);
  if (here == kSame) {
    if (!status && time_of(r.path) != r.time) r.time = time_of(r.path), write_record(user_folder, r);
    return f.state = OwnFile::kReady, f;
  }
  const std::string at = fs::path(r.path).make_preferred().string();
  if (!r.inside.empty()) {
    // The same place on a drive that came back under another letter or name, or that another drive took the letter of.
    const std::vector<Place> places = list_places(true);
    for (const Place& p : places) {
      std::string moved;
      int no = 0;
      if (!p.drive || !narrow(p.path / r.inside, &moved) || moved == r.path || match(moved, r, false, &no) != kSame) continue;
      if (!status) {
        r.path = moved, r.time = time_of(moved);
        set_drive(moved, places, &r);
        write_record(user_folder, r);
      }
      return f.path = moved, f.state = OwnFile::kReady, f;
    }
    const bool in = std::any_of(places.begin(), places.end(), [&](const Place& p) {
      std::string root;
      return p.drive && p.name == r.drive && narrow(p.path, &root) && root == r.root;
    });
    if (!in) {
      f.state = OwnFile::kDriveAway;
      f.words = "Your game file is on the drive " + r.drive + ", which isn't there now: " + at + ". Connect the drive and try again, or pick the file again.";
      return f;
    }
  }
  if (here == kUnread) f.state = OwnFile::kCantRead, f.words = "Your game file is at " + at + ". " + unread_words(err);
  else if (here == kOther) f.state = OwnFile::kReplaced, f.words = "The file at " + at + " isn't the one you picked any more: it was changed or replaced. Pick your game file again.";
  else f.state = OwnFile::kGone, f.words = "Your game file isn't at " + at + " any more: it was moved, renamed or deleted. Put it back, or pick it again.";
  return f;
}

void own_file_status(const OwnFile& f, Status* s) {
  if (f.state == OwnFile::kNone) return;
  const bool ready = f.state == OwnFile::kReady;
  s->state = ready ? Status::kReady : Status::kMissing;
  s->where = ready ? f.path : std::string();
  s->in_place = ready;
  if (!ready) s->notes.push_back(f.words);  // last: the first ones may be shown only once (notes_once)
}

bool remember_own_file(const std::string& user_folder, const std::string& path, std::string* why) {
  std::error_code ec;
  Record r;
  r.path = narrow_or(fs::absolute(path, ec), path);
  r.size = fs::file_size(r.path, ec), r.time = time_of(r.path);
  int err = 0;
  if (ec || (r.mark = mark_of(r.path, r.size, &err)).empty()) return *why = unread_words(ec ? ec.value() : err), false;
  set_drive(r.path, list_places(true), &r);
  if (user_folder.empty() || !write_record(user_folder, r)) return *why = "It couldn't be written down in " + user_folder + ".", false;
  return true;
}

void forget_own_file(const std::string& user_folder) {
  std::error_code ec;
  if (!user_folder.empty()) fs::remove(fs::path(user_folder) / kOwnFileName, ec);
}

std::string own_file_path(const std::string& user_folder) {
  Record r;
  return read_record(user_folder, &r) ? r.path : std::string();
}

}  // namespace rekit
