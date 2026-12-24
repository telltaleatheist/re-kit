// The source walk (rekit/sources.h) and the disc reader (rekit/disc.h) with a
// made-up recipe: "demo" (rank 5, an install's game/data.pak, a disc's
// setup.hdr) and "other" (rank 1, other.dat), over folders, images, cue
// sheets and archives this test writes.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "rekit/cue_audio.h"
#include "rekit/cue_stream.h"
#include "rekit/disc.h"
#include "rekit/sources.h"

namespace fs = std::filesystem;

namespace {

rekit::Identity judge_prefix(const std::vector<uint8_t>& b, const std::string& magic, const char* game, int rank) {
  rekit::Identity id;
  if (b.size() >= magic.size() && std::string(b.begin(), b.begin() + magic.size()) == magic) {
    id.game = game, id.rank = rank;
    id.version = b.size() > magic.size() ? std::string(1, static_cast<char>(b[magic.size()])) : "";
  } else {
    id.why = "not the demo's";
  }
  return id;
}

rekit::SourceRules rules() {
  rekit::SourceRules r;
  r.clues.push_back({rekit::Clue::kInstall, "game/data.pak", 1u << 20,
                     [](const std::vector<uint8_t>& b) { return judge_prefix(b, "DEMO", "demo", 5); }});
  r.clues.push_back({rekit::Clue::kDisc, "setup.hdr", 1u << 20,
                     [](const std::vector<uint8_t>& b) { return judge_prefix(b, "DHDR", "demo", 5); }});
  r.clues.push_back({rekit::Clue::kInstall, "other.dat", 1u << 20,
                     [](const std::vector<uint8_t>& b) { return judge_prefix(b, "OTHR", "other", 1); }});
  r.programs = {"demo.exe"};
  return r;
}

std::string dir(const std::string& name) {
  const std::string d = std::string(REKIT_TEST_TMP) + "/" + name;
  fs::create_directories(d);
  return d;
}
void put(const std::string& p, const std::string& bytes) {
  fs::create_directories(fs::path(p).parent_path());
  std::ofstream(p, std::ios::binary) << bytes;
}

}  // namespace

TEST(sources_find_an_installed_folder_by_its_clue_in_any_case) {
  const std::string d = dir("install");
  put(d + "/Game/DATA.PAK", "DEMO2 rest");
  put(d + "/demo.exe", "MZ");
  for (const std::string& pick : {d, d + "/demo.exe"}) {
    const rekit::Found f = rekit::find_source(pick, rules());
    EXPECT(f.kind == rekit::Found::kInstall && f.game == "demo" && f.version == "2" && f.on_disk);
    EXPECT(f.path == d);
  }
  put(d + "/Game/DATA.PAK", "JUNK");
  const rekit::Found g = rekit::find_source(d, rules());
  EXPECT(g.kind == rekit::Found::kNothing && g.detail.find("not the demo's") != std::string::npos);
  const std::string found = rekit::any_case_path(d, "GAME/data.pak");
  EXPECT(!found.empty() && fs::equivalent(found, fs::path(d) / "Game" / "DATA.PAK"));
  EXPECT(rekit::any_case_path(d, "game/none.pak").empty());
}

TEST(sources_find_a_disc_folder) {
  const std::string d = dir("discdir");
  put(d + "/SETUP.HDR", "DHDR1");
  put(d + "/VIDEO/INTRO.AVI", "avi");
  const rekit::Found f = rekit::find_source(d, rules());
  EXPECT(f.kind == rekit::Found::kDisc && f.game == "demo" && f.version == "1" && f.on_disk);
  rekit::Disc disc;
  std::string err;
  EXPECT(disc.open(d, &err) && disc.kind() == "folder" && disc.files().size() == 2);
  const rekit::Disc::File* v = disc.find("video/intro.avi");
  uint8_t b[3];
  EXPECT(v && v->size == 3 && disc.read(*v, 0, 3, b) && std::string(b, b + 3) == "avi");
}

#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"

