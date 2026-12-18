#include "rekit/ds_dump.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

#include "rekit/files.h"
#include "rekit/hash.h"

namespace rekit::ds {
namespace fs = std::filesystem;
namespace {

constexpr uint64_t kBlockUnit = 0x200;
constexpr uint64_t kMaxCode = 256u << 20;

uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint64_t le64(const uint8_t* p) { return le32(p) | static_cast<uint64_t>(le32(p + 4)) << 32; }
uint32_t be32(const uint8_t* p) { return static_cast<uint32_t>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
uint64_t be64(const uint8_t* p) { return static_cast<uint64_t>(be32(p)) << 32 | be32(p + 4); }
uint64_t align_up(uint64_t x, uint64_t a) { return (x + a - 1) / a * a; }

std::string lower(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string sha256_of(const std::vector<uint8_t>& v) { return sha256_hex(v.data(), v.size()); }
std::string hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) s += d[p[i] >> 4], s += d[p[i] & 15];
  return s;
}
bool same_hash(const std::vector<uint8_t>& data, const uint8_t* want) { return sha256_of(data) == hex(want, 32); }

// UTF-16LE (a RomFS name) as UTF-8.
std::string utf8(const uint8_t* p, size_t bytes) {
  std::string out;
  for (size_t i = 0; i + 1 < bytes; i += 2) {
    uint32_t c = le16(p + i);
    if (c >= 0xD800 && c < 0xDC00 && i + 3 < bytes) {
      const uint32_t d = le16(p + i + 2);
      if (d >= 0xDC00 && d < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00), i += 2;
    }
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) out += static_cast<char>(0xC0 | c >> 6), out += static_cast<char>(0x80 | (c & 0x3F));
    else if (c < 0x10000)
      out += static_cast<char>(0xE0 | c >> 12), out += static_cast<char>(0x80 | (c >> 6 & 0x3F)), out += static_cast<char>(0x80 | (c & 0x3F));
    else
      out += static_cast<char>(0xF0 | c >> 18), out += static_cast<char>(0x80 | (c >> 12 & 0x3F)),
          out += static_cast<char>(0x80 | (c >> 6 & 0x3F)), out += static_cast<char>(0x80 | (c & 0x3F));
  }
  return out;
}

// The size .code has once decompressed (BLZ: its last eight bytes), 0 when the footer is not one.
uint64_t blz_size(const uint8_t* foot, uint64_t len) {
  const uint32_t top = le32(foot), inc = le32(foot + 4);
  const uint64_t hdr = top >> 24, enc = top & 0xFFFFFF;
  if (hdr < 8 || hdr > len || enc > len || enc < hdr || len + inc > kMaxCode) return 0;
  return len + inc;
}

// The 3DS's backward LZ ("BLZ"); false when the stream runs out of its own bounds.
bool blz_decompress(const std::vector<uint8_t>& d, std::vector<uint8_t>* out_v) {
  if (d.size() < 8) return false;
  const uint32_t top = le32(&d[d.size() - 8]), inc = le32(&d[d.size() - 4]);
  const int64_t hdr = top >> 24, enc = top & 0xFFFFFF;
  if (!blz_size(&d[d.size() - 8], d.size())) return false;
  std::vector<uint8_t>& out = *out_v;
  out = d;
  out.resize(d.size() + inc);
  int64_t src = static_cast<int64_t>(d.size()) - hdr, stop = static_cast<int64_t>(d.size()) - enc, dst = static_cast<int64_t>(out.size());
  while (src > stop) {
    if (src - 1 < 0) return false;
    uint8_t ctl = d[static_cast<size_t>(src - 1)];
    --src;
    for (int i = 0; i < 8; ++i) {
      if (src <= stop) break;
      if (ctl & 0x80) {
        if (src < 2) return false;
        const int a = d[static_cast<size_t>(src - 1)], b = d[static_cast<size_t>(src - 2)];
        src -= 2;
        const int seg = a << 8 | b;
        const int ln = (seg >> 12) + 3, disp = (seg & 0xFFF) + 3;
        for (int k = 0; k < ln; ++k) {
          --dst;
          if (dst < 0 || dst + disp >= static_cast<int64_t>(out.size())) return false;
          out[static_cast<size_t>(dst)] = out[static_cast<size_t>(dst + disp)];
        }
      } else {
        --dst;
        --src;
        if (dst < 0) return false;
        out[static_cast<size_t>(dst)] = d[static_cast<size_t>(src)];
      }
      ctl = static_cast<uint8_t>(ctl << 1);
    }
  }
  return true;
}

// A RomFS name that is safe as one component of a path: not empty, ".", "..", and none of '/', '\\', ':', NUL or control
// characters, no Windows device name (a dump is a stranger's file; its names must not lead a copy out of its folder).
bool safe_name(const std::string& n) {
  if (n.empty() || n == "." || n == "..") return false;
  if (n.back() == '.' || n.back() == ' ' || windows_device_name(n)) return false;
  for (unsigned char c : n)
    if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' || c == ':') return false;
  return true;
}

const char* region_of(char c) {
  switch (c) {
    case 'E': return "USA";
    case 'P': return "Europe";
    case 'J': return "Japan";
    case 'K': return "Korea";
    case 'C': return "China";
    case 'T': return "Taiwan";
    case 'A': return "Region free";
    case 'X': case 'Y': case 'W': return "Multi-region";
    default: return "unknown";
  }
}

}  // namespace

