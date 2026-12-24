#include "rekit/folder_update.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>

#include "rekit/files.h"
#include "rekit/hash.h"
#include "rekit/manifest.h"
#include "rekit/player_files.h"
#include "rekit/portable.h"
#include "rekit/program_record.h"
#include "rekit/update.h"
#include "update_script.h"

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
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace rekit {
namespace {

using keep::folded;
using keep::make_folder;
using keep::move_to;
using keep::remove_one;
using keep::say;
using keep::step;
using keep::there;

constexpr const char* kWho = "rekit: update";

std::string u8(const fs::path& p) {  // '/' between folders
  const std::u8string s = p.generic_u8string();
  return std::string(s.begin(), s.end());
}
std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}
std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// What is at `p` itself, a link never followed (a Windows junction is no plain folder either).
bool plain_folder(const fs::path& p) {
  std::error_code ec;
  return fs::is_directory(fs::symlink_status(p, ec));
}
bool plain_file(const fs::path& p) {
  std::error_code ec;
  return fs::is_regular_file(fs::symlink_status(p, ec));
}
std::string sum_of(const fs::path& p) {
  std::error_code ec;
  if (fs::is_symlink(fs::symlink_status(p, ec))) {  // a link's: where it leads
    const std::string to = u8(fs::read_symlink(p, ec));
    return ec ? std::string() : "link-" + sha256_hex(reinterpret_cast<const uint8_t*>(to.data()), to.size());
  }
  return plain_file(p) ? sha256_path_hex(p) : std::string();
}

struct Named {  // a record's files by folded name
  std::map<std::string, ManifestEntry> files;
  explicit Named(const fs::path& record) {
    std::vector<ManifestEntry> l;
    if (parse_manifest(read_text(record), &l))
      for (ManifestEntry& e : l) files.emplace(folded(fs::u8path(e.path)), e);
  }
  const ManifestEntry* find(const fs::path& rel) const {
    const auto at = files.find(folded(rel));
    return at == files.end() ? nullptr : &at->second;
  }
};

// A record's path that leaves the folder is never taken.
bool inside(const fs::path& rel) {
  if (rel.empty() || rel.has_root_path()) return false;
  const fs::path n = rel.lexically_normal();
  return !n.empty() && *n.begin() != fs::path("..") && n != fs::path(".");
}

struct Item {
  enum Kind { kFolder, kAside, kFile } kind = kFile;
  std::string sum;  // kFile: the new file's
  fs::path rel;
};
struct Journal {
  std::string old_program;  // the replaced program's sum
  fs::path record_at;
  std::vector<std::string> stay;  // never removed, whatever the old record names
  std::vector<Item> items;  // in the order they are done
  const Item* last() const { return items.empty() || items.back().kind != Item::kFile ? nullptr : &items.back(); }
};

// What was written to `p` on the disk itself: a power cut must not find a name with nothing behind it.
void flush(const fs::path& p) {
#if defined(_WIN32)
  const HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h != INVALID_HANDLE_VALUE) FlushFileBuffers(h), CloseHandle(h);
#else
  if (const int fd = ::open(p.c_str(), O_RDONLY | O_CLOEXEC); fd >= 0) ::fsync(fd), ::close(fd);
#endif
}

bool write_journal(const fs::path& stage, const Journal& j) {
  std::error_code ec;
  std::string text = "# An update of the game in this folder, under way: its next start finishes it or puts it back (re-kit).\n";
  text += "old " + j.old_program + "\n";
  if (!j.record_at.empty()) text += "record " + u8(j.record_at) + "\n";
  for (const std::string& n : j.stay) text += "stay " + n + "\n";
  for (const Item& i : j.items)
    text += (i.kind == Item::kFolder ? "folder " : i.kind == Item::kAside ? "aside " : "file " + i.sum + " ") + u8(i.rel) + "\n";
  text += "end\n";
  const fs::path part = stage / (std::string(kUpdateJournal) + ".part");
  if (!step("write", stage / kUpdateJournal, ec)) return false;
  {
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    f << text;
    if (!f.flush()) return false;
  }
  flush(part);
  fs::rename(part, stage / kUpdateJournal, ec);
#if !defined(_WIN32)
  flush(stage);
#endif
  return !ec;
}

