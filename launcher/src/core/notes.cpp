#include "core/notes.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

namespace sdlfe::core {
namespace fs = std::filesystem;
namespace u = upgrades::update;

namespace {
fs::path folder(const std::string& dir) { return fs::path(dir) / "whats-new"; }
}  // namespace

Notes::List& Notes::read(const std::string& dir, const std::string& game) const {
  const auto [at, first] = notes_.try_emplace(game);
  if (!first) return at->second;
  std::ifstream f(folder(dir) / (game + ".json"), std::ios::binary);
  const std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (!u::read_notes_cache(json, &at->second)) at->second.clear();
  return at->second;
}

const Notes::List& Notes::of(const std::string& dir, const std::string& game) const { return read(dir, game); }

void Notes::keep(const std::string& dir, const std::string& game, const List& notes, bool merge) {
  if (notes.empty()) return;
  List& known = read(dir, game);
  List now = merge ? u::merge_notes(known, notes) : notes;
  const auto same = [](const u::Notes& a, const u::Notes& b) { return a.tag == b.tag && a.text == b.text; };
  if (std::equal(now.begin(), now.end(), known.begin(), known.end(), same)) return;
  known = std::move(now);
  std::error_code ec;
  fs::create_directories(folder(dir), ec);
  const fs::path to = folder(dir) / (game + ".json"), part = to.string() + ".part";
  std::ofstream f(part, std::ios::binary | std::ios::trunc);
  f << u::notes_cache(known);
  f.close();
  if (f) fs::rename(part, to, ec);
}

const std::string& Notes::seen(const std::string& dir, const std::string& game) const {
  if (!std::exchange(seen_read_, true)) {
    std::ifstream f(folder(dir) / "seen.txt");
    for (std::string line; std::getline(f, line);)
      if (const size_t t = line.find('\t'); t != std::string::npos) seen_[line.substr(0, t)] = line.substr(t + 1);
  }
  return seen_[game];
}

void Notes::mark_seen(const std::string& dir, const std::string& game, const std::string& tag) {
  if (tag.empty() || seen(dir, game) == tag) return;
  seen_read_ = false, seen(dir, game);  // again: another launcher may have written since
  seen_[game] = tag;
  std::error_code ec;
  fs::create_directories(folder(dir), ec);
  std::ofstream f(folder(dir) / "seen.txt", std::ios::trunc);
  for (const auto& [key, version] : seen_)
    if (!version.empty()) f << key << '\t' << version << '\n';
}

}  // namespace sdlfe::core