// One NCCH in the file: where it is, and what its header says.
struct Ncch {
  uint64_t base = 0;        // its first byte in the file
  uint64_t unit = kBlockUnit;
  uint8_t head[0x200] = {};
  std::string label;        // "partition 0", "content 0"
  bool has_exheader = false, exheader_ok = false;
  std::vector<uint8_t> exheader;
  bool has_exefs = false, exefs_ok = false;
  uint64_t exefs_at = 0, exefs_size = 0, exefs_hashed = 0;
  bool has_romfs = false, romfs_ok = false;
  uint64_t romfs_at = 0, romfs_size = 0, romfs_hashed = 0;
  uint64_t l1 = 0, l2 = 0, l3 = 0, s1 = 0, s2 = 0, s3 = 0, master = 0, b1 = 0, b2 = 0, b3 = 0;  // IVFC levels, from romfs_at
};

struct Dump::Impl {
  std::ifstream f;
  uint64_t size = 0;
  std::vector<Ncch> parts;   // what to verify
  int main = -1;             // the game's own NCCH: files come from it
  // a CIA's contents, for verify()
  struct Content { uint32_t idx; uint64_t at, size; uint8_t hash[32]; };
  std::vector<Content> contents;
  bool cia = false;
  std::vector<uint8_t> code;  // .code once decompressed
  bool code_loaded = false, code_bad = false;
  struct ExeEntry { std::string name; uint64_t off, size; uint8_t hash[32]; };
  std::vector<ExeEntry> exe;
  // RomFS files
  uint64_t romfs_data = 0;  // absolute

  bool at(uint64_t off, uint8_t* out, size_t n) {
    if (n > size || off > size - n) return false;
    f.clear();
    f.seekg(static_cast<std::streamoff>(off));
    f.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(n));
    return static_cast<size_t>(f.gcount()) == n;
  }
  bool bytes(uint64_t off, uint64_t n, std::vector<uint8_t>* v) {
    if (n > (1u << 30) || n > size || off > size - n) return false;
    v->resize(static_cast<size_t>(n));
    return n == 0 || at(off, v->data(), static_cast<size_t>(n));
  }
  // The SHA-256 of `n` bytes from `off`, a megabyte at a time; "" when short. progress: bytes done so far.
  std::string sha_range(uint64_t off, uint64_t n, const std::function<bool(uint64_t)>& tick = nullptr) {
    Sha256 h;
    std::vector<uint8_t> b(1u << 20);
    for (uint64_t done = 0; done < n;) {
      const size_t take = static_cast<size_t>(std::min<uint64_t>(b.size(), n - done));
      if (!at(off + done, b.data(), take)) return "";
      h.add(b.data(), take), done += take;
      if (tick && !tick(take)) return "?";
    }
    return h.hex();
  }
};

Dump::Dump() : p_(new Impl) {}
Dump::~Dump() = default;

const Dump::File* Dump::find(const std::string& path) const {
  const std::string want = lower(path);
  for (const File& f : files_)
    if (lower(f.path) == want) return &f;
  return nullptr;
}