bool read_journal(const fs::path& stage, Journal* j) {
  const std::string text = read_text(stage / kUpdateJournal);
  bool end = false;
  for (size_t at = 0; at < text.size() && !end;) {
    const size_t nl = std::min(text.find('\n', at), text.size());
    const std::string line = text.substr(at, nl - at);
    at = nl + 1;
    const size_t sp = line.find(' ');
    const std::string what = line.substr(0, sp), rest = sp == std::string::npos ? "" : line.substr(sp + 1);
    Item i;
    if (line == "end") end = true;
    else if (what == "old") j->old_program = rest;
    else if (what == "record") j->record_at = fs::u8path(rest);
    else if (what == "stay") j->stay.push_back(rest);
    else if (what == "folder" || what == "aside") i.kind = what == "folder" ? Item::kFolder : Item::kAside, i.rel = fs::u8path(rest);
    else if (what == "file" && rest.find(' ') != std::string::npos) i.sum = rest.substr(0, rest.find(' ')), i.rel = fs::u8path(rest.substr(rest.find(' ') + 1));
    if (!i.rel.empty()) {
      if (!inside(i.rel)) return false;
      j->items.push_back(i);
    }
  }
  return end;
}

// `from` renamed over `to`. Windows won't replace a program or library in use, but lets it be renamed: out of the way
// into the stage's `gone`, cleared later.
bool put_over(const fs::path& stage, const fs::path& from, const fs::path& to, std::error_code& ec) {
  if (!step("move", from, ec)) return false;
  fs::rename(from, to, ec);
#if defined(_WIN32)
  if (ec && plain_file(to)) {
    std::error_code e;
    fs::create_directories(stage / "gone", e);
    fs::path away;
    for (int n = 1; there(away = stage / "gone" / std::to_string(n)); ++n) {}
    fs::rename(to, away, e);
    if (e) return false;
    fs::rename(from, to, ec);
    if (ec) fs::rename(away, to, e);
  }
#else
  (void)stage;
#endif
  return !ec;
}

// A second name of the file `from` at `to`, or a copy checked where the disk has no such names.
bool second_name(const fs::path& from, const fs::path& to, std::error_code& ec) {
  if (there(to) && !remove_one(to, ec)) return false;
  if (!make_folder(to.parent_path(), ec) || !step("link", from, ec)) return false;
  if (fs::is_symlink(fs::symlink_status(from, ec))) return fs::copy_symlink(from, to, ec), !ec;
  fs::create_hard_link(from, to, ec);
  if (!ec) return true;
  ec.clear();
  std::string why;
  if (keep::copy_checked(from, to, &why)) return true;
  return ec = std::make_error_code(std::errc::io_error), false;
}

bool library(const fs::path& rel) {
  const std::string n = lower(u8(rel.filename()));
  return n.ends_with(".dll") || n.ends_with(".dylib") || n.ends_with(".so") || n.find(".so.") != std::string::npos;
}

bool writable(const fs::path& dir) {
  std::error_code ec;
  const fs::path probe = dir / ".rebuild-update-probe";
  { std::ofstream f(probe, std::ios::binary); if (!f) return false; }
  fs::remove(probe, ec);
  return true;
}
bool readable(const fs::path& dir) {
  std::error_code ec;
  fs::directory_iterator it(dir, ec);
  return !ec;
}
bool same_disk(const fs::path& a, const fs::path& b) {
#if defined(_WIN32)
  wchar_t va[MAX_PATH + 1] = {}, vb[MAX_PATH + 1] = {};
  return GetVolumePathNameW(a.c_str(), va, MAX_PATH) && GetVolumePathNameW(b.c_str(), vb, MAX_PATH) && _wcsicmp(va, vb) == 0;
#else
  struct stat sa {}, sb {};
  return ::stat(a.c_str(), &sa) == 0 && ::stat(b.c_str(), &sb) == 0 && sa.st_dev == sb.st_dev;
#endif
}

// The stage taken away, its journal first gone by the caller. A file in use (Windows) stays for a later start.
bool clear_stage(const fs::path& stage) {
  std::error_code ec;
  if (!there(stage)) return true;
  if (!plain_folder(stage)) return false;
  std::vector<fs::path> files, folders;
  keep::walk(stage, &files, &folders);
  bool all = true;
  for (const fs::path& f : files) all = remove_one(stage / f, ec) && all;
  for (auto d = folders.rbegin(); d != folders.rend(); ++d) all = remove_one(stage / *d, ec) && all;
  return remove_one(stage, ec) && all;
}

