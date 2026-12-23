#include "frontend/sdl/text_fit.h"

namespace sdlfe {

std::string fit_middle(const std::string& s, size_t keep, int width, const std::function<int(const std::string&)>& width_of) {
  if (width_of(s) <= width || keep >= s.size()) return s;
  const auto inside = [&](size_t at) { return at < s.size() && (static_cast<unsigned char>(s[at]) & 0xc0) == 0x80; };  // a UTF-8 sequence
  while (inside(keep)) --keep;
  const std::string head = s.substr(0, keep), rest = s.substr(keep);
  for (size_t cut = 1; cut < rest.size(); ++cut) {  // `cut` characters out of the middle
    size_t a = (rest.size() - cut) * 2 / 5, b = rest.size() - cut - a;
    while (inside(keep + a)) --a;  // never a part of a character
    while (inside(s.size() - b)) --b;
    const std::string t = head + rest.substr(0, a) + "..." + rest.substr(rest.size() - b);
    if (width_of(t) <= width) return t;
  }
  return head + "...";
}

std::string widen_spaces(const std::string& s, int space_advance, int size) {
  if (space_advance * 5 >= size || s.find(' ') == std::string::npos) return s;
  std::string out;
  out.reserve(s.size() * 2);
  for (char c : s) {
    out += c;
    if (c == ' ') out += ' ';
  }
  return out;
}

std::vector<std::string> wrap_lines(const std::string& s, int width, const std::function<int(const std::string&)>& width_of) {
  std::vector<std::string> lines;
  std::string line;
  // a word wider than a line: as much as fits on each, broken between characters (never inside a UTF-8 sequence)
  auto long_word = [&](std::string word) {
    while (width_of(word) > width) {
      size_t n = 0;
      for (size_t i = 1; i <= word.size(); ++i) {
        if (i < word.size() && (static_cast<unsigned char>(word[i]) & 0xc0) == 0x80) continue;
        if (width_of(word.substr(0, i)) > width) break;
        n = i;
      }
      if (n == 0)  // not even one character: it goes alone
        for (n = 1; n < word.size() && (static_cast<unsigned char>(word[n]) & 0xc0) == 0x80;) ++n;
      lines.push_back(word.substr(0, n)), word.erase(0, n);
    }
    return word;
  };
  auto add_word = [&](const std::string& word) {
    if (word.empty()) return;
    const std::string tryl = line.empty() ? word : line + " " + word;
    if (width_of(tryl) <= width) { line = tryl; return; }
    if (!line.empty()) lines.push_back(line);
    line = long_word(word);
  };
  std::string word;
  for (char ch : s) {
    if (ch == '\n') add_word(word), word.clear(), lines.push_back(line), line.clear();
    else if (ch == ' ') add_word(word), word.clear();
    else word += ch;
  }
  add_word(word);
  if (!line.empty()) lines.push_back(line);
  return lines;
}

std::string clip_lines(const std::string& s, int lines, int width, const std::function<int(const std::string&)>& width_of, bool* cut) {
  if (cut) *cut = false;
  if (lines < 1 || static_cast<int>(wrap_lines(s, width, width_of).size()) <= lines) return s;
  if (cut) *cut = true;
  static const std::string kMore = "\xe2\x80\xa6";
  auto trimmed = [](std::string t) {
    while (!t.empty() && (t.back() == ' ' || t.back() == ',' || t.back() == ':' || t.back() == ';' || t.back() == '.')) t.pop_back();
    return t;
  };
  auto fits = [&](size_t n) { return static_cast<int>(wrap_lines(trimmed(s.substr(0, n)) + kMore, width, width_of).size()) <= lines; };
  size_t lo = 0, hi = s.size();  // the longest start of `s` that fits with its mark
  while (lo < hi) {
    const size_t mid = (lo + hi + 1) / 2;
    if (fits(mid)) lo = mid;
    else hi = mid - 1;
  }
  while (lo > 0 && lo < s.size() && (static_cast<unsigned char>(s[lo]) & 0xc0) == 0x80) --lo;
  const size_t space = s.rfind(' ', lo);  // a whole word's end, when one is near
  if (lo < s.size() && s[lo] != ' ' && space != std::string::npos && lo - space <= 16) lo = space;
  return trimmed(s.substr(0, lo)) + kMore;
}

}  // namespace sdlfe
