#pragma once
// Whether words can be seen in what was drawn (--check-pages): a picture with them compared with one without. For what
// can't be worked out from a style: a picture behind the words, a font without letters in it.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace rekit::window {

struct Drawn {  // a hidden window's: 4 bytes a point, blue first, multiplied by its alpha
  std::vector<unsigned char> bgra;
  int w = 0, h = 0;
};

// One line of words, in points. Looked at in pieces three times as long as it is high, so that no part of it is lost; over
// a black page and over a white one.
inline bool words_seen(const Drawn& with, const Drawn& without, int left, int top, int right, int bottom) {
  if (with.w != without.w || with.h != without.h || with.bgra.size() != without.bgra.size() || with.bgra.empty()) return false;
  left = std::max(left, 0), top = std::max(top, 0), right = std::min(right, with.w), bottom = std::min(bottom, with.h);
  if (right <= left || bottom <= top) return false;
  const auto light = [](const unsigned char* p, int page) {
    double sum = 0;
    for (int i = 0; i < 3; ++i) {
      const double v = std::min(255.0, p[i] + page * (255 - p[3]) / 255.0) / 255;
      sum += (v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4)) * (i == 0 ? .0722 : i == 1 ? .7152 : .2126);
    }
    return sum + .05;
  };
  const int pieces = std::max(1, (right - left) / (3 * (bottom - top)));
  for (const int page : {0, 255})
    for (int n = 0; n < pieces; ++n) {
      const int from = left + static_cast<int>(static_cast<long long>(right - left) * n / pieces), to = left + static_cast<int>(static_cast<long long>(right - left) * (n + 1) / pieces);
      int differ = 0;
      for (int y = top; y < bottom; ++y)
        for (int x = from; x < to; ++x) {
          const size_t at = (static_cast<size_t>(y) * with.w + x) * 4;
          const unsigned char *a = &with.bgra[at], *b = &without.bgra[at];
          if (std::equal(a, a + 4, b)) continue;
          const double la = light(a, page), lb = light(b, page);
          differ += std::max(la, lb) / std::min(la, lb) >= 2;
        }
      if (differ * 100 < (to - from) * (bottom - top)) return false;
    }
  return true;
}

}  // namespace rekit::window