std::vector<fs::path> folders_of(const std::vector<fs::path>& files) {  // each folder above them once, the inner ones last
  std::set<fs::path> out;
  for (const fs::path& f : files)
    for (fs::path up = f.parent_path(); !up.empty(); up = up.parent_path()) out.insert(up);
  return {out.begin(), out.end()};
}

// The game's own links in its folders: relative ones to a file `names` holds, or to such a link (the record leaves links
// out). Only the folders the record names are looked through.
std::vector<fs::path> own_links(const fs::path& root, const std::vector<fs::path>& in, const std::function<bool(const fs::path&)>& names) {
  std::vector<std::pair<fs::path, fs::path>> links;
  std::error_code ec;
  for (const fs::path& d : in) {
    if (!d.empty() && !plain_folder(root / d)) continue;
    std::error_code e;
    for (auto it = fs::directory_iterator(root / d, e); !e && it != fs::directory_iterator(); it.increment(e)) {
      if (!fs::is_symlink(it->symlink_status(ec))) continue;
      const fs::path to = fs::read_symlink(it->path(), ec);
      if (!ec && !to.empty() && !to.has_root_path()) links.emplace_back(d / it->path().filename(), (d / to).lexically_normal());
    }
  }
  std::vector<fs::path> out;
  for (bool more = true; more;) {
    more = false;
    for (const auto& [l, to] : links) {
      if (std::find(out.begin(), out.end(), l) != out.end()) continue;
      if (names(to) || std::find(out.begin(), out.end(), to) != out.end()) out.push_back(l), more = true;
    }
  }
  return out;
}

// What an old file in the stage was: the game's as it shipped, or the kit's own (true), else the player's.
bool the_games(const fs::path& at, const fs::path& rel, const fs::path& now, const Named& old) {
  if (rel.filename() == fs::path(".DS_Store") || u8(rel.filename()).rfind(keep::kCopying, 0) == 0) return true;
  if (!rel.has_parent_path() && (rel == fs::path(kFilesManifest) || rel == fs::path(kInstalledMark) || lower(u8(rel)) == kPortableMark)) return true;
  std::error_code ec;
  if (fs::is_symlink(fs::symlink_status(at, ec))) {
    const fs::path to = fs::read_symlink(at, ec);
    return !ec && !to.empty() && !to.has_root_path() && inside(rel.parent_path() / to);
  }
  if (const ManifestEntry* e = old.find(rel); e && sum_of(at) == e->sha256) return true;
  return keep::same_file(at, now);
}

// `from` of the player's put in "kept files" as `rel`; the same file there already: only taken from here.
bool keep_file(const fs::path& root, const fs::path& from, const fs::path& rel, std::vector<std::string>* kept) {
  const fs::path to = keep::kept_place(root, rel);
  const fs::path first = root / kKeptFolder / rel;
  std::error_code ec;
  if (there(first) && keep::same_file(from, first)) return remove_one(from, ec);
  if (!keep::give_back(from, to, to, kWho)) return false;
  kept->push_back(u8(to.lexically_relative(root)));
  return true;
}

// The old copy's record: in `old`, else (the new one's is the same) the one in place.
Named old_record(const fs::path& root) {
  const fs::path was = root / kUpdateStage / "old" / kFilesManifest;
  return Named(there(was) ? was : root / kFilesManifest);
}

// `old` and `aside` emptied: the game's deleted, the player's to "kept files". The old record goes last: it tells them apart.
bool drop_old(const fs::path& root, FolderMend* m) {
  const fs::path stage = root / kUpdateStage;
  const Named old = old_record(root);
  bool all = true;
  for (const char* part : {"aside", "old"}) {
    const fs::path d = stage / part;
    if (!there(d)) continue;
    all = keep::drop(d, [&](const fs::path& f) { return the_games(d / f, f, root / f, old); },
                     [&](const fs::path& f) { return keep_file(root, d / f, f, &m->kept); }, {fs::path(kFilesManifest)}) && all;
  }
  return all;
}

