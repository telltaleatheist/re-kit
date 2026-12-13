// A Nero image (rekit/nrg.h) the test writes: both footer versions, a cut-short
// file, the disc reader and the source walk over it. Nothing committed.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "rekit/disc.h"
#include "rekit/nrg.h"
#include "rekit/sources.h"

namespace fs = std::filesystem;

namespace {

struct Trk {
  uint16_t sector;
  uint8_t mode;
  std::string bytes;  // what the track holds, written at the file's next place
  uint64_t lead = 0;  // zero bytes before it
};

void be(std::string& s, uint64_t v, int n) {
  for (int i = n - 1; i >= 0; --i) s += static_cast<char>(v >> (8 * i) & 0xff);
}

// A Nero image: the tracks, the DAO chunk (DAOX and "NER5", or DAOI and "NERO"), END!, the footer.
std::string make_nrg(const std::vector<Trk>& tracks, bool v2) {
  std::string out, entries;
  for (const Trk& t : tracks) {
    out.append(t.lead, '\0');
    const uint64_t start = out.size();
    out += t.bytes;
    std::string e(12, '\0');
    be(e, t.sector, 2), e += static_cast<char>(t.mode), e += '\0', e.append(2, '\0');
    be(e, start, v2 ? 8 : 4), be(e, start, v2 ? 8 : 4), be(e, out.size(), v2 ? 8 : 4);
    entries += e;
  }
  const uint64_t chunks = out.size();
  std::string d(20, '\0');
  d += '\1', d += static_cast<char>(tracks.size()), d += entries;
  out += v2 ? "DAOX" : "DAOI";
  be(out, d.size(), 4), out += d;
  out += "END!";
  be(out, 0, 4);
  out += v2 ? "NER5" : "NERO";
  be(out, chunks, v2 ? 8 : 4);
  return out;
}

rekit::NrgReadAt over(const std::string& s) {
  return [&s](uint64_t off, uint8_t* out, size_t n) {
    if (off + n > s.size()) return false;
    std::copy(s.begin() + static_cast<long>(off), s.begin() + static_cast<long>(off + n), out);
    return true;
  };
}

std::string sectors(size_t n, char c) { return std::string(n * 2048, c); }

}  // namespace

TEST(nrg_reads_the_tracks_of_both_footer_versions) {
  for (const bool v2 : {true, false}) {
    // A data track after a 150-sector lead-in, then an audio track.
    const std::string nrg = make_nrg({{2048, 0, sectors(20, 'd'), 150 * 2048}, {2352, 7, std::string(2352 * 5, 'a')}}, v2);
    std::vector<rekit::NrgTrack> t;
    std::string err;
    EXPECT(rekit::read_nrg(over(nrg), nrg.size(), &t, &err));
    EXPECT(t.size() == 2);
    if (t.size() != 2) continue;
    EXPECT(t[0].sector == 2048 && t[0].mode == 0 && t[0].start == 307200 && t[0].end == 307200 + 20 * 2048 && !t[0].audio && t[0].user == 0);
    EXPECT(t[1].sector == 2352 && t[1].audio && t[1].start == t[0].end && t[1].end == t[1].start + 2352 * 5);
    const rekit::NrgTrack* d = rekit::nrg_data_track(t);
    EXPECT(d && d->start == 307200);
  }
  // Raw data tracks: MODE1/2352 reads user bytes at 16, MODE2/2352 at 24, MODE2/2336 at 8.
  const std::string raw = make_nrg({{2352, 5, std::string(2352, 'x')}, {2352, 6, std::string(2352, 'y')}, {2336, 2, std::string(2336, 'z')}}, true);
  std::vector<rekit::NrgTrack> t;
  std::string err;
  EXPECT(rekit::read_nrg(over(raw), raw.size(), &t, &err) && t.size() == 3);
  if (t.size() == 3) EXPECT(t[0].user == 16 && t[1].user == 24 && t[2].user == 8);
}

