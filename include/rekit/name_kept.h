#pragma once
#include <functional>
#include <string>

namespace rekit {

// `path` on one line of `width`, for a screen that shortens it in the middle: `cut`, its own shortened words, when they
// still end in the file's whole name; else the path's start (at least `keep` bytes), "..." and that name. A name too
// long for the line itself: `cut`.
inline std::string name_kept(const std::string& path, const std::string& cut, int width,
                             const std::function<int(const std::string&)>& width_of, size_t keep = 3) {
  const size_t last = path.find_last_not_of("/\\"), at = last == std::string::npos ? last : path.find_last_of("/\\", last);
  if (at == std::string::npos || cut == path) return cut;
  const std::string name = path.substr(at);  // its separator with it
  if (cut.size() >= name.size() && cut.compare(cut.size() - name.size(), name.size(), name) == 0) return cut;
  for (size_t head = at; head >= keep && head > 0; --head) {
    if ((static_cast<unsigned char>(path[head]) & 0xC0) == 0x80) continue;  // never a part of a character
    const std::string t = path.substr(0, head) + "..." + name;
    if (width_of(t) <= width) return t;
  }
  return cut;
}

}  // namespace rekit