// One step of the swap; done already: nothing.
bool do_item(const fs::path& root, const Item& i, std::error_code& ec) {
  const fs::path stage = root / kUpdateStage, at = root / i.rel, fresh = stage / "new" / i.rel;
  ec.clear();
  if (i.kind == Item::kFolder) return make_folder(at, ec);
  if (i.kind == Item::kAside) {  // only what still stands in the way: a file or a link of a folder, or a folder of a file
    if (!there(at) || !there(fresh) || plain_folder(at) == plain_folder(fresh)) return true;
    return move_to(at, stage / "aside" / i.rel, ec);
  }
  if (!there(fresh)) return there(at) || (ec = std::make_error_code(std::errc::no_such_file_or_directory), false);
  if (there(at) && !second_name(at, stage / "old" / i.rel, ec)) return false;
  return put_over(stage, fresh, at, ec);
}

// The swapped update's rest: the launcher's record, what only the old version had, the old files, the stage.
bool finish(const fs::path& root, const Journal& j, FolderMend* m) {
  const fs::path stage = root / kUpdateStage;
  std::error_code ec;
  bool all = true;
  // Left to do only when both versions have the same program, or the release was unpacked by hand over a stopped update.
  for (const Item& i : j.items)
    if (i.kind != Item::kFile || (there(stage / "new" / i.rel) && sum_of(root / i.rel) != i.sum)) all = do_item(root, i, ec) && all;
  if (!all) return false;
  if (!j.record_at.empty() && there(stage / "record") && !put_over(stage, stage / "record", root / j.record_at, ec)) return false;
  // What the old record names and the new version doesn't have. Gone already in part: the old record is still in `old`.
  const Named old = old_record(root), now(root / kFilesManifest);
  if (!old.files.empty() && !now.files.empty()) {
    std::vector<fs::path> had, gone;
    for (const auto& [n, e] : old.files) {
      const fs::path rel = fs::u8path(e.path);
      if (!inside(rel)) continue;
      had.push_back(rel);
      if (std::find(j.stay.begin(), j.stay.end(), u8(*rel.begin())) != j.stay.end()) continue;
      if (!now.files.count(n) && n != kPortableMark) gone.push_back(rel);  // portable.txt: carry_portable_mark's
    }
    std::vector<fs::path> folders = folders_of(had), look = folders;
    look.push_back({});
    std::set<fs::path> fresh;
    for (const Item& i : j.items) fresh.insert(i.rel);
    for (const fs::path& l : own_links(root, look, [&](const fs::path& to) { return old.find(to) && !now.find(to); }))
      if (!fresh.count(l)) all = remove_one(root / l, ec) && all;
    for (const fs::path& f : gone) {
      if (!plain_file(root / f)) continue;
      // Through a link a folder of the player's could be reached: only plain folders on the way.
      bool plain = true;
      for (fs::path up = f.parent_path(); !up.empty(); up = up.parent_path()) plain = plain && plain_folder(root / up);
      if (!plain) continue;
      if (sum_of(root / f) == old.find(f)->sha256) all = remove_one(root / f, ec) && all;
      else all = keep_file(root, root / f, f, &m->kept) && all;
    }
    for (auto d = folders.rbegin(); d != folders.rend(); ++d)
      if (plain_folder(root / *d) && fs::is_empty(root / *d, ec)) remove_one(root / *d, ec);
  }
  if (!all || !drop_old(root, m)) return false;
  return remove_one(stage / kUpdateJournal, ec);
}

// A stop before the program was in: each file swapped put back, the last first.
bool put_back(const fs::path& root, const Journal& j, FolderMend* m) {
  const fs::path stage = root / kUpdateStage;
  std::error_code ec;
  bool all = true;
  for (auto i = j.items.rbegin(); i != j.items.rend(); ++i) {
    const fs::path at = root / i->rel;
    if (i->kind == Item::kFolder) {
      if (plain_folder(at) && fs::is_empty(at, ec)) remove_one(at, ec);
    } else if (i->kind == Item::kAside) {
      const fs::path was = stage / "aside" / i->rel;
      if (there(was) && !there(at)) all = move_to(was, at, ec) && all;
    } else {
      if (there(stage / "new" / i->rel)) continue;  // not swapped
      const fs::path was = stage / "old" / i->rel;
      const std::string now = there(at) ? sum_of(at) : std::string();
      if (there(was)) {
        if (!now.empty() && now != i->sum && now != sum_of(was)) all = keep_file(root, at, i->rel, &m->kept) && all;  // written since
        all = put_over(stage, was, at, ec) && all;
      } else if (now == i->sum) {  // an added one; any other is put back already, or the player's
        all = remove_one(at, ec) && all;
      }
    }
  }
  if (!all) return false;
  // Second names of what is in its place again; anything else in `old` is told as at a finish, by the record in place.
  const Named old(root / kFilesManifest);
  for (const char* part : {"aside", "old"}) {
    const fs::path d = stage / part;
    if (there(d) && !keep::drop(d, [&](const fs::path& f) { return the_games(d / f, f, root / f, old); },
                                [&](const fs::path& f) { return keep_file(root, d / f, f, &m->kept); }, {}))
      return false;
  }
  return remove_one(stage / kUpdateJournal, ec);
}

}  // namespace

