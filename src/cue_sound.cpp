#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <utility>

#include "source_modules.h"

// What a cue sheet's AUDIO track's file is (docs/cd-audio.md).
namespace rekit {
namespace {

using Read = std::function<size_t(int64_t at, uint8_t* to, size_t n)>;

uint32_t le32(const uint8_t* b) { return b[0] | b[1] << 8 | b[2] << 16 | static_cast<uint32_t>(b[3]) << 24; }

// A WAV's samples when they are CD sound: 44100 Hz, 16-bit, stereo.
bool cd_wav(const Read& read, int64_t size, int64_t* start, int64_t* end) {
  uint8_t h[40];
  if (read(0, h, 12) != 12 || std::memcmp(h, "RIFF", 4) != 0 || std::memcmp(h + 8, "WAVE", 4) != 0) return false;
  bool cd = false;
  for (int64_t at = 12; read(at, h, 8) == 8;) {
    const int64_t n = le32(h + 4), body = at + 8;
    if (std::memcmp(h, "fmt ", 4) == 0) {
      if (n < 16 || read(body, h, 16) != 16) return false;
      int tag = h[0] | h[1] << 8;
      const bool form = le32(h + 4) == 44100 && h[2] == 2 && h[3] == 0 && h[14] == 16 && h[15] == 0;
      if (tag == 0xfffe && n >= 26 && read(body + 24, h, 2) == 2) tag = h[0] | h[1] << 8;  // WAVE_FORMAT_EXTENSIBLE: its subformat
      cd = form && tag == 1;
    } else if (std::memcmp(h, "data", 4) == 0) {
      *start = body, *end = n == 0 || body + n > size ? size : body + n;  // a size never filled in: to the file's end
      return cd;
    }
    at = body + n + (n & 1);
  }
  return false;
}

// The length of the MPEG layer III frame at `at`, 0 when there is none; `same` keeps what every frame of a file shares.
int64_t mp3_frame(const Read& read, int64_t at, int* same) {
  static const int kRate[2][16] = {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0},
                                   {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0}};
  static const int kHz[3] = {44100, 48000, 32000};
  uint8_t h[4];
  if (read(at, h, 4) != 4 || h[0] != 0xff || (h[1] & 0xe0) != 0xe0) return 0;
  const int version = h[1] >> 3 & 3, layer = h[1] >> 1 & 3, rate = h[2] >> 4, hz = h[2] >> 2 & 3;  // version 3: MPEG 1, 2: 2, 0: 2.5
  if (version == 1 || layer != 1 || rate == 0 || rate == 15 || hz == 3) return 0;
  const int now = version << 4 | hz;
  if (*same >= 0 && *same != now) return 0;
  *same = now;
  const int khz = kHz[hz] / (version == 3 ? 1 : version == 2 ? 2 : 4);
  return (version == 3 ? 144000 : 72000) * int64_t{kRate[version != 3][rate]} / khz + (h[2] >> 1 & 1);
}

// `want` frames in a row from `at`, each where the one before it says; or fewer, two at least, up to the file's end.
bool mp3_frames(const Read& read, int64_t at, int64_t size, int want) {
  int same = -1, n = 0;
  for (; n < want; ++n) {
    const int64_t len = mp3_frame(read, at, &same);
    if (len <= 0) break;
    at += len;
  }
  return n == want || (n >= 2 && at >= size);
}

std::string kind_by_name(const std::string& file, const std::string& type) {
  std::string e = std::filesystem::path(file).extension().string();
  for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  static const std::map<std::string, std::string> kinds = {
      {".mp3", "mp3"},  {".flac", "flac"}, {".ogg", "ogg"}, {".oga", "ogg"}, {".wav", "wav"}, {".aif", "aiff"}, {".aiff", "aiff"}, {".opus", "opus"},
      {".ape", "ape"},  {".wv", "wv"},     {".m4a", "m4a"}, {".aac", "aac"}, {".wma", "wma"}, {".tta", "tta"},  {".tak", "tak"}};
  if (const auto k = kinds.find(e); k != kinds.end()) return k->second;
  return type == "MP3" ? "mp3" : type == "WAVE" ? "wav" : type == "AIFF" ? "aiff" : type == "FLAC" ? "flac" : "";
}

std::string upper(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

bool in(const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); }

}  // namespace