namespace {

// Reads an NCCH's header and decides, by content, which of its sections are plaintext.
bool read_ncch(Dump::Impl& d, uint64_t base, const std::string& label, Ncch* n, std::string* error) {
  n->base = base, n->label = label;
  if (!d.at(base, n->head, sizeof n->head) || std::memcmp(n->head + 0x100, "NCCH", 4) != 0) {
    *error = label + ": no NCCH header where one should be (NCCH headers are never encrypted), so this is not a 3DS game image or the file is damaged";
    return false;
  }
  n->unit = kBlockUnit << (n->head[0x188 + 6] & 7);
  const uint8_t* h = n->head;
  n->has_exheader = le32(h + 0x180) != 0;
  if (n->has_exheader) {
    if (!d.bytes(base + 0x200, 0x400, &n->exheader)) {
      *error = label + ": the file ends inside the extended header";
      return false;
    }
    n->exheader_ok = same_hash(n->exheader, h + 0x160);
  }
  n->exefs_at = static_cast<uint64_t>(le32(h + 0x1A0)) * n->unit, n->exefs_size = static_cast<uint64_t>(le32(h + 0x1A4)) * n->unit;
  n->exefs_hashed = static_cast<uint64_t>(le32(h + 0x1A8)) * n->unit;
  n->has_exefs = n->exefs_size != 0;
  if (n->has_exefs) {
    std::vector<uint8_t> v;
    n->exefs_ok = n->exefs_hashed >= 0x200 && n->exefs_hashed <= n->exefs_size && d.bytes(base + n->exefs_at, n->exefs_hashed, &v) &&
                  same_hash(v, h + 0x1C0);
  }
  n->romfs_at = static_cast<uint64_t>(le32(h + 0x1B0)) * n->unit, n->romfs_size = static_cast<uint64_t>(le32(h + 0x1B4)) * n->unit;
  n->romfs_hashed = static_cast<uint64_t>(le32(h + 0x1B8)) * n->unit;
  n->has_romfs = n->romfs_size != 0;
  if (n->has_romfs) {
    std::vector<uint8_t> v, iv;
    n->romfs_ok = n->romfs_hashed >= 0x60 && n->romfs_hashed <= n->romfs_size && d.bytes(base + n->romfs_at, n->romfs_hashed, &v) &&
                  same_hash(v, h + 0x1E0) && std::memcmp(v.data(), "IVFC", 4) == 0;
    if (n->romfs_ok) {
      const uint8_t* iv0 = v.data();
      n->master = le32(iv0 + 8);
      uint64_t off[3], sz[3], bs[3];
      bool sane = true;
      for (int k = 0; k < 3; ++k) {
        const uint8_t* e = iv0 + 0x0C + k * 0x18;
        const uint32_t lg = le32(e + 16);
        off[k] = le64(e), sz[k] = le64(e + 8);
        sane = sane && lg >= 9 && lg <= 24 && sz[k] <= n->romfs_size && n->master <= n->romfs_size;
        bs[k] = uint64_t{1} << (lg >= 9 && lg <= 24 ? lg : 9);
      }
      if (!sane) {
        n->romfs_ok = false;
        return true;
      }
      n->b1 = bs[0], n->b2 = bs[1], n->b3 = bs[2], n->s1 = sz[0], n->s2 = sz[1], n->s3 = sz[2];
      n->l3 = align_up(0x60 + n->master, bs[2]);
      n->l1 = align_up(n->l3 + sz[2], bs[0]);
      n->l2 = align_up(n->l1 + sz[0], bs[1]);
      if (0x60 + n->master > v.size() || n->l1 > n->romfs_size || n->l2 > n->romfs_size || n->l3 > n->romfs_size ||
          sz[2] > n->romfs_size - n->l3 || sz[0] > n->romfs_size - n->l1 || sz[1] > n->romfs_size - n->l2)
        n->romfs_ok = false;
    }
  }
  return true;
}

// Plaintext when any present section matches its own hash; none matching is encrypted (or damaged).
bool plaintext(const Ncch& n) {
  const bool any = n.has_exheader || n.has_exefs || n.has_romfs;
  if (!any) return true;
  return (n.has_exheader && n.exheader_ok) || (n.has_exefs && n.exefs_ok) || (n.has_romfs && n.romfs_ok);
}

}  // namespace

