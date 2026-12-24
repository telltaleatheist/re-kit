#include "rekit/cue_audio.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <utility>

#include "source_modules.h"

namespace rekit {
namespace {

constexpr int64_t kSector = 2352;  // a raw CD frame: 588 stereo 16-bit samples
}  // namespace

// Whether the samples from `start` to `end` have the high byte first (docs/cd-audio.md): in the right order a sample is near
// the one before it, in the wrong one it isn't. 32 frames, spread out. `otherwise` when they don't say (silence).
bool detail::high_byte_first(std::istream& in, int64_t start, int64_t end, bool otherwise) {
  constexpr int64_t kLooks = 32;
  double step[2] = {}, energy[2] = {};  // [0] low byte first, [1] high byte first
  unsigned char f[kSector];
  for (int64_t k = 0; k < kLooks; ++k) {
    in.clear();
    in.seekg(start + (end - start) / kSector * k / kLooks * kSector);
    in.read(reinterpret_cast<char*>(f), kSector);
    const auto got = static_cast<size_t>(in.gcount());
    for (size_t i = 4; i + 1 < got; i += 2)
      for (int o = 0; o < 2; ++o) {
        const auto at = [&](size_t p) { return double(int16_t(f[p + o] | f[p + 1 - o] << 8)); };
        const double now = at(i), d = now - at(i - 4);  // the same channel's, a sample before
        step[o] += d * d, energy[o] += now * now;
      }
  }
  in.clear();
  const double low = step[0] * energy[1], high = step[1] * energy[0];  // each step over its own energy, multiplied out
  if (high * 4 < low) return true;
  if (low * 4 < high) return false;
  return otherwise;
}

void detail::cue_wav_header(char* h, uint32_t bytes) {  // 44100 Hz, 16-bit, stereo
  const auto put = [](char* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<char>(v >> 8 * i);
  };
  std::memcpy(h, "RIFF", 4), put(h + 4, 36 + bytes), std::memcpy(h + 8, "WAVEfmt ", 8);
  put(h + 16, 16), put(h + 20, 1 | 2u << 16), put(h + 24, 44100), put(h + 28, 44100 * 4), put(h + 32, 4 | 16u << 16);
  std::memcpy(h + 36, "data", 4), put(h + 40, bytes);
}

bool cue_audio_file_swapped(const std::string& wav_path) {
  std::ifstream in(wav_path, std::ios::binary);
  char h[44];
  if (!in.read(h, sizeof h)) return false;
  // write_cue_audio's own header, but for the two sizes
  static const char kFormat[] = "WAVEfmt \x10\0\0\0\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10\0data";
  static_assert(sizeof kFormat - 1 == 32);
  if (std::memcmp(h, "RIFF", 4) != 0 || std::memcmp(h + 8, kFormat, 32) != 0) return false;
  in.seekg(0, std::ios::end);
  return detail::high_byte_first(in, 44, static_cast<int64_t>(in.tellg()), false);
}

int32_t write_cue_audio(const std::string& cue_path, const std::string& out_dir,
                        const std::function<void(int32_t, uint64_t)>& done, std::string* err,
                        const std::function<bool(uint64_t, uint64_t)>& progress, const std::vector<std::string>& plays,
                        std::string* left) {
  namespace fs = std::filesystem;
  std::vector<CueTrack> tracks;
  if (!read_cue(cue_path, &tracks, err)) return -1;
  const fs::path dir = fs::path(cue_path).parent_path();
  std::error_code ec;
  fs::create_directories(out_dir, ec);
  int32_t written = 0;
  std::map<std::string, detail::CueSound> sounds;  // by file
  std::vector<CueOther> others;
  for (const CueTrack& t : tracks) {
    if (!t.audio) continue;
    auto s = sounds.find(t.file);
    if (s == sounds.end()) s = sounds.emplace(t.file, detail::cue_sound((dir / t.file).string(), t.type)).first;
    const auto in_file = std::count_if(tracks.begin(), tracks.end(), [&](const CueTrack& o) { return o.file == t.file; });
    if (!s->second.kind.empty()) others.push_back({t.file, t.number, s->second.kind, in_file == 1});
  }
  const std::string words = cue_left_words(others, plays);
  const auto other = [&](const CueTrack& t) -> const CueOther* {
    for (const CueOther& o : others)
      if (o.track == t.number && o.file == t.file) return &o;
    return nullptr;
  };
  // Each audio track's span: from its INDEX 01 to the next track's start in
  // the same file, or the sound's end. Another kind of file: whole, or nothing.
  auto span = [&](size_t i) {
    const CueTrack& t = tracks[i];
    const detail::CueSound& s = sounds[t.file];
    if (const CueOther* o = other(t)) return std::make_pair(int64_t{0}, cue_copied(*o, plays) ? s.end : 0);
    int64_t start = s.start + t.index1 * kSector, end = s.end;
    if (i + 1 < tracks.size() && tracks[i + 1].file == t.file) {
      const CueTrack& n = tracks[i + 1];
      end = s.start + (n.index0 >= 0 ? n.index0 : n.index1) * kSector;
    }
    if (end > s.end) end = s.end;
    return std::make_pair(start, end);
  };
  uint64_t total = 0, so_far = 0;
  for (size_t i = 0; i < tracks.size(); ++i) {
    if (!tracks[i].audio) continue;
    const auto [a, b] = span(i);
    if (b > a) total += static_cast<uint64_t>(b - a);
  }
  for (size_t i = 0; i < tracks.size(); ++i) {
    const CueTrack& t = tracks[i];
    if (!t.audio) continue;
    const fs::path bin = dir / t.file;
    fs::file_size(bin, ec);
    if (ec) {
      *err = "cannot read " + bin.string();
      continue;
    }
    const auto [start, end] = span(i);
    if (start >= end) continue;
    std::ifstream src(bin, std::ios::binary);
    const CueOther* whole = other(t);
    const bool swap = !whole && sounds[t.file].start == 0 && detail::high_byte_first(src, start, end, t.motorola);  // a WAV's: low first
    src.seekg(start);
    char name[24];
    std::snprintf(name, sizeof name, "track%02d.%s", t.number, whole ? whole->kind.c_str() : "wav");
    std::ofstream o(fs::path(out_dir) / name, std::ios::binary);
    const auto bytes = static_cast<uint32_t>(end - start);
    if (!whole) {
      char head[44];
      detail::cue_wav_header(head, bytes);
      o.write(head, sizeof head);
    }
    std::vector<char> buf(1 << 20);
    for (int64_t left = end - start; left > 0;) {
      const auto n = static_cast<std::streamsize>(left < static_cast<int64_t>(buf.size()) ? left : static_cast<int64_t>(buf.size()));
      src.read(buf.data(), n);
      if (swap)
        for (size_t k = 0; k + 1 < static_cast<size_t>(src.gcount()); k += 2) std::swap(buf[k], buf[k + 1]);
      o.write(buf.data(), src.gcount());
      if (src.gcount() < n) break;
      left -= n;
      so_far += static_cast<uint64_t>(n);
      if (progress && !progress(so_far, total)) return written;
    }
    if (!o) {
      *err = "cannot write " + (fs::path(out_dir) / name).string();
      continue;
    }
    ++written;
    if (done) done(t.number, bytes);
  }
  if (left) *left = words;
  else if (!words.empty()) *err += (err->empty() ? "" : " ") + words;
  return written;
}

}  // namespace rekit