TEST(sources_find_disc_images_on_disk_and_a_cue_s_music) {
  const std::string d = dir("images");
  const std::string iso = write_archive("iso9660", {{"SETUP.HDR", "DHDR3"}, {"DATA/BIG.CAB", std::string(5000, 'c')}});
  put(d + "/demo.iso", iso);
  const rekit::Found a = rekit::find_source(d + "/demo.iso", rules());
  EXPECT(a.kind == rekit::Found::kDisc && a.game == "demo" && a.version == "3" && a.audio.empty());
  rekit::Disc disc;
  std::string err;
  EXPECT(disc.open(d + "/demo.iso", &err) && disc.kind() == "ISO image" && disc.find("data/big.cab"));
  // Raw MODE1/2352 data track plus two audio tracks, as Redump's sets.
  put(d + "/demo (Track 1).bin", raw_track(iso));
  put(d + "/demo (Track 2).bin", std::string(2352 * 100, '\0'));
  put(d + "/demo.cue",
      "FILE \"demo (Track 1).bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"
      "FILE \"demo (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:00:02\n"
      "  TRACK 03 AUDIO\n    INDEX 01 00:01:00\n");
  const rekit::Found b = rekit::find_source(d + "/demo.cue", rules());
  EXPECT(b.kind == rekit::Found::kDisc && b.game == "demo" && b.audio.size() == 2);
  EXPECT(b.audio_track == std::vector<int>({2, 3}) && b.audio_start == std::vector<int64_t>({2 * 2352, 75 * 2352}));
  rekit::Disc raw;
  EXPECT(raw.open(d + "/demo.cue", &err) && raw.kind().find("raw image") == 0 && raw.find("setup.hdr"));
}

TEST(sources_walk_archives_in_archives_and_images_inside_them) {
  const std::string iso = write_archive("iso9660", {{"SETUP.HDR", "DHDR4"}, {"X.CAB", "x"}});
  // An install two archives deep: the 7z holds a zip holding the game's folder
  // (a 7z streams only as the outer file: it needs to seek).
  const std::string inner = write_archive("zip", {{"Demo Game/game/data.pak", "DEMO5"}, {"Demo Game/demo.exe", "MZ"}});
  const std::string zip = temp_file("deep.7z", write_archive("7zip", {{"readme.txt", "hi"}, {"pack/inner.zip", inner}}));
  const rekit::Found a = rekit::find_source(zip, rules());
  EXPECT(a.kind == rekit::Found::kInstall && a.game == "demo" && a.version == "5" && !a.on_disk);
  EXPECT(a.root == "Demo Game/" && a.steps.size() == 1 && a.steps[0].entry == "pack/inner.zip");
  // A raw image inside a 7z with its cue (after the .bin) naming an audio track.
  const std::string cue = "FILE \"d.bin\" BINARY\n TRACK 01 MODE1/2352\n  INDEX 01 00:00:00\n"
                          "FILE \"t2.bin\" BINARY\n TRACK 02 AUDIO\n  INDEX 01 00:00:00\n";
  const std::string img = temp_file("img.7z", write_archive("7zip", {{"cd/d.bin", raw_track(iso)},
                                                                     {"cd/t2.bin", std::string(2352 * 10, '\0')},
                                                                     {"cd/z.cue", cue}}));
  const rekit::Found b = rekit::find_source(img, rules());
  EXPECT(b.kind == rekit::Found::kDisc && b.game == "demo" && b.version == "4" && b.raw && b.raw_offset == 16);
  EXPECT(b.steps.size() == 1 && b.steps[0].kind == rekit::Step::kRawImage && b.data_track == "cd/d.bin");
  EXPECT(b.audio == std::vector<std::string>({"cd/t2.bin"}) && b.audio_track == std::vector<int>({2}));
}

