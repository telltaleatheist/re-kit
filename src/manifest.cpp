#include "rekit/manifest.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "rekit/hash.h"
#include "rekit/player_files.h"
#include "narrow.h"

namespace fs = std::filesystem;

namespace rekit {
namespace {

bool hex64(const std::string& s) {
  if (s.size() != 64) return false;
  for (const char c : s)
    if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
  return true;
}
std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}
std::string file_name(const std::string& rel) {
  const size_t slash = rel.rfind('/');
  return slash == std::string::npos ? rel : rel.substr(slash + 1);
}

// `root`'s files listed in `out`.
bool write_list(const std::string& root, const fs::path& out, const std::vector<LeaveOut>& leave_out, const FilesProgress& progress,
                std::string* error, bool* cancelled) {
  error->clear();
  if (cancelled) *cancelled = false;
  std::error_code ec;
  std::vector<std::string> files;
  std::set<std::string> players;  // the player's own there (rekit/player_files.h): never the game's
  {
    std::ifstream f(fs::path(root) / kPlayerList, std::ios::binary);
    for (std::string line; std::getline(f, line);)
      if (!line.empty() && line[0] != '#') players.insert(keep::folded(fs::path(std::u8string(line.begin(), line.end()))));
  }
  for (fs::recursive_directory_iterator it(fs::path(root), fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    if (!it->is_regular_file(ec) || it->is_symlink(ec)) continue;
    std::string rel;  // a name outside the code page can't be a record's line: not recorded, so never removed as ours
    if (!narrow(fs::relative(it->path(), fs::path(root), ec), &rel)) continue;
    std::replace(rel.begin(), rel.end(), '\\', '/');
    if (ec || rel.empty() || rel == kFilesManifest || rel == std::string(kFilesManifest) + ".part") continue;
    if (rel == kPlayerList || rel == kListMadeLater || rel.rfind(std::string(kKeptFolder) + "/", 0) == 0 || players.count(keep::folded(fs::path(rel)))) continue;
    files.push_back(rel);
  }
  if (ec) return *error = "Could not list " + root + ": " + ec.message(), false;
  std::sort(files.begin(), files.end());
  std::string text;
  int done = 0;
  for (const std::string& rel : files) {
    const fs::path p = fs::path(root) / fs::path(rel);
    std::string sum;
    const auto hash = [&] { return sum.empty() ? (sum = sha256_path_hex(p)) : sum; };
    if (left_out(leave_out, file_name(rel), hash)) continue;
    if (hash().empty()) return *error = "Could not read " + rel, false;
    text += sum + "  " + rel + "\n";
    if (progress && !progress(++done, static_cast<int>(files.size()), rel)) {
      if (cancelled) *cancelled = true;
      return *error = "cancelled", false;
    }
  }
  fs::path part = out;
  part += ".part";
  {
    std::ofstream f(part, std::ios::binary);
    f << text;
    if (!f.good()) {
      fs::remove(part, ec);
      return *error = "Could not write " + out.string(), false;
    }
  }
  fs::rename(part, out, ec);
  if (ec) {
    fs::remove(part, ec);
    return *error = "Could not write " + out.string(), false;
  }
  return true;
}

}  // namespace

bool write_manifest(const std::string& root, const std::vector<LeaveOut>& leave_out, const FilesProgress& progress,
                    std::string* error, bool* cancelled) {
  return write_list(root, fs::path(root) / kFilesManifest, leave_out, progress, error, cancelled);
}

std::string checked_list(const std::string& user_folder, const std::string& root) {
  if (user_folder.empty() || root.empty()) return {};
  std::error_code ec;
  fs::path at = fs::weakly_canonical(fs::path(root), ec);
  if (ec) at = fs::path(root);
  if (!at.has_filename()) at = at.parent_path();  // "game" and "game/" are one folder
  const std::u8string name = at.generic_u8string();
  const std::string sum = sha256_hex(reinterpret_cast<const uint8_t*>(name.data()), name.size());
  return (fs::path(user_folder) / "checked files" / (sum.substr(0, 16) + ".sha256")).string();
}

bool write_checked_list(const std::string& user_folder, const std::string& root, const std::vector<LeaveOut>& leave_out,
                        const FilesProgress& progress, std::string* error) {
  const std::string out = checked_list(user_folder, root);
  if (out.empty()) return *error = "No user folder to keep the list in", false;
  std::error_code ec;
  fs::create_directories(fs::path(out).parent_path(), ec);
  return write_list(root, fs::path(out), leave_out, progress, error, nullptr);
}

bool list_made_later(const std::string& root, const std::string& marker) {
  std::error_code ec;
  const fs::path d(root);
  if (fs::exists(fs::symlink_status(d / kListMadeLater, ec))) return true;
  if (marker.empty() || !fs::is_regular_file(d / marker, ec)) return false;
  const auto setup = fs::last_write_time(d / marker, ec);
  if (ec) return false;
  const auto list = fs::last_write_time(d / kFilesManifest, ec);
  return !ec && list > setup + std::chrono::hours(1);
}

bool parse_manifest(const std::string& text, std::vector<ManifestEntry>* out) {
  out->clear();
  std::istringstream in(text);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    // "<hex>  <path>" (sha256sum's text mode) or "<hex> *<path>" (its binary mode)
    if (line.size() < 67 || line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) return out->clear(), false;
    const std::string sum = line.substr(0, 64), path = line.substr(66);
    if (!hex64(sum) || !is_safe_relative(path)) return out->clear(), false;
    out->push_back({lower(sum), path});
  }
  return true;
}

FilesCheck check_files(const std::string& root, const std::vector<LeaveOut>& leave_out, const FilesProgress& progress,
                       const std::vector<LeaveOut>& rewritten, const std::string& user_folder) {
  FilesCheck r;
  fs::path m = fs::path(root) / kFilesManifest;
  std::error_code ec;
  if (!fs::is_regular_file(m, ec)) m = fs::path(checked_list(user_folder, root));
  if (m.empty() || !fs::is_regular_file(m, ec)) return r;
  r.has_manifest = true;
  std::ifstream f(m, std::ios::binary);
  std::stringstream text;
  text << f.rdbuf();
  std::vector<ManifestEntry> list;
  if (!f.good() && !f.eof()) return r.error = "Could not read " + m.string(), r;
  if (!parse_manifest(text.str(), &list)) return r.error = m.string() + " is not a list of files and their sums", r;
  int done = 0;
  for (const ManifestEntry& e : list) {
    const fs::path p = fs::path(root) / fs::path(e.path);
    std::string sum;
    const auto hash = [&] { return sum.empty() ? (sum = sha256_path_hex(p)) : sum; };
    if (!left_out(leave_out, file_name(e.path), hash) && !left_out(rewritten, file_name(e.path), hash)) {
      if (!fs::is_regular_file(p, ec)) r.missing.push_back(e.path);
      else if (hash() != e.sha256) r.changed.push_back(e.path);
      else ++r.checked;
    }
    if (progress && !progress(++done, static_cast<int>(list.size()), e.path)) return r.cancelled = true, r;
  }
  return r;
}

}  // namespace rekit
