#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// A disc image's CD audio as the music files the program plays (from mw3-re,
// docs/fmv.md section 6, Music). An old game asks MCI for CD track N; a
// rebuild plays music/trackNN.wav, so a cue sheet's AUDIO track N is
// written as trackNN.wav: 44100 Hz, 16-bit stereo, from its
// INDEX 01 (the pregap, INDEX 00 to 01, left out) to the next track's start
// in the same file, or the file's end. A WAV's samples have the low byte first; an image made
// by cdrdao has the high byte first, often under a cue that says BINARY, and plays as white
// noise when copied as it is. So the samples themselves say (docs/cd-audio.md). A cue's files can
// also be WAVs with a header, MP3s, FLACs and others: those are never copied as raw sound.
namespace rekit {

struct CueTrack {
  int32_t number = 0;
  bool audio = false;
  std::string mode;          // the TRACK line's type, upper case: AUDIO, MODE1/2352, MODE1/2048, MODE2/2352
  std::string file;          // as the cue names it, relative to the cue's folder
  int64_t index0 = -1;       // frames (1/75 s, 2352 bytes) into the file; -1 none
  int64_t index1 = -1;
  bool motorola = false;     // its FILE line's type: samples with the high byte first (BINARY: the low byte)
  std::string type;          // that type, upper case: BINARY, MOTOROLA, WAVE, MP3, AIFF
};

// An AUDIO track whose file is neither raw sound nor a WAV of CD sound (44100 Hz, 16-bit, stereo).
struct CueOther {
  std::string file;    // as the cue names it (Found: the archive's entry)
  int32_t track = 0;
  std::string kind;    // its usual extension: "mp3", "flac", "ogg", "wav" (another format), "aiff", "opus"...; "other"
  bool alone = true;   // the only track in its file
};
// Whether such a track can be used by a copy of its file, trackNN.<kind>: `plays` (kinds) is what the game's player decodes.
bool cue_copied(const CueOther& track, const std::vector<std::string>& plays);
// What the player is told of the tracks that can't, and why; "" when all can.
std::string cue_left_words(const std::vector<CueOther>& tracks, const std::vector<std::string>& plays = {});

// The cue's tracks in order; false (and why) when it cannot be read or has none.
bool read_cue(const std::string& cue_path, std::vector<CueTrack>* tracks, std::string* err);

// Each AUDIO track into `out_dir`/trackNN.wav; `done` hears each one (its
// number and the bytes of sound). The tracks written, -1 on a bad cue.
// `progress` (optional) hears the bytes written of all the tracks'; false
// from it stops (the track being written is left partial, the count so far
// returned). `plays`: the kinds of file (CueOther::kind) the game's player decodes; such a track, alone in its file, is
// copied as trackNN.<kind>. The others are left out, `left` saying which and why (cue_left_words); null: `err` says it.
int32_t write_cue_audio(const std::string& cue_path, const std::string& out_dir,
                        const std::function<void(int32_t track, uint64_t bytes)>& done, std::string* err,
                        const std::function<bool(uint64_t written, uint64_t total)>& progress = nullptr,
                        const std::vector<std::string>& plays = {}, std::string* left = nullptr);

// Whether a file is a trackNN.wav as write_cue_audio writes it with its samples' bytes the wrong way round: one written
// before the samples were looked at. Any other file: false.
bool cue_audio_file_swapped(const std::string& wav_path);

}  // namespace rekit
