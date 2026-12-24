#include "rekit/player_files.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <set>

#include "narrow.h"
#include "rekit/files.h"
#include "rekit/hash.h"
#include "rekit/manifest.h"
#include "rekit/needs.h"
#include "rekit/shared_original.h"

namespace fs = std::filesystem;

namespace rekit {

DiskStep disk_step = nullptr;

namespace keep {
namespace {

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
std::string u8(const fs::path& p) {  // '/' between folders
  const std::u8string s = p.generic_u8string();
  return std::string(s.begin(), s.end());
}
std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

}  // namespace

bool step(const char* what, const fs::path& p, std::error_code& ec) {
  ec.clear();
  if (disk_step && !disk_step(what, p.string())) ec = std::make_error_code(std::errc::permission_denied);
  return !ec;
}

bool there(const fs::path& p) {
  std::error_code ec;
  return fs::exists(fs::symlink_status(p, ec));
}

bool move_to(const fs::path& from, const fs::path& to, std::error_code& ec) {
  if (there(to)) return ec = std::make_error_code(std::errc::file_exists), false;
  if (step("move", from, ec)) fs::rename(from, to, ec);
  return !ec;
}

bool remove_one(const fs::path& p, std::error_code& ec) {
  if (step("remove", p, ec)) fs::remove(p, ec);
  return !there(p);
}

bool make_folder(const fs::path& p, std::error_code& ec) {
  if (!fs::is_directory(p, ec) && step("folder", p, ec)) fs::create_directories(p, ec);
  return fs::is_directory(p, ec);
}

std::string folded(const fs::path& rel) {
  try {
    std::string n = u8(rel);
#if defined(_WIN32) || defined(__APPLE__)
    n = lower(n);
#endif
    return n;
  } catch (const std::exception&) {
    return {};
  }
}

std::string say(const fs::path& p) { return narrow_or(p, kUnnarrowed); }

bool walk(const fs::path& d, std::vector<fs::path>* files, std::vector<fs::path>* folders, const fs::path& rel) {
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

bool same_file(const fs::path& a, const fs::path& b) {
  std::error_code ec;
  const fs::file_status s = fs::symlink_status(a, ec), t = fs::symlink_status(b, ec);
  if (fs::is_symlink(s) && fs::is_symlink(t)) return fs::read_symlink(a, ec) == fs::read_symlink(b, ec) && !ec;
  if (!fs::is_regular_file(s) || !fs::is_regular_file(t) || fs::file_size(a, ec) != fs::file_size(b, ec) || ec) return false;
  const std::string sum = sha256_path_hex(a);
  return !sum.empty() && sum == sha256_path_hex(b);
}

std::map<std::string, std::string> tree_hashes(const fs::path& p) {
  std::map<std::string, std::string> out;
  std::error_code ec;
  if (fs::is_regular_file(fs::symlink_status(p, ec))) return {{"", sha256_path_hex(p)}};
  for (auto it = fs::recursive_directory_iterator(p, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
    if (it->is_symlink(ec)) {
      it.disable_recursion_pending();
      continue;
    }
    if (it->is_regular_file(ec)) out[fs::relative(it->path(), p, ec).generic_string()] = sha256_path_hex(it->path());
  }
  return out;
}

bool copy_checked(const fs::path& from, const fs::path& to, std::string* why) {
  std::error_code ec;
  const fs::path part = to.parent_path() / (std::string(kCopying) + to.filename().string());  // ours by its name (BT-174)
  fs::remove_all(part, ec);
  if (fs::is_directory(fs::symlink_status(from, ec))) {
    const CopyResult c = copy_folder(from.string(), part.string(), nullptr);
    if (!c.ok) return *why = c.no_space ? "there is not room for it" : c.error, false;
  } else if (!fs::copy_file(from, part, ec)) {
    return *why = ec.message(), false;
  }
  if (tree_hashes(part) != tree_hashes(from)) return fs::remove_all(part, ec), *why = "the copy did not match the original", false;
  fs::rename(part, to, ec);
  if (ec) return *why = ec.message(), fs::remove_all(part, ec), false;
  return true;
}

bool inner_link(const fs::path& d, const fs::path& rel) {
  std::error_code ec;
  if (!fs::is_symlink(fs::symlink_status(d / rel, ec))) return false;
  const fs::path to = fs::read_symlink(d / rel, ec);
  if (ec || to.empty() || to.has_root_path()) return false;
  const fs::path at = (rel.parent_path() / to).lexically_normal();
  return !at.empty() && *at.begin() != fs::path("..") && there(d / at);
}

fs::path app_of(const fs::path& rel) {
  fs::path at;
  for (const fs::path& part : rel) {
    at /= part;
    if (lower(folded(part.extension())) == ".app" && at != rel) return at;
  }
  return {};
}

bool sealed(const std::string& seal, const std::string& program, const fs::path& in) {
  const std::string n = u8(in);
  for (const std::string& own : {std::string("Info.plist"), std::string("PkgInfo"), std::string("CodeResources"), std::string("_CodeSignature/CodeResources"), "MacOS/" + program})
    if (n == own) return true;
  for (fs::path p = in; !p.empty() && *p.begin() != fs::path(".."); p = p.parent_path()) {
    const std::string ext = lower(u8(p.extension()));
    if (p != in && ext != ".framework" && ext != ".app" && ext != ".bundle") continue;  // a nested bundle is sealed whole
    std::string key;
    for (const char c : u8(p)) key += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
    if (seal.find("<key>" + key + "</key>") != std::string::npos) return true;
  }
  return false;
}

fs::path kept_place(const fs::path& dir, const fs::path& rel) {
  fs::path at = dir / kKeptFolder;
  for (const fs::path& part : rel) {
    fs::path n = part;
    if (lower(folded(part.extension())) == ".app") n = part.stem(), n += " app";
    at /= n;
  }
  const fs::path first = at;
  for (int n = 2; there(at); ++n) at = first.parent_path() / first.stem(), at += " " + std::to_string(n), at += first.extension();
  return at;
}

bool give_back(const fs::path& from, const fs::path& at, const fs::path& kept, const std::string& who) {
  std::error_code ec;
  if (there(at) && same_file(from, at)) return remove_one(from, ec);
  bool taken = there(at);  // or a file where one of its folders would be
  for (fs::path up = at.parent_path(); !taken && !fs::is_directory(up, ec) && up.has_relative_path(); up = up.parent_path()) taken = there(up);
  const fs::path& to = taken ? kept : at;
  if (make_folder(to.parent_path(), ec)) {
    std::string why;
    if (move_to(from, to, ec) || (ec == std::errc::cross_device_link && copy_checked(from, to, &why) && remove_one(from, ec))) {
      std::fprintf(stderr, "%s: %s is not the program's: kept at %s\n", who.c_str(), say(from.filename()).c_str(), say(to).c_str());
      return true;
    }
  }
  std::fprintf(stderr, "%s: %s is not the program's and could not be moved out: it stays there\n", who.c_str(), say(from).c_str());
  return false;
}

bool drop(const fs::path& d, const std::function<bool(const fs::path&)>& own, const std::function<bool(const fs::path&)>& give,
          const std::vector<fs::path>& last) {
  std::error_code ec;
  std::vector<fs::path> files, folders, mine[3];
  bool all = walk(d, &files, &folders);
  for (const fs::path& f : files) {
    if (own(f)) mine[fs::is_symlink(fs::symlink_status(d / f, ec)) ? 0 : f.filename() == fs::path("CodeResources") ? 2 : 1].push_back(f);
    else all = give(f) && all;
  }
  const auto is_last = [&](const fs::path& f) { return std::find(last.begin(), last.end(), f) != last.end(); };
  const auto holds_last = [&](const fs::path& folder) {
    return std::any_of(last.begin(), last.end(), [&](const fs::path& l) {
      const fs::path in = l.lexically_relative(folder);
      return !in.empty() && *in.begin() != fs::path("..") && there(d / l);
    });
  };
  for (const auto& some : mine)
    for (const fs::path& f : some)
      if (!is_last(f)) all = remove_one(d / f, ec) && all;
  std::vector<fs::path> after;
  for (auto f = folders.rbegin(); f != folders.rend(); ++f)  // only an empty one goes
    if (holds_last(*f)) after.push_back(*f);
    else all = remove_one(d / *f, ec) && all;
  if (!all) return false;
  for (const fs::path& l : last)
    if (there(d / l) && !remove_one(d / l, ec)) return false;  // what still tells whose it is stays with it
  for (const fs::path& f : after) all = remove_one(d / f, ec) && all;
  return remove_one(d, ec) && all;
}

bool drop_app(const fs::path& d, const std::string& marker, const fs::path& now, const fs::path& kept, const fs::path& name, const std::string& who) {
  const fs::path contents("Contents"), seal_at = contents / "_CodeSignature" / "CodeResources", program(marker);
  const std::string seal = read_text(d / seal_at);
  const auto own = [&](const fs::path& f) {
    if (f.filename() == fs::path(".DS_Store") || f == program) return true;
    if (*f.begin() == contents && sealed(seal, u8(program.filename()), f.lexically_relative(contents))) return true;
    return inner_link(d, f) || (seal.empty() && there(now / f));
  };
  const auto give = [&](const fs::path& f) {
    const fs::path to = kept_place(kept, name / f);
    return give_back(d / f, to, to, who);
  };
  return drop(d, own, give, {seal_at, program});
}

namespace {

const char* const kInstallSays = "rekit: the game files";

// The setup's own at the top of an install, whatever the list says.
bool kit_file(const fs::path& f, const std::string& marker) {
  if (f.filename() == fs::path(".DS_Store")) return true;
  if (*f.begin() == fs::path(kFillStage)) return true;  // a copy that was being put together
  if (f.has_parent_path()) return false;
  for (const std::string& n : {std::string(kFilesManifest), std::string(kSourceRecord), std::string(kFilesManifest) + ".part", std::string(kSourceRecord) + ".part",
                               std::string(kSharedCopyMark), std::string(kUsersRecord), std::string(kPlayerList), std::string(kPlayerList) + ".part", std::string(kListMadeLater), std::string(kFillMark), std::string(kFillLock), marker})
    if (!n.empty() && f == fs::path(n)) return true;
  return false;
}

struct Listed {
  std::map<std::string, std::string> sums;  // folded name, SHA-256
  Listed(const fs::path& d, const std::string& marker) {
    if (list_made_later(d.string(), marker)) return;  // it may name the player's
    std::vector<ManifestEntry> l;
    if (parse_manifest(read_text(d / kFilesManifest), &l))
      for (const ManifestEntry& e : l) sums[folded(fs::path(e.path))] = e.sha256;
  }
  bool any() const { return !sums.empty(); }
  bool names(const fs::path& f) const { return sums.count(folded(f)) > 0; }
  bool as_listed(const fs::path& d, const fs::path& f) const {  // named, and not changed since
    std::error_code ec;
    const auto e = sums.find(folded(f));
    return e != sums.end() && fs::is_regular_file(fs::symlink_status(d / f, ec)) && sha256_path_hex(d / f) == e->second;
  }
};

bool in_kept(const fs::path& f) { return *f.begin() == fs::path(kKeptFolder); }

// `names` added to out's list of the player's files (write_manifest leaves them out). False: not written.
bool note_players(const fs::path& out, const std::set<std::string>& names) {
  std::error_code ec;
  std::string text = read_text(out / kPlayerList);
  if (text.empty()) text = "# The files here that are the player's, not the game's: a setup puts them back and never lists them.\n";
  for (const std::string& n : names)
    if (("\n" + text).find("\n" + n + "\n") == std::string::npos) text += n + "\n";
  const fs::path part = out / (std::string(kPlayerList) + ".part");
  if (!step("write", out / kPlayerList, ec)) return false;
  std::ofstream f(part, std::ios::binary | std::ios::trunc);
  f << text;
  f.close();
  if (f) fs::rename(part, out / kPlayerList, ec);
  if (!f || ec) return fs::remove(part, ec), false;
  return true;
}

}  // namespace

bool drop_old_install(const fs::path& d, const fs::path& out, const std::string& marker) {
  std::error_code ec;
  if (!there(d)) return true;
  if (!fs::is_directory(fs::symlink_status(d, ec))) return remove_one(d, ec);
  const Listed list(d, marker);
  // Their own places first, listed as the player's before any is there: a setup's list must never name them.
  std::vector<fs::path> files, folders;
  walk(d, &files, &folders);
  std::set<fs::path> home, own;
  std::set<std::string> names;
  const std::string known = "\n" + read_text(d / kPlayerList);  // given back by an earlier setup that stopped before its list
  for (const fs::path& f : files) {
    if (kit_file(f, marker) || list.as_listed(d, f) || same_file(d / f, out / f)) {
      own.insert(f);
      continue;
    }
    const std::string n = u8(f);
    if (in_kept(f)) home.insert(f);
    else if ((list.any() || known.find("\n" + n + "\n") != std::string::npos) && !there(out / f) && n.find_first_of("\r\n") == std::string::npos) home.insert(f), names.insert(n);
  }
  if (!names.empty() && !note_players(out, names))
    for (auto it = home.begin(); it != home.end();) it = in_kept(*it) ? std::next(it) : home.erase(it);
  if (!list.any()) std::fprintf(stderr, "%s: %s has no list of the game's files: what differs from the new copy is kept\n", kInstallSays, say(d).c_str());
  return drop(d, [&](const fs::path& f) { return own.count(f) > 0; }, [&](const fs::path& f) {
    const fs::path kept = kept_place(out, in_kept(f) ? f.lexically_relative(kKeptFolder) : f);
    return give_back(d / f, home.count(f) ? out / f : kept, kept, kInstallSays);
  }, marker.empty() ? std::vector<fs::path>{kPlayerList, kFilesManifest, kListMadeLater} : std::vector<fs::path>{kPlayerList, kFilesManifest, kListMadeLater, marker});
}

}  // namespace keep

InstallFiles install_files(const std::string& install, const std::string& marker) {
  InstallFiles r;
  const keep::Listed list(fs::path(install), marker);
  r.listed = list.any();
  std::vector<fs::path> files, folders;
  if (r.listed) keep::walk(install, &files, &folders);
  for (const fs::path& f : files)
    if (!keep::kit_file(f, marker) && !list.names(f)) r.others.push_back(keep::say(f));
  std::sort(r.others.begin(), r.others.end());
  return r;
}

namespace {
// `d`, an install renamed aside in `dir`, taken away by its list; the files given to "kept files" counted.
bool drop_removed(const fs::path& d, const fs::path& dir, const std::string& marker, int* kept) {
  using namespace keep;
  const Listed list(d, "");  // asked of the setup's own file before it was renamed
  const bool all = drop(d, [&](const fs::path& f) { return kit_file(f, marker) || list.as_listed(d, f); }, [&](const fs::path& f) {
    const fs::path to = kept_place(dir, "install" / (in_kept(f) ? f.lexically_relative(kKeptFolder) : f));
    const bool ok = give_back(d / f, to, to, kInstallSays);
    *kept += ok;
    return ok;
  }, {fs::path(kFilesManifest)});
  if (!all) std::fprintf(stderr, "%s: %s could not all go yet: it does at a later start\n", kInstallSays, say(d).c_str());
  return all;
}
}  // namespace

bool remove_install(const std::string& install, const std::string& marker, int* kept, std::string* why) {
  std::error_code ec;
  const fs::path at(install), dir = at.parent_path();
  *kept = 0;
  if (!fs::is_directory(fs::symlink_status(at, ec))) return *why = "it is not a folder of its own", false;
  stage_folder(install);  // a put in place stopped part way finished, an old stage cleared
  if (filling(install)) return *why = "its files were being put in place and that could not be finished", false;
  if (!keep::Listed(at, marker).any()) return *why = "it has no list of which files are the game's", false;
  fs::path going = dir / kInstallGoing;
  for (int n = 2; keep::there(going); ++n) going = dir / (kInstallGoing + ("-" + std::to_string(n)));
  if (!keep::move_to(at, going, ec)) return *why = ec.message(), false;
  drop_removed(going, dir, marker, kept);
  return true;
}

void finish_install_removals(const std::string& dir, const std::string& marker) {
  std::error_code ec;
  std::vector<fs::path> found;
  if (dir.empty()) return;
  for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
    if (const std::string n = keep::folded(it->path().filename());
        n == kInstallGoing || n.rfind(std::string(kInstallGoing) + "-", 0) == 0)
      if (std::error_code e; fs::is_directory(it->symlink_status(e))) found.push_back(it->path());
  for (const fs::path& d : found) {
    int kept = 0;
    if (fs::is_empty(d, ec)) keep::remove_one(d, ec);
    else if (keep::Listed(d, "").any()) drop_removed(d, dir, marker, &kept);  // one with no list: an older launcher's, left alone
  }
}

}  // namespace rekit