std::unique_ptr<FolderLock> FolderLock::take(const std::string& folder, bool* busy) {
  *busy = false;
  const fs::path at = fs::path(folder) / kUpdateLock;
  std::unique_ptr<FolderLock> l(new FolderLock);
  #if defined(_WIN32)
  // Shared with nobody, so the helper script's own hold on it and this one keep each other out; gone with its handle.
  HANDLE h = CreateFileW(at.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  if (h == INVALID_HANDLE_VALUE) return *busy = GetLastError() == ERROR_SHARING_VIOLATION, nullptr;
  l->file_ = h;
  return l;
#else
  l->path_ = at.string();
  for (int tries = 0; tries < 100; ++tries) {
    const int fd = ::open(at.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return nullptr;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) return *busy = errno == EWOULDBLOCK, ::close(fd), nullptr;
    struct stat mine {}, there_now {};  // taken away between the two by the one that held it
    if (::fstat(fd, &mine) == 0 && ::stat(at.c_str(), &there_now) == 0 && mine.st_ino == there_now.st_ino) return l->file_ = fd, std::move(l);
    ::close(fd);
  }
  return nullptr;
#endif
}

FolderLock::~FolderLock() {
#if defined(_WIN32)
  if (file_) CloseHandle(static_cast<HANDLE>(file_));
#else
  if (file_ >= 0) ::unlink(path_.c_str()), ::close(file_);
#endif
}

std::string folder_update_refused(const std::string& folder) {
  const fs::path root(folder);
  if (!root.has_relative_path())  // 2026-11-28
    return "This copy sits at the top of its drive (" + folder + "), so it can't update itself: move its files into a folder, or get the new version from its release page.";
  const Named record(root / kFilesManifest);
  if (record.files.empty() || list_made_later(folder))
    return "This copy's folder (" + folder + ") has no record of the game's files, so it can't update itself: get the new version from its release page.";
  std::vector<fs::path> files;
  for (const auto& [n, e] : record.files)
    if (const fs::path rel = fs::u8path(e.path); inside(rel)) files.push_back(rel);
  std::vector<fs::path> in = folders_of(files);
  in.insert(in.begin(), fs::path());
  for (const fs::path& d : in) {
    const fs::path at = d.empty() ? root : root / d;
    if (!plain_folder(at) && !d.empty()) continue;  // gone, or a link: replaced by the release's
    if (!readable(at))
      return "Not everything of the game in this copy's folder (" + at.string() + ") can be read, so it can't update itself: get the new version from its release page.";
    if (!writable(at))
      return "This copy's folder (" + at.string() + ") can't be changed by this user, so it can't update itself: get the new version from its release page.";
  }
  return {};
}

std::string stage_folder_update(const std::string& folder, std::string* error) {
  const fs::path stage = fs::path(folder) / kUpdateStage;
  std::error_code ec;
  if (there(stage / kUpdateJournal)) return *error = "an earlier update of it is not finished yet: start the game again first", std::string();
  if (!clear_stage(stage)) return *error = stage.string() + ", left by an earlier update, could not be cleared", std::string();
  if (!make_folder(stage, ec)) return *error = stage.string() + " could not be made (" + ec.message() + ")", std::string();
#if defined(_WIN32)
  SetFileAttributesW(stage.c_str(), GetFileAttributesW(stage.c_str()) | FILE_ATTRIBUTE_HIDDEN);
#endif
  return (stage / "new").string();
}

bool prepare_folder_update(const std::string& folder, const std::string& program, const std::vector<std::string>& stay, const std::string& record,
                           const std::string& record_at, std::string* error) {
  const fs::path root(folder), stage = root / kUpdateStage, fresh = stage / "new", prog = fs::path(program);
  std::error_code ec;
  const auto fail = [&](const std::string& why) { return *error = why, clear_stage(stage), false; };
  for (const std::string& n : stay)
    if (!n.empty() && there(fresh / n)) return fail("the new copy holds " + n + ", which stays with the installed copy (no release ships it)");
  std::vector<fs::path> files, folders;
  if (!keep::walk(fresh, &files, &folders) || files.empty()) return fail("the new copy could not be read");
  if (!plain_file(fresh / prog)) return fail("the new copy does not hold the game's program (" + program + ")");
  std::map<fs::path, std::string> sums;
  for (const fs::path& f : files) sums[f] = sum_of(fresh / f);
  {
    const Named own(fresh / kFilesManifest);
    if (own.files.empty()) return fail("the new copy has no record of its files that can be read");
    for (const auto& [n, e] : own.files) {
      const fs::path f = fs::u8path(e.path);
      if (lower(e.path) == kPortableMark) continue;  // carried over from the old copy, or left out with it
      if (!inside(f) || sum_of(fresh / f) != e.sha256) return fail("the new copy is not whole (" + e.path + ")");
    }
  }
  Journal j;
  j.stay = stay;
  j.old_program = sum_of(root / prog);
  if (j.old_program.empty()) return fail("the program to replace is not there: " + (root / prog).string());
  std::vector<Item> before, data, libraries, last;
  // Folders first: one that isn't there is made, a file or a link in its place goes aside.
  std::set<fs::path> made;
  for (const fs::path& d : folders_of(files)) {
    if (plain_folder(root / d)) {
      if (!writable(root / d) || !same_disk(root / d, stage)) return fail((root / d).string() + " can't be changed by this user, or is on another disk");
      continue;
    }
    const bool under_new = made.count(d.parent_path()) > 0;
    if (!under_new && there(root / d)) before.push_back({Item::kAside, "", d});
    before.push_back({Item::kFolder, "", d});
    made.insert(d);
  }
  std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) { return u8(a) < u8(b); });
  for (const fs::path& f : files) {
    const fs::path at = root / f;
    const bool new_folder = made.count(f.parent_path()) > 0;
    if (!new_folder && f != prog && sum_of(at) == sums[f]) continue;  // the same already
    if (!new_folder && there(at) && !plain_file(at) && !fs::is_symlink(fs::symlink_status(at, ec))) before.push_back({Item::kAside, "", f});
#if defined(_WIN32)
    if (!new_folder && plain_file(at)) fs::permissions(at, fs::perms::owner_write, fs::perm_options::add, ec);  // a read-only file can't be replaced
#endif
    (f == prog ? last : library(f) ? libraries : data).push_back({Item::kFile, sums[f], f});
  }
  for (const auto* some : {&before, &data, &libraries, &last}) j.items.insert(j.items.end(), some->begin(), some->end());
  if (!record.empty()) {
    std::ofstream f(stage / "record", std::ios::binary | std::ios::trunc);
    f << record;
    f.close();
    if (!f) return fail("its record could not be written");
    j.record_at = fs::u8path(record_at);
  }
  for (const fs::path& part : {stage / "old", stage / "aside"})
    if (!make_folder(part, ec)) return fail(part.string() + " could not be made (" + ec.message() + ")");
  for (const Item& i : j.items)  // the helper script makes no folder of the stage's
    if (i.kind != Item::kFolder && !make_folder((stage / (i.kind == Item::kAside ? "aside" : "old") / i.rel).parent_path(), ec))
      return fail("the update's folder could not be written to (" + ec.message() + ")");
  for (const Item& i : j.items)
    if (i.kind == Item::kFile && i.sum.rfind("link-", 0) != 0) flush(fresh / i.rel);
  if (!write_journal(stage, j)) return fail("the update's folder could not be written to");
  return true;
}

