// The core alone (target rekit_core, its own test program): a disc image or a 3DS dump the game registered no module for
// is refused in plain words, a disc's folder is still read, and rekit_disc reads the image once registered
// (DESIGN.md, "Modules").
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "rekit/disc_images.h"
#include "rekit/sources.h"
#include "source_modules.h"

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

std::string dir(const std::string& name) {
  const std::string d = std::string(REKIT_TEST_TMP) + "/" + name;
  fs::create_directories(d);
  return d;
}

}  // namespace

TEST(modules_core_still_reads_a_discs_folder) {
  rekit::detail::disc_module() = nullptr;
  const std::string d = dir("core_folder");
  std::ofstream(d + "/SETUP.HDR", std::ios::binary) << "DHDR1";
  const rekit::Found f = rekit::find_source(d, disc_rules());
  EXPECT(f.kind == rekit::Found::kDisc && f.game == "demo" && f.on_disk);
}

TEST(modules_core_refuses_a_3ds_dump_with_no_3ds_module) {
  const std::string d = dir("core_3ds");
  std::ofstream(d + "/game.3ds", std::ios::binary) << std::string(4096, 'x');
  const rekit::Found f = rekit::find_source(d + "/game.3ds", disc_rules());
  EXPECT(f.kind == rekit::Found::kNothing && f.refused == rekit::kCantReadMessage);
}

#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"

TEST(modules_core_refuses_a_disc_image_until_rekit_disc_is_registered) {
  rekit::detail::disc_module() = nullptr;
  const std::string d = dir("core_iso");
  const std::string iso = write_archive("iso9660", {{"SETUP.HDR", "DHDR2"}});
  std::ofstream(d + "/demo.iso", std::ios::binary) << iso;
  std::ofstream(d + "/demo.cue") << "FILE \"demo.iso\" BINARY\n TRACK 01 MODE1/2048\n  INDEX 01 00:00:00\n";
  for (const char* name : {"/demo.iso", "/demo.cue"}) {
    const rekit::Found f = rekit::find_source(d + name, disc_rules());
    EXPECT(f.kind == rekit::Found::kNothing && f.refused == rekit::kCantReadMessage);
  }
  // Inside an archive: passed over, and the log says why.
  const std::string zip = temp_file("core_iso.zip", write_archive("zip", {{"cd/demo.iso", iso}}));
  const rekit::Found z = rekit::find_source(zip, disc_rules());
  EXPECT(z.kind == rekit::Found::kNothing && z.detail.find("which this game doesn't read") != std::string::npos);
  rekit::register_disc_images();
  const rekit::Found r = rekit::find_source(d + "/demo.iso", disc_rules());
  EXPECT(r.kind == rekit::Found::kDisc && r.game == "demo" && r.refused.empty());
  const rekit::Found rz = rekit::find_source(zip, disc_rules());
  EXPECT(rz.kind == rekit::Found::kDisc && rz.game == "demo");
  rekit::detail::disc_module() = nullptr;
}
#endif
