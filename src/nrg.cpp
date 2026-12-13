#include "rekit/nrg.h"

#include <cstring>

namespace rekit {
namespace {

uint64_t be(const uint8_t* p, int n) {
  uint64_t v = 0;
  for (int i = 0; i < n; ++i) v = v << 8 | p[i];
  return v;
}

constexpr int kMaxChunks = 1000;

}  // namespace

bool read_nrg(const NrgReadAt& at, uint64_t size, std::vector<NrgTrack>* tracks, std::string* error) {
  tracks->clear();
  uint8_t tail[12] = {};
  uint64_t chunks = 0;
  if (size >= 12 && at(size - 12, tail, 12) && std::memcmp(tail, "NER5", 4) == 0) {
    chunks = be(tail + 4, 8);
  } else if (size >= 8 && at(size - 8, tail, 8) && std::memcmp(tail, "NERO", 4) == 0) {
    chunks = be(tail + 4, 4);
  } else {
    return *error = "not a Nero image (no NER5 or NERO footer)", false;
  }
  if (chunks >= size) return *error = "a damaged Nero footer (its chunks start past the end)", false;
  uint64_t off = chunks;
  for (int n = 0; n < kMaxChunks; ++n) {
    uint8_t h[8];
    if (off + 8 > size || !at(off, h, 8)) return *error = "a Nero image cut short (its chunk list ends early)", false;
    const uint64_t len = be(h + 4, 4);
    off += 8;
    if (len > size - off) return *error = "a Nero image cut short (a chunk runs past the end)", false;
    const bool daox = std::memcmp(h, "DAOX", 4) == 0, daoi = std::memcmp(h, "DAOI", 4) == 0;
    if (daox || daoi) {
      std::vector<uint8_t> d(static_cast<size_t>(len));
      if (len && !at(off, d.data(), d.size())) return *error = "a Nero image cut short", false;
      if (d.size() < 22) return *error = "a damaged track chunk", false;
      const unsigned first = d[20], last = d[21];
      const size_t entry = daox ? 42 : 30;
      if (last < first || 22 + (last - first + 1) * entry > d.size()) return *error = "a damaged track chunk", false;
      for (unsigned i = 0; i <= last - first; ++i) {
        const uint8_t* e = &d[22 + i * entry];
        NrgTrack t;
        t.sector = static_cast<uint32_t>(be(e + 12, 2));
        t.mode = e[14];
        const int w = daox ? 8 : 4;
        t.start = be(e + 18 + w, w), t.end = be(e + 18 + 2 * w, w);
        if (t.end > size || t.start > t.end) return *error = "a Nero image cut short (a track runs past the end)", false;
        t.audio = t.mode == 7 || t.mode == 0x10;
        if (t.sector == 2048) t.user = 0;
        else if (t.sector == 2336) t.user = 8;
        else if (t.sector == 2352 || t.sector == 2448) t.user = t.mode == 6 || t.mode == 0x11 ? 24 : 16;
        else if (!t.audio) return *error = "a data track of " + std::to_string(t.sector) + "-byte sectors (2048, 2336, 2352 and 2448 read)", false;
        tracks->push_back(t);
      }
    }
    if (std::memcmp(h, "END!", 4) == 0) return true;
    off += len;
  }
  return *error = "a damaged Nero footer (no end of chunks)", false;
}

const NrgTrack* nrg_data_track(const std::vector<NrgTrack>& tracks) {
  for (const NrgTrack& t : tracks)
    if (!t.audio) return &t;
  return nullptr;
}

int64_t nrg_sniff_start(const uint8_t* head, size_t n) {
  for (const int64_t start : {int64_t{0}, int64_t{307200}}) {
    const size_t at = static_cast<size_t>(start) + 16 * 2048;
    if (n >= at + 6 && head[at] == 1 && std::memcmp(head + at + 1, "CD001", 5) == 0) return start;
  }
  return -1;
}

}  // namespace rekit
