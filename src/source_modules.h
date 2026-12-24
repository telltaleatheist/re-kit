#pragma once
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "rekit/archive.h"
#include "rekit/sources.h"

// What the walk (sources.cpp, in the core) asks of a module it doesn't hold. The disc module (rekit_disc,
// disc_source.cpp) fills disc_module() when registered (rekit/disc_images.h); unset, the walk reads no disc image or cue
// sheet and says so. DESIGN.md, "Modules".
namespace rekit::detail {

// read_cue over a sheet's text (one inside an archive has no path); `name` for the errors.
bool parse_cue(std::istream& in, const std::string& name, std::vector<CueTrack>* tracks, std::string* err);

// An AUDIO track of a cue sheet, in bytes into its file.
struct CueTrackAt {
  std::string file, type;  // CueTrack's
  int number = 0;
  int64_t start = 0, end = -1;  // INDEX 01, and the next track's start; -1: the file's end
  bool high_first = false;      // the cue's word
  std::string kind;             // cue_kind_by_name's
  bool alone = true;            // the only track in its file
};
struct CueText {
  std::vector<std::string> files;  // every track's, the data's too
  std::vector<CueTrackAt> audio;
  std::string error;  // why it could not be read
};

// What an AUDIO track's file is by its bytes, then by its name and the cue's word. docs/cd-audio.md
struct CueSound {
  std::string kind;            // "" raw samples, or a WAV's of CD sound; else CueOther::kind
  int64_t start = 0, end = 0;  // the samples in the file; end -1 (cue_wav_sound): the file's end
};
CueSound cue_sound(const std::string& path, const std::string& type);
std::string cue_kind_by_name(const std::string& file, const std::string& type);  // "" raw
CueSound cue_wav_sound(const std::vector<uint8_t>& head);  // from a .wav's first bytes; kind "wav": not CD sound
inline constexpr size_t kCueWavHead = 1 << 16;
// `t` onto `f`'s raw tracks, `entry` its file there, `s` that file's samples.
void list_audio(Found* f, const CueTrackAt& t, const std::string& entry, const CueSound& s);
std::string cue_track_words(std::vector<int32_t> tracks);  // "Music tracks 2 to 4 and 9"

// What write_cue_audio and CueStream share (cue_audio.cpp). Whether the samples from `start` to `end` have the high byte
// first, `otherwise` when they don't say; a trackNN.wav's header.
bool high_byte_first(std::istream& in, int64_t start, int64_t end, bool otherwise);
void cue_wav_header(char* h, uint32_t bytes);

struct DiscModule {
  // An archive entry named .iso, .bin, .img or .nrg, streamed forward: true when it holds the game, with `f` filled (the
  // recipe's identity, kind kDisc, the label, `steps` the one image step, data_track, raw, raw_offset); else false. What
  // was seen goes to `detail` either way.
  bool (*entry)(ArchiveReader::ReadFn stream, const std::string& entry, const std::string& lower_base,
                const std::vector<const Clue*>& clues, Found* f, std::string* detail);
  // An archive entry's cue sheet text.
  CueText (*cue_text)(const std::string& text);
  // A folder, drive or disc image on disk: false when it can't be opened as one (the walk then tries it as a file); true
  // with each disc clue the recipe judged the game (`finds`, kind kDisc, their cue's audio tracks).
  bool (*on_disk)(const std::string& path, const SourceRules& rules, std::vector<Found>* finds, std::string* detail);
  CueSound (*wav_sound)(const std::vector<uint8_t>& head);  // cue_wav_sound
  std::string (*left_words)(const std::vector<CueOther>& tracks, const std::vector<std::string>& plays);  // cue_left_words
  void (*list_audio)(Found* f, const CueTrackAt& t, const std::string& entry, const CueSound& s);  // the function above
};

// The registered disc module; null when none is.
const DiscModule*& disc_module();

// The modules the linked kit registers by itself before a walk: every module in target rekit (modules_all.cpp), none in
// rekit_core (modules_none.cpp).
void default_modules();

// A name (lower case) the disc module reads: .iso, .bin, .img, .nrg or .cue.
bool disc_name(const std::string& lower_name);

}  // namespace rekit::detail
