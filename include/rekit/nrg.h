#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// A Nero disc image (.nrg): the tracks' bytes first, then the footer's chunk
// list ("NER5" and a 64-bit offset in the last 12 bytes, or "NERO" and a
// 32-bit one in the last 8; chunks are a 4-byte id and a 32-bit length, all
// big-endian). The DAOX (NER5) and DAOI (NERO) chunks list the tracks: sector
// size, mode, and where each starts and ends in the file. Ported from
// make_game_dir.py's nrg_tracks (mechcommander-re), which carves the one
// 2048-byte data track out of the reference copy.
namespace rekit {

struct NrgTrack {
  uint32_t sector = 0;  // bytes a sector: 2048, 2336, 2352 or 2448
  uint8_t mode = 0;     // Nero's: 0 MODE1/2048, 2 MODE2/2336, 5 MODE1/2352, 6 MODE2/2352, 7 AUDIO, 0x0f/0x11/0x10 with subchannels
  uint64_t start = 0;   // INDEX 01, in bytes into the file
  uint64_t end = 0;     // the byte after the track
  bool audio = false;
  uint32_t user = 0;    // the 2048 user bytes' place in a sector
};

// `n` bytes at `off`; false when the file has fewer.
using NrgReadAt = std::function<bool(uint64_t off, uint8_t* out, size_t n)>;

// The tracks of an image `size` bytes long, in order. False, with `error`
// (not a Nero image, a damaged footer, or a track that runs past the end).
bool read_nrg(const NrgReadAt& at, uint64_t size, std::vector<NrgTrack>* tracks, std::string* error);

// The first track with data on it; null when there is none.
const NrgTrack* nrg_data_track(const std::vector<NrgTrack>& tracks);

// Where an .nrg's data track starts in a byte stream that cannot seek (an
// archive's entry), from its first bytes: the primary volume descriptor's
// "CD001" at sector 16 of a track that starts at 0 or after the usual 150
// sector lead-in (307,200 bytes). -1 when neither. A guess: the footer, at
// the end, gives the exact place (read_nrg).
int64_t nrg_sniff_start(const uint8_t* head, size_t n);
constexpr size_t kNrgSniffBytes = 307200 + 17 * 2048;

}  // namespace rekit
