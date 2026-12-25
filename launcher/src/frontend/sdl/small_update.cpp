#include "frontend/sdl/small_update.h"

#include "frontend/sdl/sdl_games.h"   // unzip_staged
#include "frontend/sdl/sdl_update.h"  // run_program

#include "rekit/hash.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>

#if defined(__APPLE__)
#include <copyfile.h>
#include <sys/xattr.h>
#endif

namespace sdlfe::small_update {
namespace fs = std::filesystem;

namespace {
constexpr const char* kStagingMark = ".rebuild-staging";  // sdl_games' own, in what it unpacks

std::string read_text(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

std::string sum_of_text(const std::string& t) { return rekit::sha256_hex(reinterpret_cast<const uint8_t*>(t.data()), t.size()); }

bool plain_file(const fs::path& p) {
  std::error_code ec;
  return fs::is_regular_file(fs::symlink_status(p, ec));
}

// chromium-<numbers and dots>: the only names a package gives the folder.
bool chromium_name(const std::string& n) {
  return n.size() > 9 && n.rfind("chromium-", 0) == 0 && n.find_first_not_of("0123456789.", 9) == std::string::npos;
}

std::vector<fs::path> chromium_folders(const fs::path& in) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (fs::directory_iterator it(in, ec), end; !ec && it != end; it.increment(ec))
    if (chromium_name(it->path().filename().u8string()) && fs::symlink_status(it->path(), ec).type() == fs::file_type::directory) out.push_back(it->path());
  return out;
}

bool window_file(const std::string& name) {  // the window's own beside Chromium's, and one an update set aside
  return name == kList || name == "launcher-window.dll" || name.find(".update-old") != std::string::npos;
}

bool inside(const std::string& path) {
  const fs::path p = fs::u8path(path);
  return !path.empty() && p.is_relative() && std::find(p.begin(), p.end(), "..") == p.end();
}

// Where an AppImage's files begin: its start program is an ELF file that ends with its section table; after it a
// squashfs, its superblock 96 bytes.
uint64_t squashfs_files(const fs::path& p) {
  unsigned char h[64];
  std::ifstream f(p, std::ios::binary);
  if (!f.read(reinterpret_cast<char*>(h), sizeof h) || std::memcmp(h, "\177ELF\2\1", 6) != 0)
    return 0;
  uint64_t at = 0;
  for (int i = 7; i >= 0; --i) at = at << 8 | h[0x28 + i];
  at += static_cast<uint64_t>(h[0x3a] | h[0x3b] << 8) * static_cast<uint64_t>(h[0x3c] | h[0x3d] << 8);
  char magic[4];
  std::error_code ec;
  if (at > fs::file_size(p, ec) || ec || !f.seekg(static_cast<std::streamoff>(at)) || !f.read(magic, 4) || std::memcmp(magic, "hsqs", 4) != 0) return 0;
  return at + 96;
}

uint64_t run_bytes(const List& list) {
  const std::string& n = list.files.empty() ? list.text : list.files.front().first;
  return n.empty() || n.size() > 12 || n.find_first_not_of("0123456789") != std::string::npos ? 0 : std::stoull(n);
}

bool copy_bytes(std::ifstream& from, uint64_t at, uint64_t n, std::ofstream& to, const Going& going) {
  std::vector<char> buf(1 << 20);
  from.clear();
  if (!from.seekg(static_cast<std::streamoff>(at))) return false;
  while (n) {
    const auto some = static_cast<std::streamsize>(std::min<uint64_t>(n, buf.size()));
    if (!going() || !from.read(buf.data(), some) || !to.write(buf.data(), some)) return false;
    n -= static_cast<uint64_t>(some);
  }
  return true;
}

std::string join_appimage(const Copy& copy, const List& list, const rekit::ReleaseFile& whole, const std::string& file, const fs::path& to, const Going& going) {
  std::error_code ec;
  const uint64_t old = squashfs_files(copy.package), head = squashfs_files(file), run = run_bytes(list), all = fs::file_size(file, ec);
  if (!old || !head || !run || ec || head > all) return "one of the two is no AppImage";
  {
    std::ifstream was(copy.package, std::ios::binary), now(fs::path(file), std::ios::binary);
    std::ofstream f(to, std::ios::binary | std::ios::trunc);
    if (!copy_bytes(now, 0, head, f, going) || !copy_bytes(was, old, run, f, going) || !copy_bytes(now, head, all - head, f, going) || !f.flush()) return "it could not be written";
  }
  if (fs::file_size(to, ec) != whole.size || rekit::sha256_path_hex(to) != whole.sha256) return "what came of it is not the whole one";
  return {};
}

#if defined(__APPLE__)
std::string join_app(const Copy& copy, const List& list, const rekit::ReleaseFile& whole, const std::string& file, const fs::path& in, const Going& going, fs::path* out) {
  std::error_code ec;
  std::string said;
  if (run_program({"/usr/bin/ditto", "-x", "-k", file, in.string()}, 120, &said, nullptr, true) != 0) return "it could not be unpacked (" + said + ")";
  std::vector<fs::path> apps;
  for (const auto& e : fs::directory_iterator(in, ec)) apps.push_back(e.path());
  if (apps.size() != 1 || apps[0].extension() != ".app") return "it holds no app";
  *out = apps[0];
  const std::string& first = list.files.front().first;
  const std::string framework = first.substr(0, first.find(".framework/") + std::strlen(".framework"));
  const fs::path to = *out / framework;
  if (fs::exists(fs::symlink_status(to, ec))) return "it has a Chromium of its own";
  // The same blocks on the disk where it can (APFS), else copied.
  if (copyfile((copy.files / framework).c_str(), to.c_str(), nullptr, COPYFILE_CLONE | COPYFILE_RECURSIVE) != 0) return "Chromium could not be copied (" + std::string(std::strerror(errno)) + ")";
  removexattr(to.c_str(), "com.apple.quarantine", XATTR_NOFOLLOW);
  for (const auto& e : fs::recursive_directory_iterator(to, ec)) removexattr(e.path().c_str(), "com.apple.quarantine", XATTR_NOFOLLOW);
  if (!going()) return "stopped";
  if (sum_of_text(tree_list(*out, {}, true)) != whole.small_file.whole) return "what came of it is not the whole one";
  said.clear();
  if (run_program({"/usr/bin/codesign", "--verify", "--deep", "--strict", out->string()}, 120, &said, nullptr, true) != 0) return "its signature does not hold (" + said + ")";
  return {};
}
#endif
}  // namespace

bool list_of(const Copy& copy, const std::string& keeps, List* out) {
  std::vector<fs::path> at;
  if (copy.kind == Kind::kNone || copy.files.empty() || keeps.empty()) return false;
  if (copy.kind == Kind::kApp) at.push_back(copy.files / "Contents" / "Resources");
  else at = chromium_folders(copy.files);
  for (const fs::path& p : at) {
    List l;
    l.text = read_text(p / kList);
    if (l.text.empty() || sum_of_text(l.text) != keeps) continue;
    for (size_t i = 0; i < l.text.size();) {
      const size_t end = std::min(l.text.find('\n', i), l.text.size());
      if (end - i < 67 || l.text.compare(i + 64, 2, "  ") != 0 || !inside(l.text.substr(i + 66, end - i - 66))) return false;
      l.files.emplace_back(l.text.substr(i + 66, end - i - 66), l.text.substr(i, 64));
      i = end + 1;
    }
    return *out = std::move(l), true;
  }
  return false;
}

uint64_t bytes_of(const Copy& copy, const List& list) {
  if (copy.kind == Kind::kAppImage) return run_bytes(list);
  uint64_t n = 0;
  for (const auto& [path, sum] : list.files) {
    std::error_code ec;
    if (const uint64_t s = fs::file_size(copy.files / fs::u8path(path), ec); !ec) n += s;
  }
  return n;
}

std::string wrong_with(const Copy& copy, const List& list, const Going& going) {
  if (list.files.empty()) return "its list names nothing";
  if (copy.kind == Kind::kAppImage) {  // its sum comes with the whole one's: made of the same bytes or not at all
    std::error_code ec;
    const uint64_t at = squashfs_files(copy.package), n = run_bytes(list);
    if (!at || !n || fs::file_size(copy.package, ec) < at + n) return "the AppImage is not as it was made";
    std::ifstream f(copy.package, std::ios::binary);
    f.seekg(static_cast<std::streamoff>(at));
    rekit::Sha256 h;
    std::vector<char> buf(1 << 20);
    for (uint64_t left = n; left;) {
      const auto some = static_cast<std::streamsize>(std::min<uint64_t>(left, buf.size()));
      if (!going()) return "stopped";
      if (!f.read(buf.data(), some)) return "the AppImage can't be read";
      h.add(reinterpret_cast<const uint8_t*>(buf.data()), static_cast<size_t>(some)), left -= static_cast<uint64_t>(some);
    }
    return h.hex() == list.files.front().second ? "" : "the AppImage was changed";
  }
  std::set<std::string> named;
  for (const auto& [path, sum] : list.files) {
    const fs::path p = copy.files / fs::u8path(path);
    if (!going()) return "stopped";
    if (!plain_file(p)) return path + " is missing";
    if (rekit::sha256_path_hex(p) != sum) return path + " was changed";
    named.insert(path);
  }
  const std::string& first = list.files.front().first;
  const std::string folder = copy.kind == Kind::kApp ? first.substr(0, first.find(".framework/") + std::strlen(".framework")) : first.substr(0, first.find('/'));
  std::error_code ec;
  fs::recursive_directory_iterator it(copy.files / fs::u8path(folder), ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    if (fs::symlink_status(it->path(), ec).type() == fs::file_type::directory) continue;
    const std::string rel = it->path().lexically_relative(copy.files).generic_u8string();
    if (!named.count(rel) && (copy.kind == Kind::kApp || !window_file(it->path().filename().u8string()))) return rel + " is not ours";
  }
  return ec ? "its folder can't be read" : "";
}

std::string tree_list(const fs::path& folder, const std::vector<std::pair<std::string, std::string>>& also, bool modes) {
  std::error_code ec;
  std::vector<std::pair<std::string, std::string>> all;  // path, line
  for (const auto& [path, sum] : also) all.emplace_back(path, sum + "  " + path + "\n");
  fs::recursive_directory_iterator it(folder, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    const fs::file_status st = fs::symlink_status(it->path(), ec);
    if (st.type() == fs::file_type::directory) continue;
    if (!fs::is_regular_file(st)) return {};
    const std::string rel = it->path().lexically_relative(folder).generic_u8string();
    if (rel == kStagingMark) continue;
    const bool runs = modes && (st.permissions() & fs::perms::owner_exec) != fs::perms::none;
    all.emplace_back(rel, rekit::sha256_path_hex(it->path()) + (runs ? " *" : "  ") + rel + "\n");
  }
  if (ec) return {};
  std::sort(all.begin(), all.end());
  std::string out;
  for (const auto& [path, line] : all) out += line;
  return out;
}

void clear_joined(const fs::path& dir) {
  std::error_code ec;
  fs::remove_all(dir / kJoined, ec);
}

std::string join(const Copy& copy, const List& list, const rekit::ReleaseFile& whole, const std::string& file, const fs::path& dir, const Going& going, std::string* out) {
  std::error_code ec;
  clear_joined(dir);
  const fs::path in = dir / kJoined;
  *out = file;
  std::string why;
  switch (copy.kind) {
    case Kind::kSetup: return {};  // its files are its own, the rest wrong_with has looked at; it looks again itself (installer.iss)
    case Kind::kFolder: {
      if (!games::unzip_staged(file, in.u8string(), &why)) why = "it could not be unpacked (" + why + ")";
      else if (sum_of_text(tree_list(in, list.files, false)) != whole.small_file.whole) why = "what came of it is not the whole one";
      clear_joined(dir);
      return why;
    }
    case Kind::kAppImage: {
      fs::create_directories(in, ec);
      const fs::path to = in / fs::u8path(whole.name);
      why = join_appimage(copy, list, whole, file, to, going);
      *out = to.u8string();
      break;
    }
#if defined(__APPLE__)
    case Kind::kApp: {
      fs::create_directories(in, ec);
      fs::path app;
      why = join_app(copy, list, whole, file, in, going, &app);
      *out = app.string();
      break;
    }
#endif
    default: why = "no such copy on this system";
  }
  if (!why.empty()) clear_joined(dir);
  else fs::remove(fs::u8path(file), ec);
  return why;
}

void clear_other_chromium(const fs::path& folder, const std::string& own) {
  std::error_code ec;
  if (!fs::is_directory(folder / own, ec)) return;  // a build without one of its own
  for (const fs::path& old : chromium_folders(folder)) {
    if (old.filename() == own) continue;
    List l;
    const std::string text = read_text(old / kList);
    if (text.empty() || !list_of({Kind::kFolder, folder, {}}, sum_of_text(text), &l)) continue;
    const std::string name = old.filename().u8string() + "/";
    bool all = std::all_of(l.files.begin(), l.files.end(), [&](const auto& f) { return f.first.rfind(name, 0) == 0; });
    if (!all) continue;
    for (const auto& [path, sum] : l.files) {
      const fs::path p = folder / fs::u8path(path);
      if (fs::symlink_status(p.parent_path(), ec).type() != fs::file_type::directory) continue;
      if (plain_file(p) && !fs::remove(p, ec)) all = false;
    }
    if (!all) continue;  // one is held: again at the next start
    std::vector<fs::path> rest;
    for (const auto& e : fs::directory_iterator(old, ec))
      if (window_file(e.path().filename().u8string()) && plain_file(e.path())) rest.push_back(e.path());
    for (const fs::path& p : rest) fs::remove(p, ec);
    for (const char* in : {"locales", ""}) fs::remove(*in ? old / in : old, ec);  // when empty
    std::printf(REKIT_LOG "launcher: update: the earlier %s removed\n", old.filename().u8string().c_str());
  }
}

}  // namespace sdlfe::small_update
