#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

// A ZIP read from its central directory, entry by entry, stored or
// deflated, its CRC checked (from mw3-re's zutl_zip: a game patch's archives
// and self-extracting setups); raw deflate for InstallShield's chunks.
namespace rekit {

// Raw deflate into `out` (its size the expected length, or grown when 0).
// A chunk that ends on a flush, not a final block, is whole once every byte
// of it is taken.
bool inflate_raw(const uint8_t* in, size_t n, std::vector<uint8_t>* out, size_t expect);
// ZIP's CRC-32 (reflected, 0xedb88320), not zutl_zar's.
uint32_t zip_crc(const uint8_t* p, size_t n);

// A ZIP read from its central directory, entry by entry (no Zip64: the
// patch's archives are a few MB). A self-extracting exe with a ZIP appended
// reads the same, its offsets shifted by the stub.
struct Zip {
  struct Entry {
    std::string name;
    uint32_t method, crc, csize, usize, local;
  };
  std::FILE* f = nullptr;
  std::vector<Entry> entries;
  ~Zip();
  bool open(const std::filesystem::path& p);
  // One that is in memory already (a launcher's pages), and nothing but a ZIP: every entry a file stored or deflated,
  // none named twice (in any case), all within `limits` by what they say of themselves, before anything is unpacked.
  struct Limits {
    size_t files;
    uint64_t bytes;  // all of them unpacked
  };
  bool open_bytes(std::string bytes, const Limits& limits, std::string* error);
  bool read(const Entry& en, std::vector<uint8_t>* out, std::string* error);

 private:
  bool at(uint64_t from, uint8_t* to, size_t n);
  bool list(uint32_t* count);
  std::string bytes_;  // open_bytes'
  uint64_t size_ = 0;
};
}  // namespace rekit
