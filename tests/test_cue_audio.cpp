// The disc image's CD audio as music files (rekit/cue_audio.h).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "rekit/cue_audio.h"

namespace {
namespace fs = std::filesystem;

// `frames` raw CD frames, frame i's bytes all (i + seed) & 0xff.
void write_bin(const fs::path& p, int frames, int seed) {
  std::ofstream o(p, std::ios::binary);
  std::vector<char> f(2352);
  for (int i = 0; i < frames; ++i) {
    std::fill(f.begin(), f.end(), static_cast<char>((i + seed) & 0xff));
    o.write(f.data(), static_cast<std::streamsize>(f.size()));
  }
}

std::vector<unsigned char> read_all(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}  // namespace

// A Redump-style image: a data track, then two audio tracks in one bin (the
// first with a 2 s pregap, the second's INDEX 00 ending the first), and a
// third audio track in a bin of its own with a pregap.
TEST(cue_audio_writes_each_audio_track_from_index_01) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / "cue_audio";
  std::error_code ec;
  fs::remove_all(d, ec);
  fs::create_directories(d, ec);
  write_bin(d / "data.bin", 300, 0);
  write_bin(d / "music.bin", 150 + 400 + 75 + 200, 7);  // pregap 150, track 2 400, gap 75, track 3 200
  write_bin(d / "t4.bin", 150 + 100, 3);
  {
    std::ofstream c(d / "disc.cue");
    c << "FILE \"data.bin\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n"
      << "FILE \"music.bin\" BINARY\r\n  TRACK 02 AUDIO\r\n    INDEX 00 00:00:00\r\n    INDEX 01 00:02:00\r\n"
      << "  TRACK 03 AUDIO\r\n    INDEX 00 00:07:25\r\n    INDEX 01 00:08:25\r\n"
      << "FILE \"t4.bin\" BINARY\r\n  TRACK 04 AUDIO\r\n    INDEX 00 00:00:00\r\n    INDEX 01 00:02:00\r\n";
  }
  std::vector<rekit::CueTrack> tracks;
  std::string err;
  EXPECT(rekit::read_cue((d / "disc.cue").string(), &tracks, &err));
  EXPECT(tracks.size() == 4 && !tracks[0].audio && tracks[1].audio && tracks[2].file == "music.bin");
  EXPECT(tracks[2].index0 == 550 && tracks[2].index1 == 625);
  std::vector<int32_t> done;
  const int32_t n = rekit::write_cue_audio((d / "disc.cue").string(), (d / "music").string(),
                                              [&](int32_t t, uint64_t) { done.push_back(t); }, &err);
  std::printf("  cue: %d tracks written (%s)\n", n, err.c_str());
  EXPECT(n == 3 && done == std::vector<int32_t>({2, 3, 4}) && err.empty());
  EXPECT(!fs::exists(d / "music" / "track01.wav"));
  struct Want { const char* file; int frames, first; };
  for (const Want& w : {Want{"track02.wav", 400, (150 + 7) & 0xff}, Want{"track03.wav", 200, (625 + 7) & 0xff},
                        Want{"track04.wav", 100, (150 + 3) & 0xff}}) {
    const std::vector<unsigned char> b = read_all(d / "music" / w.file);
    const size_t data = static_cast<size_t>(w.frames) * 2352;
    EXPECT(b.size() == 44 + data);
    if (b.size() != 44 + data) continue;
    EXPECT(std::string(b.begin(), b.begin() + 4) == "RIFF" && std::string(b.begin() + 36, b.begin() + 40) == "data");
    const uint32_t rate = b[24] | b[25] << 8 | b[26] << 16 | static_cast<uint32_t>(b[27]) << 24;
    EXPECT(rate == 44100 && b[22] == 2 && b[34] == 16);
    EXPECT(b[44] == w.first && b[44 + data - 1] == static_cast<unsigned char>(w.first + w.frames - 1));
  }
  // A cue without tracks, and one missing its INDEX 01.
  { std::ofstream(d / "empty.cue") << "REM nothing\n"; }
  EXPECT(rekit::write_cue_audio((d / "empty.cue").string(), (d / "m2").string(), nullptr, &err) == -1);
  { std::ofstream(d / "noindex.cue") << "FILE \"t4.bin\" BINARY\n  TRACK 01 AUDIO\n"; }
  EXPECT(rekit::write_cue_audio((d / "noindex.cue").string(), (d / "m2").string(), nullptr, &err) == -1);
}