// A cue's tracks that aren't raw sound, in an archive (by their names) and on disk (by their bytes): never listed as raw.
// A WAV's begin after its header.
TEST(sources_tell_a_cue_s_raw_tracks_from_other_files) {
  const std::string iso = write_archive("iso9660", {{"SETUP.HDR", "DHDR4"}, {"X.CAB", "x"}}), le16("\x10\0\0\0", 4);
  const std::string wav = "RIFF" + le16 + "WAVEfmt " + le16 + std::string("\x01\0\x02\0\x44\xac\0\0\x10\xb1\x02\0\x04\0\x10\0data\x30\x09\0\0", 24) + std::string(2352, '\0');
  const std::string cue = "FILE \"d.bin\" BINARY\n TRACK 01 MODE1/2352\n  INDEX 01 00:00:00\n"
                          "FILE \"t2.wav\" WAVE\n TRACK 02 AUDIO\n  INDEX 01 00:00:00\n"
                          "FILE \"t3.flac\" WAVE\n TRACK 03 AUDIO\n  INDEX 01 00:00:00\n"
                          "FILE \"t4.mp3\" MP3\n TRACK 04 AUDIO\n  INDEX 01 00:00:00\n TRACK 05 AUDIO\n  INDEX 01 00:00:10\n"
                          "FILE \"t6.bin\" BINARY\n TRACK 06 AUDIO\n  INDEX 01 00:00:01\n";
  const Files files = {{"d.bin", raw_track(iso)}, {"t2.wav", wav}, {"t3.flac", "fLaC1234"},
                                                                  {"t4.mp3", std::string("ID3\x04\0\0\0\0\0\0abc", 13)}, {"t6.bin", std::string(2352 * 10, '\0')}, {"z.cue", cue}};
  const std::string d = dir("cue_kinds");
  for (const auto& [name, bytes] : files) put(d + "/" + name, bytes);
  for (const rekit::Found& f : {rekit::find_source(temp_file("kinds.7z", write_archive("7zip", files)), rules()), rekit::find_source(d + "/z.cue", rules())}) {
    std::printf("  %s: %zu raw, %zu others\n", f.on_disk ? "disk" : "archive", f.audio.size(), f.audio_other.size());
    EXPECT(f.kind == rekit::Found::kDisc && f.audio == std::vector<std::string>({"t2.wav", "t6.bin"}));
    EXPECT(f.audio_track == std::vector<int>({2, 6}) && f.audio_start == std::vector<int64_t>({44, 2352}));
    EXPECT(f.audio_other.size() == 3);
    if (f.audio_other.size() != 3) continue;
    EXPECT(f.audio_other[0].file == "t3.flac" && f.audio_other[0].track == 3 && f.audio_other[0].kind == "flac" && f.audio_other[0].alone);
    EXPECT(f.audio_other[1].kind == "mp3" && !f.audio_other[1].alone && f.audio_other[2].track == 5 && !f.audio_other[2].alone);
    EXPECT(rekit::cue_copied(f.audio_other[0], {"flac", "mp3"}) && !rekit::cue_copied(f.audio_other[1], {"flac", "mp3"}));
  }
}

// A sine of `frames` CD frames, both channels, the high byte first when `high`.
std::string cd_tone(int frames, int step, bool high) {
  std::string s;
  for (int i = 0; i < frames * 588; ++i) {
    const int v = static_cast<int>(9000 * std::sin(i * step * 0.001));
    for (int c = 0; c < 2; ++c) s += static_cast<char>(high ? v >> 8 : v), s += static_cast<char>(high ? v : v >> 8);
  }
  return s;
}