namespace detail {

std::string cue_kind_by_name(const std::string& file, const std::string& type) { return kind_by_name(file, type); }

CueSound cue_wav_sound(const std::vector<uint8_t>& head) {
  CueSound s;
  const auto read = [&](int64_t at, uint8_t* to, size_t n) -> size_t {
    if (at < 0 || at >= static_cast<int64_t>(head.size())) return 0;
    n = std::min(n, head.size() - static_cast<size_t>(at));
    std::memcpy(to, head.data() + at, n);
    return n;
  };
  if (!cd_wav(read, INT64_MAX, &s.start, &s.end)) return {"wav", 0, -1};
  if (s.end == INT64_MAX) s.end = -1;
  return s;
}

CueSound cue_sound(const std::string& path, const std::string& type) {
  CueSound s;
  std::error_code ec;
  const auto size = static_cast<int64_t>(std::filesystem::file_size(path, ec));
  std::ifstream f(path, std::ios::binary);
  if (ec || !f) return s;
  s.end = size;
  const Read read = [&](int64_t at, uint8_t* to, size_t n) {
    f.clear(), f.seekg(at), f.read(reinterpret_cast<char*>(to), static_cast<std::streamsize>(n));
    return static_cast<size_t>(f.gcount());
  };
  uint8_t h[64] = {};
  const size_t got = read(0, h, sizeof h);
  const auto is = [&](size_t at, const char* w) { return got >= at + 4 && std::memcmp(h + at, w, 4) == 0; };
  if (is(0, "RIFF") && is(8, "WAVE")) {
    if (!cd_wav(read, size, &s.start, &s.end)) s = CueSound{"wav", 0, size};
    return s;
  }
  if (is(0, "FORM") && (is(8, "AIFF") || is(8, "AIFC"))) return s.kind = "aiff", s;
  if (is(0, "fLaC")) return s.kind = "flac", s;
  if (is(0, "OggS")) {  // its first packet, after a page header of one packet, names the sound
    const std::string first(h + 28, h + sizeof h);
    return s.kind = first.compare(0, 7, "\x01vorbis") == 0 ? "ogg" : first.compare(0, 8, "OpusHead") == 0 ? "opus" : "other", s;
  }
  // Raw sound can hold an MP3's first bytes by chance: whole CD frames under BINARY need more frames, tag or not.
  const bool raw_said = size % 2352 == 0 && (type == "BINARY" || type == "MOTOROLA");
  int64_t at = 0;
  const bool tag = got >= 10 && std::memcmp(h, "ID3", 3) == 0 && h[3] < 0xff && h[4] < 0xff && ((h[6] | h[7] | h[8] | h[9]) & 0x80) == 0;
  if (tag) {
    at = 10 + (int64_t{h[6]} << 21 | h[7] << 14 | h[8] << 7 | h[9]) + (h[5] & 0x10 ? 10 : 0);
    uint8_t w[4];
    if (read(at, w, 4) == 4 && std::memcmp(w, "fLaC", 4) == 0) return s.kind = "flac", s;
  }
  if ((tag && !raw_said) || mp3_frames(read, at, size, raw_said ? 16 : 4)) return s.kind = "mp3", s;
  s.kind = kind_by_name(path, type);
  if (s.kind == "wav" || s.kind == "aiff") s.kind = size % 2352 == 0 ? "" : "other";  // no header: the raw sound under that name
  return s;
}

std::string cue_track_words(std::vector<int32_t> n) {
  std::sort(n.begin(), n.end());
  std::vector<std::string> runs;  // "2 to 9"
  for (size_t i = 0, j; i < n.size(); i = j) {
    for (j = i + 1; j < n.size() && n[j] == n[j - 1] + 1;) ++j;
    if (j - i < 3) j = i + 1;
    runs.push_back(std::to_string(n[i]) + (j - i > 1 ? " to " + std::to_string(n[j - 1]) : ""));
  }
  std::string which;
  for (size_t i = 0; i < runs.size(); ++i) which += (i == 0 ? "" : i + 1 == runs.size() ? " and " : ", ") + runs[i];
  return (n.size() == 1 ? "Music track " : "Music tracks ") + which;
}

void list_audio(Found* f, const CueTrackAt& t, const std::string& entry, const CueSound& s) {
  int64_t end = t.end < 0 ? s.end : s.start + t.end;
  if (s.end >= 0) end = std::min(end, s.end);
  f->audio.push_back(entry), f->audio_track.push_back(t.number);
  f->audio_start.push_back(s.start + t.start), f->audio_end.push_back(end);
  f->audio_order.push_back(s.start > 0 ? -1 : t.high_first);
}

}  // namespace detail

bool cue_copied(const CueOther& t, const std::vector<std::string>& plays) { return t.alone && in(plays, t.kind); }

std::string cue_left_words(const std::vector<CueOther>& tracks, const std::vector<std::string>& plays) {
  // One sentence for each kind of file, and for each file that holds several tracks.
  std::vector<std::pair<std::pair<std::string, std::string>, std::vector<int32_t>>> groups;
  for (const CueOther& t : tracks) {
    if (cue_copied(t, plays)) continue;
    const auto key = std::make_pair(t.kind, t.alone ? std::string() : t.file);
    auto g = std::find_if(groups.begin(), groups.end(), [&](const auto& x) { return x.first == key; });
    if (g == groups.end()) g = groups.insert(g, {key, {}});
    g->second.push_back(t.track);
  }
  std::string out;
  for (auto& [key, n] : groups) {
    const bool one = n.size() == 1;
    const std::string name = key.first == "ogg" ? "Ogg" : key.first == "opus" ? "Opus" : upper(key.first);
    const std::string a = std::strchr("AEIOM", name[0]) ? "an " : "a ";
    std::string s = detail::cue_track_words(n) + (one ? " is " : " are ");
    if (!key.second.empty()) s += "in one file with other tracks (" + key.second + "), which the setup can't take apart.";
    else if (key.first == "other") s += one ? "a file the setup can't read." : "files the setup can't read.";
    else s += (one ? a + name + " file" : name + " files") + (plays.empty() ? ", which the setup can't use." : ", which this game can't play.");
    out += (out.empty() ? "" : " ") + s + (one ? " It was left out." : " They were left out.");
  }
  return out;
}

}  // namespace rekit