bool Dump::open(const std::string& path, std::string* error) {
  Impl& d = *p_;
  std::string err;
  if (!error) error = &err;
  encrypted_ = false, files_.clear(), info_ = Info(), notes_.clear();
  d.parts.clear(), d.contents.clear(), d.exe.clear(), d.code.clear(), d.code_loaded = d.code_bad = false, d.main = -1, d.cia = false;
  std::error_code ec;
  const fs::path fp = fs::u8path(path);
  if (!fs::is_regular_file(fp, ec)) return *error = "not a file", false;
  d.size = fs::file_size(fp, ec);
  d.f.close();
  d.f.clear();
  d.f.open(fp, std::ios::binary);
  if (!d.f) return *error = "cannot be read", false;

  uint8_t head[0x200] = {};
  if (!d.at(0, head, 0x20)) return *error = "too small to be a 3DS game image", false;
  uint64_t main_base = 0;
  std::string main_label;
  if (d.size >= 0x200 && d.at(0, head, 0x200) && std::memcmp(head + 0x100, "NCSD", 4) == 0) {
    info_.kind = "3DS cartridge image";
    const uint64_t unit = kBlockUnit << (head[0x188 + 6] & 7);
    uint64_t end = 0;
    std::vector<std::pair<uint64_t, uint64_t>> pt;
    for (int i = 0; i < 8; ++i) {
      const uint64_t o = static_cast<uint64_t>(le32(head + 0x120 + i * 8)) * unit, s = static_cast<uint64_t>(le32(head + 0x124 + i * 8)) * unit;
      pt.push_back({o, s});
      if (s) end = std::max(end, o + s);
    }
    if (end > d.size) return *error = "the image is cut short (its partitions end past the file's end)", false;
    for (int i = 0; i < 8; ++i) {
      if (!pt[static_cast<size_t>(i)].second) continue;
      Ncch n;
      if (!read_ncch(d, pt[static_cast<size_t>(i)].first, "partition " + std::to_string(i), &n, error)) return false;
      if (i == 0) d.main = static_cast<int>(d.parts.size());
      d.parts.push_back(n);
    }
    if (d.main < 0) return *error = "the image has no game partition", false;
  } else if (d.size >= 0x200 && std::memcmp(head + 0x100, "NCCH", 4) == 0) {
    info_.kind = "3DS CXI";
    Ncch n;
    if (!read_ncch(d, 0, "content", &n, error)) return false;
    d.main = 0, d.parts.push_back(n);
  } else if (le32(head) == 0x2020) {
    info_.kind = "3DS CIA";
    d.cia = true;
    const uint64_t cert = le32(head + 8), tik = le32(head + 12), tmd = le32(head + 16), meta = le32(head + 20), content = le64(head + 24);
    (void)meta;
    const uint64_t tmd_at = align_up(align_up(align_up(le32(head), 0x40) + cert, 0x40) + tik, 0x40);
    const uint64_t con_at = align_up(tmd_at + tmd, 0x40);
    if (con_at > d.size || content > d.size - con_at) return *error = "the CIA is cut short", false;
    std::vector<uint8_t> t;
    if (tmd < 0x200 || !d.bytes(tmd_at, tmd, &t)) return *error = "the CIA's title metadata cannot be read", false;
    uint64_t sig = 0;
    switch (be32(t.data())) {
      case 0x10000: case 0x10003: sig = 0x200 + 0x3C; break;
      case 0x10001: case 0x10004: sig = 0x100 + 0x3C; break;
      case 0x10002: case 0x10005: sig = 0x3C + 0x40; break;
      default: return *error = "the CIA's title metadata has an unknown signature type", false;
    }
    const uint64_t h = 4 + sig;
    const uint64_t count = h + 0x9E + 2 <= t.size() ? be16(&t[h + 0x9E]) : 0;
    const uint64_t recs = h + 0xC4 + 64 * 0x24;
    if (!count || recs + count * 0x30 > t.size()) return *error = "the CIA's title metadata is damaged", false;
    {
      const uint16_t tv = be16(&t[h + 0x9C]);
      info_.program_id = be64(&t[h + 0x4C]);
      info_.version = std::to_string(tv >> 10) + "." + std::to_string(tv >> 4 & 0x3F) + "." + std::to_string(tv & 0xF);
    }
    uint64_t at = con_at;
    uint64_t main_at = 0;
    bool have = false;
    for (uint64_t k = 0; k < count; ++k) {
      const uint8_t* r = &t[recs + k * 0x30];
      Impl::Content c;
      c.idx = be16(r + 4), c.size = be64(r + 8), c.at = at;
      std::memcpy(c.hash, r + 16, 32);
      const uint16_t type = be16(r + 6);
      if (at > d.size || c.size > d.size - at) return *error = "the CIA is cut short", false;
      d.contents.push_back(c);
      if (c.idx == 0) main_at = at, have = true, main_label = (type & 1) ? "enc" : "";
      at = align_up(at + c.size, 0x40);
    }
    if (!have) return *error = "the CIA has no main content", false;
    uint8_t magic[4];
    if (!d.at(main_at + 0x100, magic, 4) || std::memcmp(magic, "NCCH", 4) != 0) {
      if (main_label == "enc") return encrypted_ = true, *error = kEncryptedMessage, false;
      return *error = "the CIA's main content has no NCCH header, so this is not a 3DS game or the file is damaged", false;
    }
    Ncch n;
    if (!read_ncch(d, main_at, "content 0", &n, error)) return false;
    d.main = 0, d.parts.push_back(n);
  } else {
    return *error = "not a 3DS game image this reads (.3ds, .cci, .cxi or .cia)", false;
  }

  // Encrypted or not, by content: every NCCH here must have a matching section.
  for (const Ncch& n : d.parts)
    if (!plaintext(n)) return encrypted_ = true, *error = kEncryptedMessage, false;

  const Ncch& m = d.parts[static_cast<size_t>(d.main)];
  info_.product.assign(reinterpret_cast<const char*>(m.head + 0x150), strnlen(reinterpret_cast<const char*>(m.head + 0x150), 16));
  if (!d.cia) info_.program_id = le64(m.head + 0x118);
  info_.region = info_.product.empty() ? "unknown" : region_of(info_.product.back());
  info_.no_crypto_flag = (m.head[0x188 + 7] & 4) != 0;
  const bool packed = m.exheader_ok && (m.exheader[0x0D] & 1);
  if (m.exheader_ok && !d.cia) info_.version = "remaster version " + std::to_string(le16(&m.exheader[0x0E]));

  // The ExeFS: its files, each as the dump has it ("code.bin" for .code, decompressed).
  if (m.exefs_ok) {
    std::vector<uint8_t> eh;
    if (d.bytes(m.base + m.exefs_at, 0x200, &eh))
      for (int k = 0; k < 10; ++k) {
        const uint8_t* e = &eh[static_cast<size_t>(k) * 16];
        const uint32_t off = le32(e + 8), size = le32(e + 12);
        if (!size) continue;
        Impl::ExeEntry x;
        x.name.assign(reinterpret_cast<const char*>(e), strnlen(reinterpret_cast<const char*>(e), 8));
        x.off = m.base + m.exefs_at + 0x200 + off, x.size = size;
        std::memcpy(x.hash, &eh[0xC0 + static_cast<size_t>(9 - k) * 0x20], 32);
        d.exe.push_back(x);
        File f;
        f.at = x.off, f.size = size;
        if (x.name == ".code") {
          f.path = "exefs/code.bin", f.code = true, f.packed = packed;
          if (packed) {
            uint8_t foot[8];
            const uint64_t un = size >= 8 && d.at(x.off + size - 8, foot, 8) ? blz_size(foot, size) : 0;
            if (!un) continue;  // a damaged footer: no code.bin offered; verify() says
            f.size = un;
          }
        } else {
          f.path = "exefs/" + x.name;
        }
        files_.push_back(f);
        if (x.name == "icon" && size >= 0x200 + 0x180 + 8) {
          std::vector<uint8_t> ic;
          if (d.bytes(x.off, 0x8 + 0x200 + 0x180, &ic) && std::memcmp(ic.data(), "SMDH", 4) == 0) {
            std::string t = utf8(&ic[8 + 0x200 + 0x80], 0x100);
            const size_t z = t.find('\0');
            if (z != std::string::npos) t.resize(z);
            for (char& c : t)
              if (c == '\n') c = ' ';
            info_.title = t;
          }
        }
      }
  }

  // The RomFS tree.
  if (m.romfs_ok) {
    const uint64_t l3 = m.base + m.romfs_at + m.l3;
    uint8_t hd[0x28];
    if (m.s3 >= sizeof hd && d.at(l3, hd, sizeof hd) && le32(hd) == 0x28) {
      const uint64_t dm = le32(hd + 12), dms = le32(hd + 16), fm = le32(hd + 28), fms = le32(hd + 32), fdata = le32(hd + 36);
      std::vector<uint8_t> dmeta, fmeta;
      if (dms <= m.s3 && dm <= m.s3 - dms && fms <= m.s3 && fm <= m.s3 - fms && fdata <= m.s3 && d.bytes(l3 + dm, dms, &dmeta) && d.bytes(l3 + fm, fms, &fmeta)) {
        auto dir_path = [&](uint64_t o) {
          std::vector<std::string> parts;
          for (int depth = 0; o != 0 && depth < 64; ++depth) {
            if (o + 24 > dmeta.size()) return std::string("\x01");
            const uint32_t nl = le32(&dmeta[o + 20]);
            if (o + 24 + nl > dmeta.size()) return std::string("\x01");
            parts.push_back(utf8(&dmeta[o + 24], nl));
            if (!safe_name(parts.back())) return std::string("\x01");
            o = le32(&dmeta[o]);
          }
          if (o != 0) return std::string("\x01");
          std::string s;
          for (size_t i = parts.size(); i-- > 0;) s += parts[i] + "/";
          return s;
        };
        size_t skipped = 0;
        for (uint64_t o = 0; o + 32 <= fmeta.size();) {
          const uint64_t parent = le32(&fmeta[o]), dat = le64(&fmeta[o + 8]), sz = le64(&fmeta[o + 16]), nl = le32(&fmeta[o + 28]);
          if (o + 32 + nl > fmeta.size()) break;
          const std::string dp = dir_path(parent);
          const std::string name = utf8(&fmeta[o + 32], nl);
          if (dp != "\x01" && safe_name(name) && sz <= m.s3 - fdata && dat <= m.s3 - fdata - sz) {
            File f;
            f.path = "romfs/" + dp + name, f.size = sz, f.at = l3 + fdata + dat;
            files_.push_back(f);
          } else {
            ++skipped;
          }
          o += align_up(32 + nl, 4);
        }
        if (skipped) notes_ = std::to_string(skipped) + " RomFS file(s) left out: an unsafe name or a place outside the RomFS\n";
      }
    }
  }
  return true;
}