bool swap_folder_update(const std::string& folder, std::string* error) {
  const fs::path root(folder), stage = root / kUpdateStage;
  std::error_code ec;
  Journal j;
  if (!read_journal(stage, &j)) return *error = "no update is prepared", false;
  for (const Item& i : j.items) {
#if !defined(_WIN32)
    if (&i == j.last())  // all before it on the disk before the program is
      for (const Item& d : j.items)
        if (d.kind == Item::kFile) flush((root / d.rel).parent_path());
#endif
    if (do_item(root, i, ec)) continue;
    *error = say(root / i.rel) + " could not be replaced (" + ec.message() + ")";
    FolderMend m;
    if (put_back(root, j, &m)) clear_stage(stage), *error += "; the old copy is kept";
    else *error += "; the rest of the old copy is put back at the next start";
    return false;
  }
  return true;
}

FolderMend mend_folder_update(const std::string& folder) {
  FolderMend m;
  const fs::path root(folder), stage = root / kUpdateStage;
  if (folder.empty() || !plain_folder(stage)) return m;
  Journal j;
  if (!there(stage / kUpdateJournal)) {  // stopped before anything of the copy was touched, or after all was done
    if (!clear_stage(stage)) m.said.push_back(say(stage) + " could not all go yet: it does at a later start");
    return m;
  }
  if (!read_journal(stage, &j) || !j.last()) {
    m.state = FolderMend::kNotYet;
    m.said.push_back(say(stage / kUpdateJournal) + " can't be read: the update it is of is left as it is");
    return m;
  }
  const Item& last = *j.last();
  const std::string now = sum_of(root / last.rel);
  const bool swapped = !there(stage / "new" / last.rel) || now == last.sum;
  if (swapped) {
    m.state = finish(root, j, &m) ? FolderMend::kFinished : FolderMend::kNotYet;
    m.said.push_back(m.state == FolderMend::kFinished ? "the update's last steps done" : "the update's last steps could not all be done yet: they are at a later start");
  } else if (now == j.old_program || now.empty()) {
    m.state = put_back(root, j, &m) ? FolderMend::kPutBack : FolderMend::kNotYet;
    m.said.push_back(m.state == FolderMend::kPutBack ? "an update had stopped part way: the old version is put back"
                                                     : "an update had stopped part way, and not all of the old version could be put back yet: it is at a later start");
  } else {  // another version unpacked over it: that one stays as it is
    std::error_code ec;
    m.state = drop_old(root, &m) && remove_one(stage / kUpdateJournal, ec) ? FolderMend::kFinished : FolderMend::kNotYet;
    m.said.push_back("an update had stopped part way and another version was put over it: that one stays");
  }
  if (!m.kept.empty()) {
    std::string names;
    for (size_t i = 0; i < m.kept.size() && i < 5; ++i) names += (i ? ", " : "") + m.kept[i];
    m.said.push_back(std::to_string(m.kept.size()) + (m.kept.size() == 1 ? " file of yours was" : " files of yours were") + " in the update's way and " +
                     (m.kept.size() == 1 ? "is" : "are") + " kept: " + names + (m.kept.size() > 5 ? ", and more" : ""));
  }
  if (m.state != FolderMend::kNotYet && !clear_stage(stage)) m.said.push_back(say(stage) + " could not all go yet: it does at a later start");
  return m;
}