std::map<std::string, std::string> files_in(const std::string& d) {
  std::map<std::string, std::string> all;
  for (const auto& e : fs::directory_iterator(d)) {
    std::ifstream in(e.path(), std::ios::binary);
    all[e.path().filename().string()] = {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  }
  return all;
}

struct Streamed {
  std::string game, left, error;  // SETUP.HDR, as read from the image on the way
  int tracks = 0;
  bool ok = true, cannot_write = false;
};
// The archive read once: the game's data and the music.
Streamed stream_music(const std::string& zip, const rekit::Found& f, const std::string& to, const std::vector<std::string>& plays, int stop_after = -1) {
  Streamed out;
  rekit::CueStream music(f, to, plays);
  rekit::ArchiveReader r;
  EXPECT(r.open_file(zip));
  rekit::ArchiveReader::Entry e;
  int ticks = 0;
  while (out.ok && r.next(&e)) {
    const bool image = !f.steps.empty() && e.path == f.steps[0].entry, sound = music.bytes(e.path, e.size) > 0;
    if (!image && !sound) continue;
    rekit::ArchiveReader::ReadFn read = r.entry_stream();
    if (sound) read = music.watch(e.path, read);
    if (image) {
      rekit::ArchiveReader iso;
      EXPECT(iso.open_iso_stream(rekit::cooked_sectors(read, f.raw_offset)));
      rekit::ArchiveReader::Entry in;
      while (iso.next(&in)) {
        char b[64];
        const int64_t n = in.path == "SETUP.HDR" ? iso.read(reinterpret_cast<uint8_t*>(b), sizeof b) : 0;
        if (n > 0) out.game.assign(b, static_cast<size_t>(n));
      }
    }
    if (sound) out.ok = music.finish([&] { return ++ticks != stop_after; });
  }
  out.tracks = music.written(), out.left = music.left(), out.error = music.error(), out.cannot_write = music.cannot_write();
  return out;
}

// docs/cd-audio.md, Inside an archive: the same image zipped and unpacked gives the same files, byte for byte.
TEST(sources_write_a_zipped_image_s_music_as_an_unpacked_one_s) {
  const std::string data = raw_track(write_archive("iso9660", {{"SETUP.HDR", "DHDR4"}, {"DATA/BIG.CAB", std::string(90000, 'c')}}));
  const int d0 = static_cast<int>(data.size() / 2352);
  const auto at = [](int f) { char b[24]; std::snprintf(b, sizeof b, "%02d:%02d:%02d\n", f / 4500, f / 75 % 60, f % 75); return std::string(b); };
  const std::string gap(2352 * 150, '\0'), t2 = cd_tone(300, 20, false), t3 = cd_tone(500, 35, true), t4 = cd_tone(200, 50, false) + "tail";
  const std::string all = gap + t2 + gap + t3 + t4;  // track 4 has no pregap of its own
  const auto tracks = [&](int f) {
    return " TRACK 02 AUDIO\n  INDEX 00 " + at(f) + "  INDEX 01 " + at(f + 150) + " TRACK 03 AUDIO\n  INDEX 00 " + at(f + 450) + "  INDEX 01 " + at(f + 600) +
           " TRACK 04 AUDIO\n  INDEX 01 " + at(f + 1100);
  };
  const std::string first = "FILE \"d.bin\" BINARY\n TRACK 01 MODE1/2352\n  INDEX 01 00:00:00\n";
  const auto alone = [](int n, const char* file, const char* type) {
    return "FILE \"" + std::string(file) + "\" " + type + "\n TRACK " + (n < 10 ? "0" : "") + std::to_string(n) + " AUDIO\n  INDEX 01 00:00:00\n";
  };
  const auto le = [](size_t v) { std::string s; for (int i = 0; i < 4; ++i) s += static_cast<char>(v >> 8 * i); return s; };
  const auto wav = [&](int rate, const std::string& sound) {
    return "RIFF" + le(48 + sound.size()) + "WAVEfmt " + le(16) + le(1 | 2 << 16) + le(static_cast<size_t>(rate)) + le(static_cast<size_t>(rate) * 4) + le(4 | 16 << 16) +
           "data" + le(sound.size()) + sound + "LIST" + le(4) + "note";
  };
  struct Form { const char* name; Files files; int raw, left; };
  const std::vector<Form> forms = {
      {"one_file", {{"z.cue", first + tracks(d0)}, {"d.bin", data + all}}, 3, 0},
      {"two_files", {{"d.bin", data}, {"m.bin", all}, {"z.cue", first + "FILE \"m.bin\" BINARY\n" + tracks(0)}}, 3, 0},
      {"each_its_own", {{"t3.bin", t3}, {"t2.bin", gap + t2}, {"x.bin", data},  // the music before the data
                        {"z.cue", "FILE \"x.bin\"" + first.substr(12) + "FILE \"t2.bin\" BINARY\n TRACK 02 AUDIO\n  INDEX 00 00:00:00\n  INDEX 01 00:02:00\n" + alone(3, "t3.bin", "BINARY")}}, 2, 0},
      {"kinds", {{"z.cue", first + alone(2, "t2.wav", "WAVE") + alone(3, "t3.wav", "WAVE") + alone(4, "t4.flac", "WAVE") + alone(5, "t5.mp3", "MP3") +
                               " TRACK 06 AUDIO\n  INDEX 01 00:00:10\n" + alone(7, "t7.ape", "WAVE") + alone(8, "t8.bin", "MOTOROLA") + alone(9, "t9.bin", "BINARY")},
                 {"t2.wav", wav(44100, t2)}, {"t3.wav", wav(48000, t2)}, {"t4.flac", "fLaC" + t2}, {"t5.mp3", std::string("ID3\x04\0\0\0\0\0\0abc", 13)},
                 {"t7.ape", "MAC " + t2}, {"t8.bin", std::string(2352 * 9, '\x01')}, {"t9.bin", t3}, {"d.bin", data}}, 5, 3},
  };
  const std::vector<std::string> plays = {"ogg", "flac", "wav"};
  std::error_code ec;
  for (const Form& form : forms) {
    const std::string d = dir(std::string("zipped_") + form.name), a = d + "/unpacked", b = d + "/streamed";
    fs::remove_all(a, ec), fs::remove_all(b, ec);
    for (const auto& [name, bytes] : form.files) put(d + "/" + name, bytes);
    std::string err, left;
    const int n = rekit::write_cue_audio(d + "/z.cue", a, nullptr, &err, nullptr, plays, &left);
    EXPECT(n == form.raw && err.empty() && left.empty() == (form.left == 0));
    const std::string zip = temp_file((std::string(form.name) + ".zip").c_str(), write_archive("zip", form.files));
    const rekit::Found f = rekit::find_source(zip, rules());
    const Streamed s = stream_music(zip, f, b, plays);
    const auto want = files_in(a), got = files_in(b);
    std::printf("  %s: %zu raw and %zu others listed, %d written, \"%s\"\n", form.name, f.audio.size(), f.audio_other.size(), s.tracks, s.left.c_str());
    EXPECT(s.ok && s.tracks == n && s.game == "DHDR4" && s.left == left);
    EXPECT(static_cast<int>(want.size()) == n && got == want);
    const rekit::Found disk = rekit::find_source(d + "/z.cue", rules());
    EXPECT(disk.audio == f.audio && disk.audio_track == f.audio_track && disk.audio_start == f.audio_start && disk.audio_order == f.audio_order);
  }
  EXPECT(files_in(dir("zipped_one_file") + "/streamed")["track03.wav"].substr(44) == cd_tone(500, 35, false));

  // Stopped, cut short, nowhere to write, and a track's file missing.
  const std::string zip = temp_file("one_file.zip", write_archive("zip", forms[0].files)), to = dir("zipped_not");
  const rekit::Found f = rekit::find_source(zip, rules());
  const Streamed stopped = stream_music(zip, f, to + "/stopped", plays, 1);
  EXPECT(!stopped.ok && stopped.error.empty() && stopped.tracks < 3);
  const std::string whole = write_archive("gnutar", forms[0].files);
  const std::string tar = temp_file("whole.tar", whole), cut = temp_file("cut.tar", whole.substr(0, whole.size() - 2352 * 400));
  const Streamed half = stream_music(cut, rekit::find_source(tar, rules()), to + "/half", plays);
  std::printf("  cut short: \"%s\", %d tracks\n", half.error.c_str(), half.tracks);
  EXPECT(!half.ok && !half.error.empty() && !half.cannot_write);
  put(to + "/file", "x");
  const Streamed nowhere = stream_music(zip, f, to + "/file", plays);
  EXPECT(!nowhere.ok && nowhere.cannot_write && nowhere.error.find("cannot write") == 0 && nowhere.tracks == 0);
  const std::string less = temp_file("less.zip", write_archive("zip", {{"t3.bin", t3}, {"x.bin", data}, {"z.cue", forms[2].files.at("z.cue")}}));
  const Streamed gone = stream_music(less, rekit::find_source(less, rules()), to + "/less", plays);
  EXPECT(gone.ok && gone.tracks == 1 && gone.left == "Music track 2 was not found in the file, so it was left out.");
}

TEST(sources_rank_the_recipe_s_best_and_an_install_over_a_disc) {
  const std::string z = temp_file("both.zip", write_archive("zip", {{"o/other.dat", "OTHR"},
                                                                    {"disc/SETUP.HDR", "DHDR1"},
                                                                    {"inst/game/data.pak", "DEMO1"},
                                                                    {"z/other.dat", "OTHR"}}));
  const rekit::Found f = rekit::find_source(z, rules());
  EXPECT(f.kind == rekit::Found::kInstall && f.game == "demo" && f.root == "inst/");
  const std::string o = temp_file("other.zip", write_archive("zip", {{"o/other.dat", "OTHR"}}));
  EXPECT(rekit::find_source(o, rules()).game == "other");
}

TEST(sources_stop_when_asked_and_say_what_was_read) {
  const std::string z = temp_file("stop.zip", write_archive("zip", {{"a.txt", "a"}, {"game/data.pak", "DEMO1"}}));
  int calls = 0;
  const rekit::Found f = rekit::find_source(z, rules(), [&](double, const std::string&) { return ++calls < 2; });
  EXPECT(f.cancelled && f.kind == rekit::Found::kNothing);
  const std::string j = temp_file("junk.zip", write_archive("zip", {{"game/data.pak", "NOPE"}}));
  const rekit::Found g = rekit::find_source(j, rules());
  EXPECT(g.kind == rekit::Found::kNothing && g.detail.find("game/data.pak: not the demo's") != std::string::npos);
  // A clue is a whole path at a folder: "mygame/data.pak" is not "game/data.pak".
  EXPECT(rekit::find_source(temp_file("near.zip", write_archive("zip", {{"mygame/data.pak", "DEMO1"}})), rules()).kind ==
         rekit::Found::kNothing);
  const rekit::Found n = rekit::find_source(temp_file("plain.txt", "hello"), rules());
  EXPECT(n.kind == rekit::Found::kNothing && n.detail.find("not an archive") != std::string::npos);
}
#endif