bool Dump::read(const File& f, uint64_t off, size_t n, uint8_t* out) {
  Impl& d = *p_;
  if (n > f.size || off > f.size - n) return false;
  if (!f.code || !f.packed) return d.at(f.at + off, out, n);
  if (!d.code_loaded) {
    d.code_loaded = true;
    std::vector<uint8_t> raw;
    uint64_t packed_size = 0;
    for (const auto& e : d.exe)
      if (e.name == ".code") packed_size = e.size;
    d.code_bad = !d.bytes(f.at, packed_size, &raw) || !blz_decompress(raw, &d.code);
  }
  if (d.code_bad || off + n > d.code.size()) return false;
  std::memcpy(out, d.code.data() + off, n);
  return true;
}

bool Dump::verify(std::vector<Check>* checks, bool* cancelled, const std::function<bool(double)>& progress) {
  Impl& d = *p_;
  checks->clear();
  if (cancelled) *cancelled = false;
  uint64_t total = 1, done = 0;
  for (const Ncch& n : d.parts) total += n.romfs_size + n.exefs_size;
  for (const auto& c : d.contents) total += c.size;
  bool stop = false;
  auto tick = [&](uint64_t n) {
    done += n;
    if (progress && !progress(std::min(1.0, static_cast<double>(done) / static_cast<double>(total)))) return stop = true, false;
    return true;
  };
  auto add = [&](const std::string& what, bool ok) { checks->push_back({what, ok}); };
  for (const auto& c : d.contents) {
    const std::string h = d.sha_range(c.at, c.size, tick);
    if (stop) break;
    add("content " + std::to_string(c.idx) + " against the title metadata", h == hex(c.hash, 32));
  }
  for (const Ncch& n : d.parts) {
    if (stop) break;
    const std::string& L = n.label;
    if (n.has_exheader) add(L + " exheader", n.exheader_ok);
    if (n.has_exefs) {
      add(L + " ExeFS header", n.exefs_ok);
      if (n.exefs_ok && &n == &d.parts[static_cast<size_t>(d.main)]) {
        for (const auto& e : d.exe) {
          const std::string h = d.sha_range(e.off, e.size, tick);
          if (stop) break;
          add(L + " ExeFS " + e.name, h == hex(e.hash, 32));
        }
        const bool have_code = std::any_of(files_.begin(), files_.end(), [](const File& f) { return f.code; });
        if (n.exheader_ok && (n.exheader[0x0D] & 1) && !have_code) add(L + " ExeFS .code decompressing", false);
      } else if (n.exefs_ok) {
        // another partition's ExeFS: its header's hash only
      }
    }
    if (n.has_romfs) {
      add(L + " RomFS header", n.romfs_ok);
      if (n.romfs_ok) {
        const uint64_t rfs = n.base + n.romfs_at;
        std::vector<uint8_t> master, l1, l2;
        const bool got = d.bytes(rfs + 0x60, n.master, &master) && d.bytes(rfs + n.l1, n.s1, &l1) && d.bytes(rfs + n.l2, n.s2, &l2);
        // hashes of one level's blocks against the table above it
        auto level = [&](const std::vector<uint8_t>& table, uint64_t at, uint64_t sz, uint64_t blk) {
          for (uint64_t k = 0; k * blk < sz; ++k) {
            std::vector<uint8_t> b(static_cast<size_t>(blk), 0);
            const uint64_t take = std::min(blk, sz - k * blk);
            if (!d.at(rfs + at + k * blk, b.data(), static_cast<size_t>(take))) return false;
            if (!tick(take)) return false;
            if (k * 32 + 32 > table.size() || sha256_of(b) != hex(&table[static_cast<size_t>(k * 32)], 32)) return false;
          }
          return true;
        };
        if (!got) {
          add(L + " RomFS levels", false);
        } else {
          const bool a = level(master, n.l1, n.s1, n.b1);
          add(L + " RomFS level 1", a);
          const bool b = !stop && level(l1, n.l2, n.s2, n.b2);
          if (!stop) add(L + " RomFS level 2", b);
          const bool c = !stop && level(l2, n.l3, n.s3, n.b3);
          if (!stop) add(L + " RomFS level 3 (every file)", c);
        }
      }
    }
  }
  if (stop) {
    if (cancelled) *cancelled = true;
    return false;
  }
  return std::all_of(checks->begin(), checks->end(), [](const Check& c) { return c.ok; });
}

