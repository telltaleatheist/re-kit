#pragma once
// A zip made in memory, its files stored, and any field of it made wrong: for what a reader has to refuse. No library.
#include <cstdint>
#include <string>
#include <vector>

#include "rekit/zip.h"

namespace zip_maker {

struct File {
  std::string name, data;
  int64_t says_unpacked = -1, says_packed = -1;  // what the zip's table says; -1 the truth
  int method = 0;                                // stored; 8: `data` is deflated already
  bool bad_crc = false;
};

inline std::string le(uint32_t v, int bytes) {
  std::string s;
  for (int i = 0; i < bytes; ++i) s += static_cast<char>(v >> (8 * i) & 0xff);
  return s;
}

// `says_files`: how many the zip says it has, -1 the truth.
inline std::string zip(const std::vector<File>& files, int says_files = -1) {
  std::string body, table;
  for (const File& f : files) {
    const uint32_t crc = rekit::zip_crc(reinterpret_cast<const uint8_t*>(f.data.data()), f.data.size()) ^ (f.bad_crc ? 1u : 0u);
    const uint32_t packed = static_cast<uint32_t>(f.says_packed < 0 ? static_cast<int64_t>(f.data.size()) : f.says_packed);
    const uint32_t unpacked = static_cast<uint32_t>(f.says_unpacked < 0 ? static_cast<int64_t>(f.data.size()) : f.says_unpacked);
    const std::string same = le(20, 2) + le(0, 2) + le(static_cast<uint32_t>(f.method), 2) + le(0, 4) + le(crc, 4) + le(packed, 4) + le(unpacked, 4) +
                             le(static_cast<uint32_t>(f.name.size()), 2) + le(0, 2);
    table += "PK\x01\x02" + le(20, 2) + same + le(0, 2) + le(0, 2) + le(0, 2) + le(0, 4) + le(static_cast<uint32_t>(body.size()), 4) + f.name;
    body += "PK\x03\x04" + same + f.name + f.data;
  }
  const uint32_t n = static_cast<uint32_t>(says_files < 0 ? static_cast<int>(files.size()) : says_files);
  return body + table + "PK\x05\x06" + le(0, 4) + le(n, 2) + le(n, 2) + le(static_cast<uint32_t>(table.size()), 4) + le(static_cast<uint32_t>(body.size()), 4) + le(0, 2);
}

}  // namespace zip_maker