TEST(nrg_refuses_a_cut_short_or_damaged_file) {
  const std::string good = make_nrg({{2048, 0, sectors(4, 'd')}}, true);
  std::vector<rekit::NrgTrack> t;
  std::string err;
  EXPECT(rekit::read_nrg(over(good), good.size(), &t, &err));
  // The tail cut off: no footer.
  const std::string cut = good.substr(0, good.size() - 20);
  EXPECT(!rekit::read_nrg(over(cut), cut.size(), &t, &err) && err.find("not a Nero image") != std::string::npos);
  EXPECT(!rekit::read_nrg(over(""), 0, &t, &err));
  // A footer that points past the end of the file, and a track that runs past it.
  std::string far = good;
  far[far.size() - 1] = '\x7f', far[far.size() - 2] = '\x7f';
  EXPECT(!rekit::read_nrg(over(far), far.size(), &t, &err) && err.find("damaged") != std::string::npos);
  std::string longer = good;
  const size_t end_at = longer.find("DAOX") + 8 + 22 + 34;  // the track's `end`, the entry's last 8 bytes
  longer[end_at + 6] = '\x7f';
  EXPECT(!rekit::read_nrg(over(longer), longer.size(), &t, &err) && err.find("cut short") != std::string::npos);
  // A chunk whose length runs past the file.
  std::string chunk = good;
  chunk[chunk.find("DAOX") + 4] = '\x7f';
  EXPECT(!rekit::read_nrg(over(chunk), chunk.size(), &t, &err) && err.find("a chunk runs past the end") != std::string::npos);
  // Nothing but audio: no data track.
  const std::string audio = make_nrg({{2352, 7, std::string(2352 * 3, 'a')}}, false);
  EXPECT(rekit::read_nrg(over(audio), audio.size(), &t, &err) && rekit::nrg_data_track(t) == nullptr);
}

TEST(nrg_sniffs_where_the_data_track_starts_in_a_stream) {
  std::string at0 = std::string(20 * 2048, '\0'), at150 = std::string(150 * 2048 + 20 * 2048, '\0');
  for (std::string* s : {&at0, &at150}) {
    const size_t base = s == &at150 ? 150 * 2048 : 0;
    (*s)[base + 16 * 2048] = 1;
    s->replace(base + 16 * 2048 + 1, 5, "CD001");
  }
  EXPECT(rekit::nrg_sniff_start(reinterpret_cast<const uint8_t*>(at0.data()), at0.size()) == 0);
  EXPECT(rekit::nrg_sniff_start(reinterpret_cast<const uint8_t*>(at150.data()), at150.size()) == 307200);
  const std::string none(40 * 2048, '\0');
  EXPECT(rekit::nrg_sniff_start(reinterpret_cast<const uint8_t*>(none.data()), none.size()) == -1);
  EXPECT(rekit::nrg_sniff_start(reinterpret_cast<const uint8_t*>(none.data()), 10) == -1);
}

namespace {

std::string dir(const std::string& name) {
  const std::string d = std::string(REKIT_TEST_TMP) + "/" + name;
  fs::create_directories(d);
  return d;
}
void put(const std::string& p, const std::string& bytes) { std::ofstream(p, std::ios::binary) << bytes; }

rekit::SourceRules rules() {
  rekit::SourceRules r;
  r.clues.push_back({rekit::Clue::kDisc, "setup.hdr", 1u << 20, [](const std::vector<uint8_t>& b) {
                       rekit::Identity id;
                       if (b.size() >= 4 && std::string(b.begin(), b.begin() + 4) == "DHDR") id.game = "demo", id.rank = 5;
                       else id.why = "not the demo's";
                       return id;
                     }});
  return r;
}

void both(std::string& s, uint32_t v) {  // an ISO 9660 both-endian 32-bit
  for (int i = 0; i < 4; ++i) s += static_cast<char>(v >> (8 * i) & 0xff);
  for (int i = 3; i >= 0; --i) s += static_cast<char>(v >> (8 * i) & 0xff);
}

// A directory record (ECMA-119 9.1) for `name` at `extent`.
std::string record(const std::string& name, uint32_t extent, uint32_t size, bool directory) {
  std::string r;
  const size_t len = 33 + name.size() + (name.size() % 2 == 0 ? 1 : 0);
  r += static_cast<char>(len), r += '\0';
  both(r, extent), both(r, size);
  r.append(7, '\0');
  r += static_cast<char>(directory ? 2 : 0);
  r.append(2, '\0');
  r += std::string("\1\0\0\1", 4);
  r += static_cast<char>(name.size());
  r += name;
  r.resize(len, '\0');
  return r;
}

// A small ISO 9660 image: SETUP.HDR and BIG.CAB in the root, no libarchive.
std::string tiny_iso(const std::string& setup, const std::string& big) {
  std::string iso(16 * 2048, '\0');
  std::string pvd(2048, '\0');
  pvd[0] = 1, pvd.replace(1, 5, "CD001"), pvd[6] = 1;
  pvd.replace(156, 34, record(std::string(1, '\0'), 18, 2048, true));
  std::string end(2048, '\0');
  end[0] = '\xff', end.replace(1, 5, "CD001"), end[6] = 1;
  std::string root = record(std::string(1, '\0'), 18, 2048, true) + record("\1", 18, 2048, true) +
                     record("SETUP.HDR;1", 19, static_cast<uint32_t>(setup.size()), false) +
                     record("BIG.CAB;1", 20, static_cast<uint32_t>(big.size()), false);
  root.resize(2048, '\0');
  std::string a = setup, b = big;
  a.resize((a.size() + 2047) / 2048 * 2048, '\0');
  b.resize((b.size() + 2047) / 2048 * 2048, '\0');
  return iso + pvd + end + root + a + b;
}

// An ISO's sectors as a raw MODE1/2352 track.
std::string raw_of(const std::string& iso) {
  std::string out;
  for (size_t i = 0; i < iso.size(); i += 2048) {
    out += std::string("\0\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\0", 12);
    out += std::string("\0\0\0\1", 4);
    out += iso.substr(i, 2048);
    out.append(288, '\0');
  }
  return out;
}

}  // namespace

