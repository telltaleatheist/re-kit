#include "core/played.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace sdlfe::core {
namespace fs = std::filesystem;

namespace {
bool a_day(const std::string& s) {
  if (s.size() != 10 || s[4] != '-' || s[7] != '-') return false;
  for (const size_t i : {0, 1, 2, 3, 5, 6, 8, 9})
    if (s[i] < '0' || s[i] > '9') return false;
  const int y = std::atoi(s.c_str()), m = std::atoi(s.c_str() + 5), d = std::atoi(s.c_str() + 8);
  const int days[] = {31, y % 4 == 0 && (y % 100 != 0 || y % 400 == 0) ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return y > 0 && m >= 1 && m <= 12 && d >= 1 && d <= days[m - 1];
}
}  // namespace

Played::Days Played::read(const std::string& dir) {
  Days out;
  std::ifstream f(fs::path(dir) / kFile, std::ios::binary);
  for (std::string line; std::getline(f, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (const size_t t = line.find('\t'); t != std::string::npos && t > 0 && a_day(line.substr(t + 1))) out[line.substr(0, t)] = line.substr(t + 1);
  }
  return out;
}

std::string Played::last(const std::string& dir, const std::string& game, const std::string& today) const {
  if (!read_ || read_from_ != dir) days_ = read(dir), read_ = true, read_from_ = dir;
  const auto at = days_.find(game);
  return at == days_.end() || at->second > today ? std::string() : at->second;  // as text: the same order
}

void Played::mark(const std::string& dir, const std::string& game, const std::string& today) {
  if (dir.empty() || !a_day(today)) return;
  days_ = read(dir), read_ = true, read_from_ = dir;  // again: another launcher may have written since
  if (days_[game] == today) return;
  days_[game] = today;
  std::error_code ec;
  const fs::path to = fs::path(dir) / kFile, part = to.string() + ".part";
  std::ofstream f(part, std::ios::binary | std::ios::trunc);
  for (const auto& [key, day] : days_) f << key << '\t' << day << '\n';
  f.close();
  if (f) fs::rename(part, to, ec);
  if (!f || ec) fs::remove(part, ec);
}

}  // namespace sdlfe::core
