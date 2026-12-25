#include "core/came_in.h"

#include <filesystem>
#include <fstream>

namespace sdlfe::core {
namespace fs = std::filesystem;

namespace {
bool a_version(const std::string& s) { return s.size() <= 40 && s.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-+_") == std::string::npos; }
}  // namespace

CameIn::All CameIn::read(const std::string& dir) {
  All out;
  std::ifstream f(fs::path(dir) / kFile, std::ios::binary);
  for (std::string line; std::getline(f, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
    if (b == std::string::npos) continue;
    const std::string from = line.substr(a + 1, b - a - 1), to = line.substr(b + 1);
    if (!to.empty() && a_version(from) && a_version(to)) out[line.substr(0, a)] = {from, to, false};
  }
  return out;
}

const CameIn::All& CameIn::all(const std::string& dir) {
  if (!read_ || from_ != dir) {
    for (const auto& [key, one] : read(dir)) all_.insert({key, one});  // what came in here stands over it
    read_ = true, from_ = dir;
  }
  return all_;
}

void CameIn::add(const std::string& dir, const std::string& key, const std::string& from, const std::string& to) {
  all(dir);
  const auto at = all_.find(key);  // two in a row, the first never seen: from where the player last saw it
  const bool unseen = at != all_.end() && !at->second.seen && !at->second.from.empty();
  all_[key] = {unseen ? at->second.from : from, to, false};
  gone_.erase(key), added_.insert(key);
}

bool CameIn::see(const std::string& dir, const std::string& key) {
  all(dir);
  const auto at = all_.find(key);
  if (at == all_.end() || at->second.seen) return false;
  at->second.seen = true, gone_[key] = at->second.to;
  return true;
}

void CameIn::drop(const std::string& dir, const std::string& key) { see(dir, key), all_.erase(key); }

void CameIn::write(const std::string& dir) {
  if (dir.empty()) return;
  All now = read(dir);
  for (const auto& [key, to] : gone_)
    if (const auto at = now.find(key); at != now.end() && at->second.to == to) now.erase(at);
  gone_.clear();
  for (const std::string& key : added_)
    if (const auto at = all_.find(key); at != all_.end() && !at->second.seen) now[key] = at->second;
  added_.clear();
  std::error_code ec;
  const fs::path file = fs::path(dir) / kFile, part = file.string() + ".part";
  if (now.empty()) return void(fs::remove(file, ec));
  std::ofstream f(part, std::ios::binary | std::ios::trunc);
  for (const auto& [key, one] : now) f << key << '\t' << one.from << '\t' << one.to << '\n';
  f.close();
  if (f) fs::rename(part, file, ec);
  if (!f || ec) fs::remove(part, ec);
}

}  // namespace sdlfe::core
