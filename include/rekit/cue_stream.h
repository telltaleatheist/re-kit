#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "rekit/archive.h"
#include "rekit/sources.h"

// The music of a disc image inside an archive (Found::audio, Found::audio_other), written as write_cue_audio writes an
// unpacked one's, while the archive is read once, in order: the entry that holds the game's data can hold the tracks too.
// docs/cd-audio.md, Inside an archive
namespace rekit {

class CueStream {
 public:
  // Into `out_dir`. `plays`: write_cue_audio's.
  CueStream(const Found& found, const std::string& out_dir, const std::vector<std::string>& plays = {});
  ~CueStream();
  CueStream(const CueStream&) = delete;
  CueStream& operator=(const CueStream&) = delete;

  // The most this entry's tracks take on disk; 0: it holds none. `size`: the entry's, -1 not known.
  uint64_t bytes(const std::string& entry, int64_t size) const;
  // `read`, the entry's bytes from its first; its tracks are written as they pass. One entry at a time.
  ArchiveReader::ReadFn watch(const std::string& entry, ArchiveReader::ReadFn read);
  // Reads the rest of the watched entry and closes its tracks. False: the entry can't be read (`error`), a track can't be
  // written (`error`, `cannot_write`), or `tick` (after each piece read) said stop.
  bool finish(const std::function<bool()>& tick = nullptr);

  int written() const;       // the tracks
  uint64_t written_bytes() const;
  std::string left() const;  // for the player, once every entry has passed: the tracks left out or not found, and why; "" none
  const std::string& error() const;
  bool cannot_write() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace rekit