std::string windows_folder_script(const std::string& folder, unsigned long pid, const std::string& restart) {
  Journal j;
  const fs::path stage = fs::u8path(folder) / kUpdateStage;
  if (!read_journal(stage, &j) || !j.last() || !script::safe(folder) || !script::safe(restart)) return {};
  const auto named = [](const fs::path& rel) {
    std::string n = u8(rel);
    std::replace(n.begin(), n.end(), '/', '\\');
    return "set \"X=" + n + "\"\r\n";
  };
  std::string held, swap, back;
  for (const Item& i : j.items) {
    if (!script::safe(u8(i.rel))) return {};
    const std::string x = named(i.rel);
    if (i.kind == Item::kFile && (&i == j.last() || library(i.rel))) held += x + "call :held || goto held_out\r\n";
    swap += x + (i.kind == Item::kFolder  ? "call :folder"
                 : i.kind == Item::kAside ? "call :aside"
                                          : "call :put") + " || goto back\r\n";
    back = x + (i.kind == Item::kFolder ? "rd \"%T%\\%X%\" 2>nul\r\n" : i.kind == Item::kAside ? "call :unaside\r\n" : "call :unput\r\n") + back;
  }
  std::string record;
  if (!j.record_at.empty()) {
    if (!script::safe(u8(j.record_at))) return {};
    record = named(j.record_at) + "if exist \"%S%\\record\" move /y \"%S%\\record\" \"%T%\\%X%\" >nul 2>nul\r\n";
  }
  const std::string failed = std::string("> \"") + kUpdateFailedName + "\"\r\n";
  const std::string s = "\"%S%", t = "\"%T%\\%X%\"";
  std::string out = script::wait_for(pid) + "set \"T=" + folder + "\"\r\nset \"S=" + folder + "\\" + kUpdateStage + "\"\r\n";
  // The lock (FolderLock's) held by an open handle over all of the swap, and by nothing the script starts after it.
  out += "set \"in=\"\r\nset /a locks=0\r\n:lock\r\n(\r\ncall :swap\r\n) 9>\"%T%\\" + std::string(kUpdateLock) + "\"\r\n" +
         "if defined in goto unlock\r\nset /a locks+=1\r\nif %locks% GEQ 30 goto busy\r\nping -n 2 127.0.0.1 >nul\r\ngoto lock\r\n" +
         ":busy\r\necho The update was not put in place: the folder can't be written to, or another start of the game is at it." + failed +
         "goto keep\r\n:unlock\r\ndel /f /q \"%T%\\" + kUpdateLock + "\" >nul 2>nul\r\n:keep\r\n" + script::finish(restart);
  // After the script's last line, reached only by call. The program and the libraries are tried first: one in use can't be
  // opened to write, and then nothing is changed.
  out += ":swap\r\nset \"in=1\"\r\nif not exist " + s + "\\" + kUpdateJournal + "\" goto away\r\n" + held + swap + record + "exit /b 0\r\n" +
         ":away\r\necho The update was not put in place: it was put away by another start of the game." + failed + "exit /b 1\r\n" +
         ":held_out\r\necho The update was not put in place: the program is in use." + failed + "exit /b 1\r\n" +
         ":back\r\n" + back + "echo The update was not put in place: a file of the old copy could not be replaced." + failed + "exit /b 1\r\n";
  out += ":held\r\nif not exist " + t + " exit /b 0\r\nset /a n=0\r\n:heldtry\r\n(ver >nul) 8>>" + t + " && exit /b 0\r\ncall :again || exit /b 1\r\ngoto heldtry\r\n";
  out += ":folder\r\nif not exist \"%T%\\%X%\\\" md " + t + " 2>nul\r\nif exist \"%T%\\%X%\\\" exit /b 0\r\nexit /b 1\r\n";
  out += ":aside\r\nif not exist " + t + " exit /b 0\r\nset \"A=%T%\\%X%\"\r\nset \"B=%S%\\aside\\%X%\"\r\ngoto mv\r\n";
  out += ":unaside\r\nif not exist " + s + "\\aside\\%X%\" exit /b 0\r\nif exist " + t + " exit /b 1\r\nset \"A=%S%\\aside\\%X%\"\r\nset \"B=%T%\\%X%\"\r\ngoto mv\r\n";
  // A second name in `old` first (a copy where the disk has none), then the new file over the old one in one step.
  out += ":put\r\nif exist \"%T%\\%X%\\\" exit /b 1\r\nif not exist " + t + " goto putin\r\nset /a n=0\r\n:puttry\r\nif exist " + s + "\\old\\%X%\" del /f /q " + s +
         "\\old\\%X%\" >nul 2>nul\r\nmklink /H " + s + "\\old\\%X%\" " + t + " >nul 2>nul && goto putin\r\ncopy /b /y " + t + " " + s +
         "\\old\\%X%\" >nul 2>nul && goto putin\r\ncall :again || exit /b 1\r\ngoto puttry\r\n:putin\r\nset \"A=%S%\\new\\%X%\"\r\nset \"B=%T%\\%X%\"\r\ngoto mv\r\n";
  out += ":unput\r\nif exist " + s + "\\new\\%X%\" exit /b 0\r\nif not exist " + s + "\\old\\%X%\" (del /f /q " + t +
         " >nul 2>nul & exit /b 0)\r\nset \"A=%S%\\old\\%X%\"\r\nset \"B=%T%\\%X%\"\r\ngoto mv\r\n";
  // A move tried again while its file is held (a scanner reading what the update just wrote, 2026-12-01).
  out += ":mv\r\nset /a n=0\r\n:mvtry\r\nmove /y \"%A%\" \"%B%\" >nul 2>nul && exit /b 0\r\ncall :again || exit /b 1\r\ngoto mvtry\r\n";
  out += ":again\r\nset /a n+=1\r\necho move \"%X%\": try %n% failed>> \"" + std::string(kUpdateRetriesName) + "\"\r\nif %n% GEQ " +
         std::to_string(kHelperMoveTries) + " exit /b 1\r\nset /a w=n/3+2\r\nping -n %w% 127.0.0.1 >nul\r\nexit /b 0\r\n";
  return out;
}

}  // namespace rekit
