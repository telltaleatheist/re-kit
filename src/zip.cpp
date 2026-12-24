#include "rekit/zip.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <set>
#include <string>
#include <utility>

#include "miniz/miniz_tinfl.h"

namespace rekit {
namespace {
uint32_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
}  // namespace

// Raw deflate into `out` (its size the expected length, or grown when 0).
// A chunk that ends on a flush, not a final block, is whole once every byte
// of it is taken.
bool inflate_raw(const uint8_t* in, size_t n, std::vector<uint8_t>* out, size_t expect) {
  tinfl_decompressor d;
  tinfl_init(&d);
  out->assign(expect ? expect : n * 4 + 1024, 0);
  size_t in_at = 0, out_at = 0;
  for (;;) {
    size_t in_n = n - in_at, out_n = out->size() - out_at;
    const tinfl_status s = tinfl_decompress(&d, in + in_at, &in_n, out->data(), out->data() + out_at, &out_n,
                                            TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    in_at += in_n, out_at += out_n;
    if (s == TINFL_STATUS_DONE || (s == TINFL_STATUS_FAILED_CANNOT_MAKE_PROGRESS && in_at == n)) break;
    if (s == TINFL_STATUS_HAS_MORE_OUTPUT && !expect) {
      out->resize(out->size() * 2);
      continue;
    }
    return false;
  }
  if (expect && out_at != expect) return false;
  out->resize(out_at);
  return true;
}

// ZIP's CRC-32 (reflected, 0xedb88320), not zutl_zar's.
uint32_t zip_crc(const uint8_t* p, size_t n) {
  static uint32_t t[256];
  if (!t[1])
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
  uint32_t c = 0xffffffffu;
  for (size_t i = 0; i < n; ++i) c = t[(c ^ p[i]) & 0xff] ^ (c >> 8);
  return c ^ 0xffffffffu;
}

Zip::~Zip() {
  if (f) std::fclose(f);
}

// `n` bytes from `from`: the file's, or those in memory. False past the end.
bool Zip::at(uint64_t from, uint8_t* to, size_t n) {
  if (from > size_ || n > size_ - from) return false;
  if (!f) return std::copy_n(reinterpret_cast<const uint8_t*>(bytes_.data()) + from, n, to), true;
  return std::fseek(f, static_cast<long>(from), SEEK_SET) == 0 && std::fread(to, 1, n, f) == n;
}

bool Zip::open(const std::filesystem::path& p) {
  f = std::fopen(p.string().c_str(), "rb");
  if (!f || std::fseek(f, 0, SEEK_END) != 0) return false;
  const long size = std::ftell(f);
  if (size < 0) return false;
  size_ = static_cast<uint64_t>(size);
  uint32_t count = 0;
  return list(&count);
}

bool Zip::list(uint32_t* files) {
  const int64_t size = static_cast<int64_t>(size_);  // not long: 32 bits on Windows, where a size past 2 GB turned negative
  const int64_t tail = std::min<int64_t>(size, 0x10000 + 22);
  std::vector<uint8_t> t(static_cast<size_t>(tail));
  if (!at(static_cast<uint64_t>(size - tail), t.data(), t.size())) return false;
  int64_t eocd = -1;
  for (int64_t i = tail - 22; i >= 0; --i)
    if (le32(&t[static_cast<size_t>(i)]) == 0x06054b50) {
      eocd = i;
      break;
    }
  if (eocd < 0) return false;
  const uint8_t* e = &t[static_cast<size_t>(eocd)];
  const uint32_t count = le16(e + 10), cd_size = le32(e + 12), cd_off = le32(e + 16);
  const int64_t cd_at = size - tail + eocd - static_cast<int64_t>(cd_size);
  if (cd_at < 0 || cd_off == 0xffffffffu) return false;
  const int64_t shift = cd_at - static_cast<int64_t>(cd_off);  // the stub before an appended ZIP
  std::vector<uint8_t> cd(cd_size);
  if (!at(static_cast<uint64_t>(cd_at), cd.data(), cd.size())) return false;
  size_t from = 0;
  for (*files = 0; *files < count && from + 46 <= cd.size(); ++*files) {
    const uint8_t* c = &cd[from];
    if (le32(c) != 0x02014b50) return false;
    const uint32_t nlen = le16(c + 28), xlen = le16(c + 30), clen = le16(c + 32);
    if (from + 46 + nlen > cd.size()) return false;
    Entry en{std::string(reinterpret_cast<const char*>(c + 46), nlen), le16(c + 10), le32(c + 16), le32(c + 20),
             le32(c + 24), static_cast<uint32_t>(le32(c + 42) + shift)};
    std::replace(en.name.begin(), en.name.end(), '\\', '/');
    if (!en.name.empty() && en.name.back() != '/') entries.push_back(en);
    from += 46 + nlen + xlen + clen;
  }
  if (!bytes_.empty() && (*files != count || from != cd.size() || shift != 0)) return false;  // in memory: whole, and no stub
  return true;
}

bool Zip::open_bytes(std::string bytes, const Limits& limits, std::string* error) {
  bytes_ = std::move(bytes), size_ = bytes_.size();
  uint32_t count = 0;
  if (size_ < 22 || size_ > 0x7fffffff || !list(&count)) return *error = "not a whole zip", false;
  if (count > limits.files) return *error = "more than " + std::to_string(limits.files) + " files", false;
  if (count != entries.size()) return *error = "a folder or a file without a name in it", false;
  uint64_t all = 0;
  std::set<std::string> names;
  for (const Entry& e : entries) {
    std::string low = e.name;
    for (char& c : low) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (!names.insert(low).second) return *error = e.name + " is in it twice", false;
    if (e.method != 0 && e.method != 8) return *error = e.name + ": compressed by a method other than deflate", false;
    if ((all += e.usize) > limits.bytes) return *error = "more than " + std::to_string(limits.bytes) + " bytes unpacked", false;
  }
  return true;
}

bool Zip::read(const Entry& en, std::vector<uint8_t>* out, std::string* error) {
  uint8_t h[30];
  if (!at(en.local, h, 30) || le32(h) != 0x04034b50) {
    *error = en.name + ": no local header";
    return false;
  }
  // What it says it takes is only believed as far as the file goes.
  std::vector<uint8_t> raw(en.csize <= size_ ? en.csize : 0);
  if (raw.size() != en.csize || !at(uint64_t{en.local} + 30 + le16(h + 26) + le16(h + 28), raw.data(), raw.size())) {
    *error = en.name + ": cut short";
    return false;
  }
  if (en.method == 0) {
    *out = std::move(raw);
  } else if (en.method != 8 || !inflate_raw(raw.data(), raw.size(), out, en.usize)) {
    *error = en.name + (en.method == 8 ? ": does not inflate" : ": compressed by a method other than deflate");
    return false;
  }
  if (out->size() != en.usize || zip_crc(out->data(), out->size()) != en.crc) {
    *error = en.name + ": CRC does not match (a damaged download?)";
    return false;
  }
  return true;
}

}  // namespace rekit
