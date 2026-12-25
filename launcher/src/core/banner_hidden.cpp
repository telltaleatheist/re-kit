#include "core/banner_hidden.h"

#include <filesystem>
#include <fstream>

namespace sdlfe::core {
namespace fs = std::filesystem;

namespace {
std::set<std::string> read(const std::string& dir) {
  std::set<std::string> out;
  std::ifstream f(fs::path(dir) / BannerHidden::kFile, std::ios::binary);
  for (std::string line; std::getline(f, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty()) out.insert(line);
  }
  return out;
}
}  // namespace

bool BannerHidden::has(const std::string& dir, const std::string& key) const {
  if (!read_ || read_from_ != dir) keys_ = read(dir), read_ = true, read_from_ = dir;
  return keys_.count(key) > 0;
}

bool BannerHidden::set(const std::string& dir, const std::string& key, bool hidden) {
  if (dir.empty()) return false;
  std::set<std::string> keys = read(dir);  // again: another launcher may have written since
  if (hidden ? keys.insert(key).second : keys.erase(key) > 0) {
    std::error_code ec;
    const fs::path to = fs::path(dir) / kFile, part = to.string() + ".part";
    std::ofstream f(part, std::ios::binary | std::ios::trunc);
    for (const std::string& k : keys) f << k << '\n';
    f.close();
    if (f) fs::rename(part, to, ec);
    if (!f || ec) return fs::remove(part, ec), false;
  }
  keys_ = std::move(keys), read_ = true, read_from_ = dir;
  return true;
}

}  // namespace sdlfe::core
