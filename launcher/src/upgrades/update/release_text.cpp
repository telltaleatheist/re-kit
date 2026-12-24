// What a release's text says, read the same for every family: a releases list, a version's numbers, the notes' lines.
#include <cctype>
#include <cstdlib>
#include <utility>

#include "upgrades/update/games.h"

namespace upgrades::update {

bool parse_releases(const std::string& json, std::vector<Release>* out, std::string* error) {
  out->clear();
  std::vector<rekit::Release> read;
  if (!rekit::parse_releases(json, &read, error)) return false;
  for (rekit::Release& r : read) {
    Release rel;
    rel.tag = std::move(r.tag), rel.notes = std::move(r.notes), rel.draft = r.draft, rel.prerelease = r.prerelease;
    rel.assets = std::move(r.files);
    out->push_back(std::move(rel));
  }
  return true;
}

// The numbers of a version: "v1.0.5-264-gHASH" gives 1, 0, 5 (what follows the first '-' is not a part).
std::vector<long> numbers(const std::string& v) {
  std::vector<long> out;
  size_t i = 0;
  while (i < v.size() && !std::isdigit(static_cast<unsigned char>(v[i]))) ++i;  // "v", "pm-v"
  const size_t end = v.find('-', i);
  const std::string core = v.substr(i, end == std::string::npos ? std::string::npos : end - i);
  size_t at = 0;
  while (at < core.size()) {
    const size_t dot = core.find('.', at);
    const std::string part = core.substr(at, dot == std::string::npos ? std::string::npos : dot - at);
    if (part.empty() || part.find_first_not_of("0123456789") != std::string::npos) break;
    out.push_back(std::strtol(part.c_str(), nullptr, 10));
    if (dot == std::string::npos) break;
    at = dot + 1;
  }
  return out;
}

int compare_versions(const std::string& a, const std::string& b) {
  const std::vector<long> x = numbers(a), y = numbers(b);
  if (x.empty() != y.empty()) return x.empty() ? -1 : 1;
  for (size_t i = 0; i < x.size() || i < y.size(); ++i) {
    const long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
    if (p != q) return p < q ? -1 : 1;
  }
  return 0;
}

Platform this_platform() {
#if defined(_WIN32)
  return Platform::kWindows;
#elif defined(__APPLE__)
  return Platform::kMac;
#else
  return Platform::kLinux;
#endif
}

bool release_version(const std::string& v) {
  const size_t d = !v.empty() && v[0] == 'v' ? 1 : 0;
  const size_t dot = v.find('.', d);
  if (dot == std::string::npos || dot == d) return false;
  for (size_t i = d; i < dot; ++i)
    if (!std::isdigit(static_cast<unsigned char>(v[i]))) return false;
  return dot + 1 < v.size() && std::isdigit(static_cast<unsigned char>(v[dot + 1]));
}

std::vector<std::string> notes_lines(const std::string& markdown) {
  std::vector<std::string> out;
  const auto inline_marks = [](std::string s) {
    std::string r;
    for (size_t i = 0; i < s.size(); ++i) {
      if (s[i] == '[') {  // [text](url) -> text
        const size_t close = s.find("](", i);
        const size_t end = close == std::string::npos ? close : s.find(')', close);
        if (end != std::string::npos) {
          r += s.substr(i + 1, close - i - 1);
          i = end;
          continue;
        }
      }
      if (s[i] == '`' || (s[i] == '*' && (i + 1 < s.size() && s[i + 1] == '*'))) {
        if (s[i] == '*') ++i;
        continue;
      }
      if (s[i] == '*' || s[i] == '_') {  // *italic*, _italic_: the mark between letters kept (file_name)
        const bool word_before = i > 0 && std::isalnum(static_cast<unsigned char>(s[i - 1]));
        const bool word_after = i + 1 < s.size() && std::isalnum(static_cast<unsigned char>(s[i + 1]));
        if (!(word_before && word_after)) continue;
      }
      r += s[i];
    }
    return r;
  };
  size_t at = 0;
  bool blank = true;  // no blank first line, none doubled
  while (at <= markdown.size()) {
    const size_t nl = markdown.find('\n', at);
    std::string line = markdown.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
    at = nl == std::string::npos ? markdown.size() + 1 : nl + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    size_t lead = line.find_first_not_of(" \t");
    if (lead == std::string::npos) {
      if (!blank) out.emplace_back(), blank = true;
      continue;
    }
    std::string text = line.substr(lead);
    if (text[0] == '#') {
      text = text.substr(std::min(text.size(), text.find_first_not_of('#')));
      text = text.substr(std::min(text.size(), text.find_first_not_of(" \t")));
      if (text.empty()) {  // a heading with no words (BT-175): a blank line
        if (!blank) out.emplace_back(), blank = true;
        continue;
      }
    } else if ((text[0] == '-' || text[0] == '*') && text.size() > 1 && text[1] == ' ') {
      text = std::string(lead > 1 ? "    " : "") + "\xe2\x80\xa2 " + text.substr(2);  // a nested item indented
    }
    out.push_back(inline_marks(text));
    blank = false;
  }
  while (!out.empty() && out.back().empty()) out.pop_back();
  return out;
}

std::string game_version(const std::string& tag) {
  // After the "v" that starts the numbers: "mw1-v1.0.7" has a digit in its prefix.
  for (size_t i = 0; i + 1 < tag.size(); ++i)
    if (tag[i] == 'v' && tag[i + 1] >= '0' && tag[i + 1] <= '9' && (i == 0 || tag[i - 1] == '-')) return tag.substr(i + 1);
  return tag;
}

// compare_versions reads from the first digit, which in "mw1-v" is mw1's own "1".
int compare_game(const std::string& a, const std::string& b) { return compare_versions(game_version(a), game_version(b)); }

std::string plain_version(const std::string& tag) {
  return tag.size() > 1 && tag[0] == 'v' && std::isdigit(static_cast<unsigned char>(tag[1])) ? tag.substr(1) : tag;
}

}  // namespace upgrades::update