// docs/cd-audio.md: the samples say which byte is first, whatever the cue says; the cue does when they can't.
TEST(cue_audio_samples_come_out_low_byte_first) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / "cue_order";
  std::error_code ec;
  fs::remove_all(d, ec);
  fs::create_directories(d, ec);
  constexpr int kFrames = 75, kSamples = kFrames * 588;
  std::vector<int16_t> tone, noise;
  uint32_t r = 1;
  for (int i = 0; i < kSamples; ++i) {
    tone.push_back(int16_t(9000 * std::sin(i * 0.05))), tone.push_back(int16_t(7000 * std::sin(i * 0.031)));
    for (int c = 0; c < 2; ++c) r = r * 1664525u + 1013904223u, noise.push_back(int16_t(r >> 16));
  }
  const auto put = [](std::ofstream& o, const std::vector<int16_t>& v, bool high_first) {
    for (const int16_t x : v) {
      const char b[2] = {char(x), char(uint16_t(x) >> 8)};
      o.put(b[high_first ? 1 : 0]), o.put(b[high_first ? 0 : 1]);
    }
  };
  const std::vector<int16_t> silence(size_t(kSamples) * 2, 0);
  struct Case { const char* name; const std::vector<int16_t>* sound; bool high_first; const char* type; };
  for (const Case& c : {Case{"usual", &tone, false, "BINARY"}, Case{"cdrdao", &tone, true, "BINARY"},
                        Case{"motorola", &tone, true, "MOTOROLA"}, Case{"wrongly_motorola", &tone, false, "motorola"},
                        Case{"noise", &noise, false, "BINARY"}, Case{"noise_motorola", &noise, true, "MOTOROLA"},
                        Case{"silence", &silence, false, "MOTOROLA"}}) {
    const std::string bin = std::string(c.name) + ".bin";
    {
      std::ofstream o(d / bin, std::ios::binary);
      put(o, silence, false), put(o, *c.sound, c.high_first);  // a track before it, as the disc's data
      std::ofstream(d / "disc.cue") << "FILE \"" << bin << "\" " << c.type << "\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"
                                    << "  TRACK 02 AUDIO\n    INDEX 01 00:01:00\n";
    }
    std::string err;
    EXPECT(rekit::write_cue_audio((d / "disc.cue").string(), (d / c.name).string(), nullptr, &err) == 1 && err.empty());
    const fs::path wav = d / c.name / "track02.wav";
    const std::vector<unsigned char> b = read_all(wav);
    EXPECT(b.size() == 44 + c.sound->size() * 2);
    if (b.size() != 44 + c.sound->size() * 2) continue;
    size_t wrong = 0;
    for (size_t i = 0; i < c.sound->size(); ++i) wrong += int16_t(b[44 + i * 2] | b[45 + i * 2] << 8) != (*c.sound)[i];
    if (wrong) std::printf("  %s: %zu samples wrong\n", c.name, wrong);
    EXPECT(wrong == 0);
    EXPECT(!rekit::cue_audio_file_swapped(wav.string()));
    if (c.sound != &tone) continue;
    // The same file as written before: its samples high byte first. With another header it is a player's own.
    const auto old = [&](unsigned char rate) {
      std::ofstream o(d / "old.wav", std::ios::binary);
      std::vector<unsigned char> h(b.begin(), b.begin() + 44);
      h[24] = rate;
      o.write(reinterpret_cast<const char*>(h.data()), 44);
      put(o, tone, true);
    };
    old(b[24]);
    EXPECT(rekit::cue_audio_file_swapped((d / "old.wav").string()));
    old(0);
    EXPECT(!rekit::cue_audio_file_swapped((d / "old.wav").string()));
  }
  EXPECT(!rekit::cue_audio_file_swapped((d / "none.wav").string()));
}