TEST(nrg_opens_as_the_disc_it_holds) {
  const std::string d = dir("nrg_disc");
  const std::string iso = tiny_iso("DHDR3", std::string(5000, 'c'));
  struct Case {
    const char* name;
    std::vector<Trk> tracks;
    bool v2;
    const char* kind;
  };
  const Case cases[] = {
      {"v2_lead_in.nrg", {{2048, 0, iso, 150 * 2048}}, true, "Nero image"},
      {"v1_no_lead_in.nrg", {{2048, 0, iso}}, false, "Nero image"},
      {"v2_audio_first.nrg", {{2352, 7, std::string(2352 * 4, 'a')}, {2048, 0, iso}}, true, "Nero image"},
      {"v2_raw.nrg", {{2352, 5, raw_of(iso)}}, true, "Nero image"},
  };
  for (const Case& c : cases) {
    put(d + "/" + c.name, make_nrg(c.tracks, c.v2));
    rekit::Disc disc;
    std::string err;
    EXPECT(disc.open(d + "/" + c.name, &err));
    EXPECT(disc.kind() == c.kind);
    const rekit::Disc::File* f = disc.find("big.cab");
    EXPECT(f && f->size == 5000);
    std::vector<uint8_t> b(5000);
    EXPECT(f && disc.read(*f, 0, b.size(), b.data()) && std::string(b.begin(), b.end()) == std::string(5000, 'c'));
    if (std::string(c.name) == "v2_audio_first.nrg") EXPECT(disc.find("setup.hdr"));
    const rekit::Found found = rekit::find_source(d + "/" + c.name, rules());
    EXPECT(found.kind == rekit::Found::kDisc && found.game == "demo" && found.on_disk);
  }
  // Cut short: the end of the image gone; and an .nrg that is not Nero's.
  const std::string whole = make_nrg({{2048, 0, iso}}, true);
  put(d + "/cut.nrg", whole.substr(0, whole.size() / 2));
  rekit::Disc cut;
  std::string err;
  EXPECT(!cut.open(d + "/cut.nrg", &err) && err.find("not a Nero image") != std::string::npos);
  put(d + "/plain.nrg", iso);
  rekit::Disc plain;
  EXPECT(!plain.open(d + "/plain.nrg", &err));
}

#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"

TEST(nrg_inside_a_zip_is_found_and_says_where_its_data_starts) {
  const std::string d = dir("nrg_zip");
  const std::string iso = tiny_iso("DHDR4", "x");
  const std::string nrg = make_nrg({{2048, 0, iso, 150 * 2048}}, true);
  put(d + "/Demo_Win_EN_ISO-Version.zip", write_archive("zip", {{"Demo.nrg", nrg}, {"readme.txt", "hi"}}));
  const rekit::Found f = rekit::find_source(d + "/Demo_Win_EN_ISO-Version.zip", rules());
  EXPECT(f.kind == rekit::Found::kDisc && f.game == "demo" && !f.on_disk);
  EXPECT(f.steps.size() == 1 && f.steps[0].entry == "Demo.nrg" && f.steps[0].kind == rekit::Step::kImage && f.steps[0].skip == 307200);
  // A Nero image whose data does not start at 0 or after the usual lead-in is named, not guessed at.
  const std::string odd = make_nrg({{2048, 0, iso, 40 * 2048}}, true);
  put(d + "/odd.zip", write_archive("zip", {{"Odd.nrg", odd}}));
  const rekit::Found g = rekit::find_source(d + "/odd.zip", rules());
  EXPECT(g.kind == rekit::Found::kNothing && g.detail.find("usual place") != std::string::npos);
}
#endif
