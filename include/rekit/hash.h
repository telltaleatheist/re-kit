#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

// SHA-256 and MD5 (from mw3-re's patch_import): files checked against known sums.
namespace rekit {
std::string sha256_hex(const uint8_t* data, size_t n);
// A file's SHA-256 as hex, read a megabyte at a time; empty when it cannot be read. By a path, opened wide on Windows: a
// folder outside the code page (a user's own name) reads too, with or without a UTF-8 manifest. No narrow form
// (2026-11-29): a narrow path on Windows is the code page's.
std::string sha256_path_hex(const std::filesystem::path& path);
// The same over data given in pieces (a mod's files, EXPORT and IMPORT);
// hex() once, at the end. The system's own SHA-256 where there is one (CommonCrypto on macOS, BCrypt on Windows: 7.5x
// and 1.75x the portable code's speed on 62 MB, BT-132); the portable code elsewhere, or when BCrypt can't start one.
struct Sha256 {
  Sha256();
  ~Sha256();
  Sha256(const Sha256&) = delete;
  Sha256& operator=(const Sha256&) = delete;
  void add(const uint8_t* data, size_t n);
  std::string hex();

 private:
  void block(const uint8_t* p);
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  uint8_t buf[64] = {};
  size_t used = 0;
  uint64_t total = 0;
  alignas(8) unsigned char sys[112] = {};  // the system's state: CommonCrypto's context, BCrypt's handle
  bool on_sys = false;
};
void md5(const uint8_t* data, size_t n, uint8_t out[16]);
}  // namespace rekit
