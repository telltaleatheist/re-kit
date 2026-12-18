// The whole kit (target rekit): the disc module reads with no registration by the game (DESIGN.md, "Modules"). A game
// that links rekit as before keeps reading a Nero image and a cue sheet's audio tracks.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "rekit/sources.h"

#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"

namespace {

namespace fs = std::filesystem;

rekit::SourceRules disc_rules() {
  rekit::SourceRules r;
  r.clues.push_back({rekit::Clue::kDisc, "setup.hdr", 1u << 20, [](const std::vector<uint8_t>& b) {
                       rekit::Identity id;
                       if (b.size() >= 4 && std::string(b.begin(), b.begin() + 4) == "DHDR") id.game = "demo", id.rank = 5;
                       return id;
                     }});
  return r;
}

void be(std::string& s, uint64_t v, int n) {
  for (int i = n - 1; i >= 0; --i) s += static_cast<char>(v >> (8 * i) & 0xff);
}

// A Nero image of one 2048-byte data track (the "NERO" footer, DAOI).
std::string nrg_of(const std::string& iso) {
  std::string out = iso, e(12, '\0');
  be(e, 2048, 2), e += '\0', e += '\0', e.append(2, '\0');
  be(e, 0, 4), be(e, 0, 4), be(e, iso.size(), 4);
  std::string d(20, '\0');
  d += '\1', d += '\1', d += e;
  out += "DAOI";
  be(out, d.size(), 4), out += d;
  out += "END!";
  be(out, 0, 4);
  out += "NERO";
  be(out, iso.size(), 4);
  return out;
}

}  // namespace

TEST(modules_the_whole_kit_reads_a_nero_image_and_a_cues_audio_unregistered) {
  const std::string d = std::string(REKIT_TEST_TMP) + "/modules_whole";
  fs::create_directories(d);
  const std::string iso = write_archive("iso9660", {{"SETUP.HDR", "DHDR1"}});
  std::ofstream(d + "/demo.nrg", std::ios::binary) << nrg_of(iso);
  const rekit::Found n = rekit::find_source(d + "/demo.nrg", disc_rules());
  EXPECT(n.kind == rekit::Found::kDisc && n.game == "demo" && n.refused.empty());
  std::ofstream(d + "/t1.bin", std::ios::binary) << raw_track(iso);
  std::ofstream(d + "/t2.bin", std::ios::binary) << std::string(2352 * 20, '\0');
  std::ofstream(d + "/demo.cue") << "FILE \"t1.bin\" BINARY\n TRACK 01 MODE1/2352\n  INDEX 01 00:00:00\n"
                                    "FILE \"t2.bin\" BINARY\n TRACK 02 AUDIO\n  INDEX 01 00:00:00\n";
  const rekit::Found c = rekit::find_source(d + "/demo.cue", disc_rules());
  EXPECT(c.kind == rekit::Found::kDisc && c.game == "demo" && c.audio == std::vector<std::string>({"t2.bin"}));
}
#endif
