// The disc image's CD audio as music files (rekit/cue_audio.h).
#include <algorithm>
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

namespace {
std::string mp3(int frames) {  // MPEG 1 layer III, 128 kbit/s, 44100 Hz: 417 bytes a frame
  std::string s;
  for (int i = 0; i < frames; ++i) s += std::string("\xff\xfb\x90\x00", 4) + std::string(413, static_cast<char>(i));
  return s;
}
std::string le(uint32_t v, int n) {
  std::string s;
  for (int i = 0; i < n; ++i) s += static_cast<char>(v >> 8 * i);
  return s;
}
std::string wav(uint32_t rate, const std::string& samples) {  // a chunk before its samples and one after
  const std::string body = "WAVEfmt " + le(16, 4) + le(1, 2) + le(2, 2) + le(rate, 4) + le(rate * 4, 4) + le(4, 2) + le(16, 2) + "LIST" + le(3, 4) + "abc" +
                           std::string(1, '\0') + "data" + le(static_cast<uint32_t>(samples.size()), 4) + samples + "LIST" + le(4, 4) + "tail";
  return "RIFF" + le(static_cast<uint32_t>(body.size()), 4) + body;
}
std::string tone(int frames, int from = 0) {
  std::string s;
  for (int i = from; i < from + frames * 588; ++i)
    for (const double x : {9000 * std::sin(i * 0.05), 7000 * std::sin(i * 0.031)}) s += le(static_cast<uint32_t>(static_cast<int16_t>(x)), 2);
  return s;
}
std::string text(const fs::path& p) {
  const std::vector<unsigned char> b = read_all(p);
  return {b.begin(), b.end()};
}
std::string samples(const fs::path& p) {  // a trackNN.wav's
  const std::string b = text(p);
  return b.size() < 44 ? "none" : b.substr(44);
}
}  // namespace

// docs/cd-audio.md, Other files: a track that isn't raw sound is copied as its own file, when the game plays that kind, or
// left out with why; never written as samples. Raw sound that begins as an MP3 or a tag does stays raw.
TEST(cue_audio_never_writes_another_kind_of_file_as_samples) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / "cue_kinds";
  std::error_code ec;
  fs::remove_all(d, ec);
  fs::create_directories(d, ec);
  const std::string raw = tone(75), tag = std::string("ID3\x04\0\0\0\0\0\x05", 10) + "title";
  const auto begins = [&](std::string b) { return b + raw.substr(b.size()); };
  std::string two = mp3(2);  // two frames in a row by chance
  struct Case { const char* name; const char* file; const char* type; std::string bytes; const char* kind; };  // kind "": the samples of `raw`
  const std::string ogg = "OggS" + std::string(22, '\0') + "\x01\x1e";
  const std::vector<Case> cases = {
      {"raw", "t.bin", "BINARY", raw, ""},
      {"raw_as_an_mp3", "t.bin", "BINARY", begins(std::string("\xff\xfb\x90\x00", 4)), ""},
      {"raw_as_two_frames", "t.bin", "BINARY", begins(two), ""},
      {"raw_as_a_tag", "t.bin", "BINARY", begins(tag), ""},
      {"wav", "t.wav", "WAVE", wav(44100, raw), ""},
      {"wav_said_binary", "t.bin", "BINARY", wav(44100, raw), ""},
      {"wav_48000", "t.wav", "WAVE", wav(48000, raw), "wav"},
      {"mp3", "t.mp3", "MP3", mp3(40), "mp3"},
      {"mp3_tagged", "t.mp3", "MP3", tag + mp3(40), "mp3"},
      {"mp3_said_binary", "t.bin", "BINARY", mp3(40), "mp3"},
      {"mp3_of_whole_cd_frames", "t.bin", "BINARY", mp3(784), "mp3"},
      {"mp3_short", "t.bin", "BINARY", mp3(3), "mp3"},
      {"flac", "t.flac", "WAVE", "fLaC" + std::string(5000, '\x11'), "flac"},
      {"flac_said_binary", "t.bin", "BINARY", "fLaC" + std::string(2348, '\x11'), "flac"},
      {"ogg", "t.ogg", "BINARY", ogg + "\x01vorbis" + std::string(5000, '\x22'), "ogg"},
      {"opus", "t.ogg", "BINARY", ogg + "OpusHead" + std::string(5000, '\x22'), "opus"},
      {"aiff", "t.aiff", "AIFF", "FORM" + std::string(4, '\0') + "AIFF" + std::string(5000, '\x33'), "aiff"},
      {"by_its_name", "t.ape", "WAVE", std::string(5000, '\x44'), "ape"},
  };
  const std::vector<std::string> plays = {"mp3", "flac", "ogg", "wav"};
  for (const Case& c : cases) {
    if (std::string(c.name).rfind("raw", 0) == 0) EXPECT(c.bytes.size() == raw.size());
    const std::string kind = c.kind;
    { std::ofstream(d / c.file, std::ios::binary) << c.bytes; }
    { std::ofstream(d / "disc.cue") << "FILE \"" << c.file << "\" " << c.type << "\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n"; }
    for (const bool can : {true, false}) {
      const fs::path to = d / (std::string(c.name) + (can ? "_can" : "_cannot"));
      std::string err, left = "?";
      const int32_t n = rekit::write_cue_audio((d / "disc.cue").string(), to.string(), nullptr, &err, nullptr,
                                               can ? plays : std::vector<std::string>{}, &left);
      const bool copied = !kind.empty() && can && std::find(plays.begin(), plays.end(), kind) != plays.end();
      const bool ok = kind.empty() ? n == 1 && left.empty() && samples(to / "track02.wav") == (c.type == std::string("WAVE") || c.bytes[0] == 'R' ? raw : c.bytes)
                      : copied     ? n == 1 && left.empty() && text(to / ("track02." + kind)) == c.bytes
                                   : n == 0 && fs::is_empty(to) && left.find("Music track 2 is a") == 0 && left.find("left out") != std::string::npos;
      if (!ok) std::printf("  %s%s: %d written, left \"%s\"\n", c.name, can ? "" : " (not played)", n, left.c_str());
      EXPECT(ok && err.empty());
    }
    fs::remove(d / c.file, ec);
  }
}

