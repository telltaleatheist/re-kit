#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "rekit/archive.h"
#include "rekit/sources.h"

// What the walk (sources.cpp, in the core) asks of a module it doesn't hold. The disc module (rekit_disc,
// disc_source.cpp) fills disc_module() when registered (rekit/disc_images.h); unset, the walk reads no disc image or cue
// sheet and says so. DESIGN.md, "Modules".
namespace rekit::detail {

// A cue sheet's track, from its text (one inside an archive has no path to read_cue).
struct CueTrackAt {
  std::string file;
  int number = 0;
  int64_t start = 0;  // INDEX 01, in bytes into its file
  bool audio = false;
};

struct DiscModule {
  // An archive entry named .iso, .bin, .img or .nrg, streamed forward: true when it holds the game, with `f` filled (the
  // recipe's identity, kind kDisc, the label, `steps` the one image step, data_track, raw, raw_offset); else false. What
  // was seen goes to `detail` either way.
  bool (*entry)(ArchiveReader::ReadFn stream, const std::string& entry, const std::string& lower_base,
                const std::vector<const Clue*>& clues, Found* f, std::string* detail);
  // An archive entry's cue sheet text.
  std::vector<CueTrackAt> (*cue_text)(const std::string& text);
  // A folder, drive or disc image on disk: false when it can't be opened as one (the walk then tries it as a file); true
  // with each disc clue the recipe judged the game (`finds`, kind kDisc, their cue's audio tracks).
  bool (*on_disk)(const std::string& path, const SourceRules& rules, std::vector<Found>* finds, std::string* detail);
};

// The registered disc module; null when none is.
const DiscModule*& disc_module();

// The modules the linked kit registers by itself before a walk: every module in target rekit (modules_all.cpp), none in
// rekit_core (modules_none.cpp).
void default_modules();

// A name (lower case) the disc module reads: .iso, .bin, .img, .nrg or .cue.
bool disc_name(const std::string& lower_name);

}  // namespace rekit::detail