namespace {
// Judge each disc clue by the dump's file at its path (any depth), as a disc image's top folder is looked at.
bool find_in_dump(const std::string& path, const SourceRules& rules, Found* out, std::string* refused) {
  const std::string lp = lower(path);
  const auto ends = [&](const char* e) { return lp.size() >= std::strlen(e) && lp.compare(lp.size() - std::strlen(e), std::strlen(e), e) == 0; };
  if (!ends(".3ds") && !ends(".cci") && !ends(".cxi") && !ends(".cia")) return false;
  Dump dump;
  std::string err;
  if (!dump.open(path, &err)) {
    if (dump.encrypted()) *refused = kEncryptedMessage;
    out->detail = "  " + path + ": " + err + "\n";
    return false;
  }
  bool found = false;
  for (const Clue& c : rules.clues) {
    if (c.kind != Clue::kDisc) continue;
    const Dump::File* f = dump.find(c.path);
    if (!f || f->size > c.limit) continue;
    std::vector<uint8_t> b(static_cast<size_t>(f->size));
    if (!dump.read(*f, 0, b.size(), b.data())) continue;
    const Identity id = c.judge(b);
    if (id.game.empty()) {
      if (!id.why.empty()) out->detail += "  " + id.why + "\n";
      continue;
    }
    if (found && id.rank <= out->rank) continue;
    found = true;
    out->kind = Found::kDisc, out->game = id.game, out->version = id.version.empty() ? dump.info().version : id.version, out->rank = id.rank;
    out->path = path, out->on_disk = true, out->label = dump.info().title;
    out->detail += dump.notes().empty() ? "" : "  " + dump.notes();
    out->detail += "  a " + dump.info().kind + " (" + dump.info().product + ", " + dump.info().region + ")\n";
  }
  return found;
}
}  // namespace

void register_ds_dump(SourceRules& rules) {
  rules.readers.push_back(find_in_dump);
  for (const char* e : {".3ds", ".cci", ".cxi", ".cia"})
    if (std::find(rules.reader_extensions.begin(), rules.reader_extensions.end(), e) == rules.reader_extensions.end())
      rules.reader_extensions.push_back(e);
}

}  // namespace rekit::ds