// Several tracks in one file: a WAV's are cut as a raw file's; another kind's are left out. A caller that doesn't ask what
// was left out gets it as its error.
TEST(cue_audio_says_which_tracks_were_left_out_and_why) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / "cue_left";
  std::error_code ec;
  fs::remove_all(d, ec);
  fs::create_directories(d, ec);
  { std::ofstream(d / "all.wav", std::ios::binary) << wav(44100, tone(150)); }
  { std::ofstream(d / "all.mp3", std::ios::binary) << mp3(40); }
  { std::ofstream(d / "one.mp3", std::ios::binary) << mp3(40); }
  const std::string track = " AUDIO\n    INDEX 01 00:0", file = "FILE \"";
  {
    std::ofstream(d / "disc.cue") << file << "all.wav\" WAVE\n  TRACK 02" << track << "0:00\n  TRACK 03" << track << "1:00\n"
                                  << file << "all.mp3\" MP3\n  TRACK 04" << track << "0:00\n  TRACK 05" << track << "1:00\n  TRACK 06" << track << "2:00\n"
                                  << file << "one.mp3\" MP3\n  TRACK 07" << track << "0:00\n";
  }
  const std::string cue = (d / "disc.cue").string();
  std::string err, left;
  EXPECT(rekit::write_cue_audio(cue, (d / "a").string(), nullptr, &err, nullptr, {"mp3"}, &left) == 3 && err.empty());
  EXPECT(samples(d / "a" / "track02.wav") == tone(75) && samples(d / "a" / "track03.wav") == tone(75, 75 * 588));
  EXPECT(text(d / "a" / "track07.mp3") == mp3(40));
  EXPECT(left == "Music tracks 4 to 6 are in one file with other tracks (all.mp3), which the setup can't take apart. They were left out.");
  EXPECT(rekit::write_cue_audio(cue, (d / "b").string(), nullptr, &err) == 2);
  EXPECT(err == left + " Music track 7 is an MP3 file, which the setup can't use. It was left out.");
  EXPECT(rekit::cue_left_words({{"a", 9, "flac", true}, {"b", 2, "flac", true}, {"c", 3, "flac", true}, {"d", 4, "flac", true}, {"e", 11, "flac", true}}, {"mp3"}) ==
         "Music tracks 2 to 4, 9 and 11 are FLAC files, which this game can't play. They were left out.");
}
