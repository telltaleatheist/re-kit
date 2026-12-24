// The 3DS module (rekit/ds_dump.h): small made-up dumps the test builds (a cartridge image, a CXI and a CIA holding one
// NCCH of invented bytes), read, verified and walked as a source; encrypted ones, damaged ones, and what is no dump. Nothing
// of a real game is used or committed.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#if REKIT_HAVE_LIBARCHIVE
#include "archive_maker.h"
#endif
#include "rekit/ds_dump.h"
#include "rekit/hash.h"
#include "rekit/sources.h"

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

namespace {

void put(Bytes& b, size_t at, uint64_t v, int n, bool big = false) {
  if (b.size() < at + n) b.resize(at + n);
  for (int i = 0; i < n; ++i) b[at + (big ? n - 1 - i : i)] = static_cast<uint8_t>(v >> (8 * i));
}
void pad_to(Bytes& b, size_t n) {
  if (b.size() < n) b.resize(n);
}
void pad_align(Bytes& b, size_t a) { b.resize((b.size() + a - 1) / a * a); }
Bytes sha(const Bytes& b) {
  rekit::Sha256 h;
  h.add(b.data(), b.size());
  const std::string x = h.hex();
  Bytes out;
  for (size_t i = 0; i < 64; i += 2) out.push_back(static_cast<uint8_t>(std::stoi(x.substr(i, 2), nullptr, 16)));
  return out;
}
void set(Bytes& b, size_t at, const Bytes& v) {
  pad_to(b, at + v.size());
  std::copy(v.begin(), v.end(), b.begin() + static_cast<long>(at));
}
Bytes str(const std::string& s) { return Bytes(s.begin(), s.end()); }
Bytes blocks_hashes(const Bytes& data, size_t blk) {
  Bytes out;
  for (size_t at = 0; at < data.size(); at += blk) {
    Bytes b(data.begin() + static_cast<long>(at), data.begin() + static_cast<long>(std::min(data.size(), at + blk)));
    b.resize(blk);
    const Bytes h = sha(b);
    out.insert(out.end(), h.begin(), h.end());
  }
  return out;
}

// What the made-up game holds.
const std::string kPlain = "HEADER:" + [] { std::string s; for (int i = 0; i < 40; ++i) s += "abcd"; return s; }() + "-TAIL";
const char* kBlzHex =
    "480045414445523a019001f0c001f001f001f001f001f001f001f0617f6263642d5441494c002e0000087e000000";  // kPlain, BLZ-packed

Bytes unhex(const std::string& h) {
  Bytes out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) out.push_back(static_cast<uint8_t>(std::stoi(h.substr(i, 2), nullptr, 16)));
  return out;
}

struct Spec {
  bool packed = false;            // .code held BLZ-packed
  bool no_crypto = true;          // the header's flag
  bool scramble = false;          // the sections' bytes made unreadable, the header's hashes left as they were
  std::vector<std::pair<std::string, std::string>> romfs = {{"a.txt", "alpha"}, {"dir/b.bin", "bravo-bytes"}};
  std::string product = "CTR-P-TEST";
  uint16_t remaster = 3;
  char sep = '/';           // between a RomFS name's folders (a name may then hold a '/')
  bool huge_dat = false;    // a RomFS file placed at an offset near 2^64
  bool huge_level = false;  // an IVFC level claiming a size near 2^64
};

// A RomFS: IVFC (every level 512-byte blocks) over a file tree. `names` are UTF-8 paths; folders are made as needed.
Bytes make_romfs(const std::vector<std::pair<std::string, std::string>>& files, char sep = '/', bool huge_dat = false, bool huge_level = false) {
  auto u16 = [](const std::string& s) {
    Bytes o;
    for (size_t i = 0; i < s.size();) {
      uint32_t c = static_cast<uint8_t>(s[i]);
      int n = 1;
      if (c >= 0xF0) c &= 7, n = 4; else if (c >= 0xE0) c &= 15, n = 3; else if (c >= 0xC0) c &= 31, n = 2;
      for (int k = 1; k < n; ++k) c = c << 6 | (static_cast<uint8_t>(s[i + k]) & 63);
      i += n;
      auto w = [&](uint32_t v) { o.push_back(v & 255), o.push_back(v >> 8); };
      if (c >= 0x10000) c -= 0x10000, w(0xD800 + (c >> 10)), w(0xDC00 + (c & 0x3FF));
      else w(c);
    }
    return o;
  };
  std::vector<std::string> dirs = {""};
  Bytes dmeta, fmeta, fdata;
  std::vector<uint32_t> dir_off = {0};
  auto dir_entry = [&](uint32_t parent, const std::string& name) {
    const uint32_t at = static_cast<uint32_t>(dmeta.size());
    const Bytes n = u16(name);
    put(dmeta, at, parent, 4), put(dmeta, at + 4, 0xFFFFFFFF, 4), put(dmeta, at + 8, 0xFFFFFFFF, 4), put(dmeta, at + 12, 0xFFFFFFFF, 4);
    put(dmeta, at + 16, 0xFFFFFFFF, 4), put(dmeta, at + 20, n.size(), 4), set(dmeta, at + 24, n);
    pad_align(dmeta, 4);
    return at;
  };
  dir_entry(0, "");
  for (const auto& f : files) {
    uint32_t parent = 0;
    std::string rest = f.first, soFar;
    for (size_t slash; (slash = rest.find(sep)) != std::string::npos;) {
      const std::string part = rest.substr(0, slash);
      rest = rest.substr(slash + 1);
      soFar += part + "/";
      size_t i = 0;
      for (; i < dirs.size(); ++i)
        if (dirs[i] == soFar) break;
      if (i == dirs.size()) dirs.push_back(soFar), dir_off.push_back(dir_entry(parent, part));
      parent = dir_off[i];
    }
    const uint32_t at = static_cast<uint32_t>(fmeta.size());
    const Bytes n = u16(rest);
    put(fmeta, at, parent, 4), put(fmeta, at + 4, 0xFFFFFFFF, 4), put(fmeta, at + 8, huge_dat ? 0 - static_cast<uint64_t>(f.second.size()) : fdata.size(), 8), put(fmeta, at + 16, f.second.size(), 8);
    put(fmeta, at + 24, 0xFFFFFFFF, 4), put(fmeta, at + 28, n.size(), 4), set(fmeta, at + 32, n);
    pad_align(fmeta, 4);
    fdata.insert(fdata.end(), f.second.begin(), f.second.end());
    pad_align(fdata, 16);
  }
  Bytes l3(0x28, 0);
  put(l3, 0, 0x28, 4);
  put(l3, 4, 0x28, 4), put(l3, 8, 0, 4);                       // dir hash table: none
  put(l3, 12, 0x28, 4), put(l3, 16, dmeta.size(), 4);          // dir meta
  const size_t fh = (0x28 + dmeta.size() + 3) / 4 * 4;
  put(l3, 20, fh, 4), put(l3, 24, 0, 4);                       // file hash table: none
  put(l3, 28, fh, 4), put(l3, 32, fmeta.size(), 4);            // file meta
  set(l3, 0x28, dmeta);
  pad_to(l3, fh);
  l3.resize(fh);
  l3.insert(l3.end(), fmeta.begin(), fmeta.end());
  pad_align(l3, 16);
  put(l3, 36, l3.size(), 4);
  l3.insert(l3.end(), fdata.begin(), fdata.end());
  // IVFC: level 3 is the tree; level 2 holds its block hashes, level 1 level 2's, the master level 1's.
  const Bytes l2 = blocks_hashes(l3, 512), l1 = blocks_hashes(l2, 512), master = blocks_hashes(l1, 512);
  Bytes r(0x200, 0);
  set(r, 0, str("IVFC"));
  put(r, 4, 0x10000, 4), put(r, 8, master.size(), 4);
  const uint64_t sizes[3] = {l1.size(), l2.size(), l3.size()};
  for (int k = 0; k < 3; ++k) put(r, 0x0C + k * 0x18 + 8, sizes[k], 8), put(r, 0x0C + k * 0x18 + 16, 9, 4);
  if (huge_level) put(r, 0x0C + 0 * 0x18 + 8, 0xFFFFFFFFFFFFFE00ull, 8);
  set(r, 0x60, master);
  pad_align(r, 512);
  r.insert(r.end(), l3.begin(), l3.end());   // level 3 first, as the format lays it out
  pad_align(r, 512);
  r.insert(r.end(), l1.begin(), l1.end());
  pad_align(r, 512);
  r.insert(r.end(), l2.begin(), l2.end());
  pad_align(r, 512);
  return r;
}

// One NCCH of the made-up game.
Bytes make_ncch(const Spec& s) {
  Bytes exh(0x400, 0);
  set(exh, 0, str("TESTGAME"));
  exh[0x0D] = s.packed ? 1 : 0;
  put(exh, 0x0E, s.remaster, 2);
  const Bytes code = s.packed ? unhex(kBlzHex) : str(kPlain);
  Bytes icon(0x700, 0);
  set(icon, 0, str("SMDH"));
  const std::string title = "Test Game";
  for (size_t i = 0; i < title.size(); ++i) icon[8 + 0x200 + 0x80 + i * 2] = static_cast<uint8_t>(title[i]);
  const Bytes banner = str("banner-bytes");
  Bytes efs(0x200, 0);
  size_t at = 0;
  Bytes body;
  const std::pair<const char*, const Bytes*> ents[3] = {{".code", &code}, {"banner", &banner}, {"icon", &icon}};
  for (int k = 0; k < 3; ++k) {
    set(efs, k * 16, str(ents[k].first));
    put(efs, k * 16 + 8, body.size(), 4), put(efs, k * 16 + 12, ents[k].second->size(), 4);
    const Bytes h = sha(*ents[k].second);
    set(efs, 0xC0 + (9 - k) * 0x20, h);
    body.insert(body.end(), ents[k].second->begin(), ents[k].second->end());
    pad_align(body, 0x200);
  }
  (void)at;
  Bytes exefs = efs;
  exefs.insert(exefs.end(), body.begin(), body.end());
  Bytes romfs = make_romfs(s.romfs, s.sep, s.huge_dat, s.huge_level);

  Bytes n(0x200, 0);
  set(n, 0x100, str("NCCH"));
  set(n, 0x150, str(s.product));
  put(n, 0x118, 0x0004000000FF1200ull, 8);
  n[0x188 + 7] = s.no_crypto ? 4 : 0;
  put(n, 0x180, 0x400, 4);
  set(n, 0x160, sha(exh));
  const size_t exefs_at = 0x600, romfs_at = (exefs_at + exefs.size() + 0x1FF) / 0x200 * 0x200;
  put(n, 0x1A0, exefs_at / 0x200, 4), put(n, 0x1A4, exefs.size() / 0x200, 4), put(n, 0x1A8, 1, 4);
  set(n, 0x1C0, sha(Bytes(exefs.begin(), exefs.begin() + 0x200)));
  put(n, 0x1B0, romfs_at / 0x200, 4), put(n, 0x1B4, romfs.size() / 0x200, 4), put(n, 0x1B8, 1, 4);
  set(n, 0x1E0, sha(Bytes(romfs.begin(), romfs.begin() + 0x200)));
  Bytes out = n;
  out.insert(out.end(), exh.begin(), exh.end());
  pad_to(out, exefs_at);
  if (s.scramble) {  // the same bytes the header hashes, made unreadable: what an encrypted dump looks like from outside
    for (size_t i = 0x200; i < out.size(); ++i) out[i] ^= static_cast<uint8_t>(0x5A + i);
    for (uint8_t& c : exefs) c ^= 0x5A;
    for (uint8_t& c : romfs) c ^= 0x3C;
  }
  out.insert(out.end(), exefs.begin(), exefs.end());
  pad_to(out, romfs_at);
  out.insert(out.end(), romfs.begin(), romfs.end());
  return out;
}

Bytes make_ncsd(const Bytes& ncch) {
  Bytes b(0x200, 0);
  set(b, 0x100, str("NCSD"));
  put(b, 0x108, 0x0004000000FF1200ull, 8);
  put(b, 0x120, 4, 4), put(b, 0x124, ncch.size() / 0x200, 4);  // partition 0 at 0x800
  pad_to(b, 0x800);
  b.insert(b.end(), ncch.begin(), ncch.end());
  return b;
}

Bytes make_cia(const Bytes& ncch) {
  Bytes tmd(4 + 0x13C + 0xC4 + 64 * 0x24 + 0x30, 0);
  put(tmd, 0, 0x10004, 4, true);
  const size_t h = 4 + 0x13C;
  put(tmd, h + 0x4C, 0x0004000000FF1200ull, 8, true), put(tmd, h + 0x9C, 3 << 10 | 2 << 4 | 1, 2, true), put(tmd, h + 0x9E, 1, 2, true);
  const size_t rec = h + 0xC4 + 64 * 0x24;
  put(tmd, rec, 0x100, 4, true), put(tmd, rec + 4, 0, 2, true), put(tmd, rec + 6, 0, 2, true), put(tmd, rec + 8, ncch.size(), 8, true);
  set(tmd, rec + 16, sha(ncch));
  Bytes b(0x20, 0);
  put(b, 0, 0x2020, 4), put(b, 16, tmd.size(), 4), put(b, 24, ncch.size(), 8);
  pad_to(b, 0x2040);
  b.insert(b.end(), tmd.begin(), tmd.end());
  pad_align(b, 0x40);
  b.insert(b.end(), ncch.begin(), ncch.end());
  return b;
}

std::string write(const Bytes& b, const std::string& name) {
  const fs::path p = fs::path(REKIT_TEST_TMP) / name;
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
  return p.string();
}

std::string text(rekit::ds::Dump& d, const char* path) {
  const rekit::ds::Dump::File* f = d.find(path);
  if (!f) return "<none>";
  std::string s(static_cast<size_t>(f->size), '\0');
  if (!d.read(*f, 0, s.size(), reinterpret_cast<uint8_t*>(s.data()))) return "<unreadable>";
  return s;
}

bool all_ok(const std::vector<rekit::ds::Check>& c) {
  for (const auto& x : c)
    if (!x.ok) return false;
  return !c.empty();
}
std::string bad(const std::vector<rekit::ds::Check>& c) {
  std::string s;
  for (const auto& x : c)
    if (!x.ok) s += x.what + "; ";
  return s;
}

}  // namespace

TEST(ds_dump_cartridge_lists_the_exefs_and_the_romfs_tree) {
  rekit::ds::Dump d;
  std::string err;
  EXPECT(d.open(write(make_ncsd(make_ncch(Spec())), "ds_cart.3ds"), &err));
  EXPECT(d.info().kind == "3DS cartridge image");
  EXPECT(d.info().product == "CTR-P-TEST");
  EXPECT(d.info().program_id == 0x0004000000FF1200ull);
  EXPECT(d.info().version == "remaster version 3");
  EXPECT(d.info().title == "Test Game");
  EXPECT(text(d, "exefs/code.bin") == kPlain);
  EXPECT(text(d, "exefs/banner") == "banner-bytes");
  EXPECT(text(d, "romfs/a.txt") == "alpha");
  EXPECT(text(d, "ROMFS/Dir/B.bin") == "bravo-bytes");  // any case
  EXPECT(d.files().size() == 5);
  const auto* a = d.find("romfs/a.txt");
  uint8_t b[8];
  EXPECT(a && !d.read(*a, 3, 4, b));  // past the file's end
}

TEST(ds_dump_region_comes_from_the_product_codes_last_letter) {
  for (const auto& r : std::vector<std::pair<const char*, const char*>>{{"CTR-P-BZLE", "USA"}, {"CTR-P-BZLP", "Europe"}, {"CTR-P-BZLJ", "Japan"}, {"CTR-P-BZLQ", "unknown"}}) {
    Spec s;
    s.product = r.first;
    rekit::ds::Dump d;
    std::string err;
    EXPECT(d.open(write(make_ncsd(make_ncch(s)), "ds_region.3ds"), &err));
    EXPECT(d.info().region == r.second);
  }
}

TEST(ds_dump_unpacks_a_packed_code_section) {
  Spec s;
  s.packed = true;
  rekit::ds::Dump d;
  std::string err;
  EXPECT(d.open(write(make_ncsd(make_ncch(s)), "ds_packed.3ds"), &err));
  const auto* f = d.find("exefs/code.bin");
  EXPECT(f && f->size == kPlain.size());
  EXPECT(text(d, "exefs/code.bin") == kPlain);
  std::vector<rekit::ds::Check> c;
  EXPECT(d.verify(&c));
}

TEST(ds_dump_reads_a_cxi_and_a_cia) {
  const Bytes ncch = make_ncch(Spec());
  rekit::ds::Dump x;
  std::string err;
  EXPECT(x.open(write(ncch, "ds_one.cxi"), &err));
  EXPECT(x.info().kind == "3DS CXI" && text(x, "romfs/a.txt") == "alpha");
  rekit::ds::Dump c;
  EXPECT(c.open(write(make_cia(ncch), "ds_one.cia"), &err));
  EXPECT(c.info().kind == "3DS CIA");
  EXPECT(c.info().version == "3.2.1");
  EXPECT(text(c, "exefs/code.bin") == kPlain && text(c, "romfs/dir/b.bin") == "bravo-bytes");
  std::vector<rekit::ds::Check> checks;
  EXPECT(c.verify(&checks));
  bool saw = false;
  for (const auto& k : checks) saw |= k.what.find("title metadata") != std::string::npos;
  EXPECT(saw);
}

TEST(ds_dump_verify_names_every_hash_it_checked) {
  rekit::ds::Dump d;
  std::string err;
  EXPECT(d.open(write(make_ncsd(make_ncch(Spec())), "ds_verify.3ds"), &err));
  std::vector<rekit::ds::Check> c;
  EXPECT(d.verify(&c));
  EXPECT(all_ok(c));
  const char* want[] = {"exheader", "ExeFS header", "ExeFS .code", "ExeFS banner", "ExeFS icon", "RomFS header", "RomFS level 1", "RomFS level 2",
                        "RomFS level 3"};
  for (const char* w : want) {
    bool saw = false;
    for (const auto& k : c) saw |= k.what.find(w) != std::string::npos;
    EXPECT(saw);
  }
}

TEST(ds_dump_a_clear_nocrypto_flag_on_plaintext_is_accepted) {
  for (bool flag : {false, true}) {
    Spec s;
    s.no_crypto = flag;
    rekit::ds::Dump d;
    std::string err;
    EXPECT(d.open(write(make_ncsd(make_ncch(s)), "ds_flag.3ds"), &err));
    EXPECT(!d.encrypted());
    EXPECT(d.info().no_crypto_flag == flag);  // reported, not decided on
  }
}

TEST(ds_dump_encrypted_by_content_is_refused_with_the_console_message) {
  for (bool flag : {false, true}) {  // the flag claims nothing either way
    Spec s;
    s.scramble = true;
    s.no_crypto = flag;
    rekit::ds::Dump d;
    std::string err;
    EXPECT(!d.open(write(make_ncsd(make_ncch(s)), "ds_enc.3ds"), &err));
    EXPECT(d.encrypted());
    EXPECT(err == rekit::ds::kEncryptedMessage);
    EXPECT(err.find("GodMode9") != std::string::npos);
    EXPECT(d.files().empty());
  }
}

TEST(ds_dump_damage_to_one_section_is_not_called_encryption) {
  Bytes img = make_ncsd(make_ncch(Spec()));
  // Flip a byte of a RomFS file's data: the exheader and ExeFS still match, so it opens, and verify names the level.
  size_t at = 0;
  for (size_t i = img.size() - 1; i > 8; --i)
    if (std::memcmp(&img[i - 8], "bravo-by", 8) == 0) { at = i - 4; break; }
  EXPECT(at != 0);
  img[at] ^= 0xFF;
  rekit::ds::Dump d;
  std::string err;
  EXPECT(d.open(write(img, "ds_damage.3ds"), &err));
  EXPECT(!d.encrypted());
  std::vector<rekit::ds::Check> c;
  EXPECT(!d.verify(&c));
  EXPECT(bad(c) == "partition 0 RomFS level 3 (every file); ");
  // And one byte of .code: the ExeFS header matches but that file's hash does not.
  Bytes img2 = make_ncsd(make_ncch(Spec()));
  for (size_t i = 0; i + 6 < img2.size(); ++i)
    if (std::memcmp(&img2[i], "HEADER", 6) == 0) { img2[i + 2] ^= 1; break; }
  rekit::ds::Dump d2;
  EXPECT(d2.open(write(img2, "ds_damage2.3ds"), &err));
  EXPECT(!d2.verify(&c));
  EXPECT(bad(c) == "partition 0 ExeFS .code; ");
}

TEST(ds_dump_what_is_no_dump_or_cut_short_is_refused_plainly) {
  rekit::ds::Dump d;
  std::string err;
  EXPECT(!d.open(write(Bytes(4096, 0x41), "ds_junk.3ds"), &err));
  EXPECT(!d.encrypted());
  EXPECT(!err.empty());
  EXPECT(!d.open(write(Bytes(10, 1), "ds_tiny.3ds"), &err));
  EXPECT(!d.open((fs::path(REKIT_TEST_TMP) / "ds_missing.3ds").string(), &err));
  Bytes cut = make_ncsd(make_ncch(Spec()));
  cut.resize(cut.size() - 0x400);
  EXPECT(!d.open(write(cut, "ds_cut.3ds"), &err));
  EXPECT(err.find("cut short") != std::string::npos);
  // An NCSD whose NCCH header is gone: not called encrypted, since that header never is.
  Bytes nohead = make_ncsd(make_ncch(Spec()));
  std::memset(&nohead[0x800 + 0x100], 0, 4);
  EXPECT(!d.open(write(nohead, "ds_nohead.3ds"), &err));
  EXPECT(!d.encrypted());
  EXPECT(err.find("never encrypted") != std::string::npos);
}

TEST(ds_dump_romfs_names_outside_ascii_keep_their_letters) {
  Spec s;
  s.romfs = {{"caf\xC3\xA9/\xF0\x9F\x97\xA1.txt", "sword"}, {"\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88", "kana"}};
  rekit::ds::Dump d;
  std::string err;
  EXPECT(d.open(write(make_ncsd(make_ncch(s)), "ds_names.3ds"), &err));
  EXPECT(text(d, "romfs/caf\xC3\xA9/\xF0\x9F\x97\xA1.txt") == "sword");
  EXPECT(text(d, "romfs/\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88") == "kana");
}

namespace {
rekit::SourceRules clue_rules(bool with_reader) {
  rekit::SourceRules r;
  rekit::Clue c;
  c.kind = rekit::Clue::kDisc;
  c.path = "exefs/code.bin";
  c.judge = [](const Bytes& b) {
    rekit::Identity id;
    if (std::string(b.begin(), b.end()) == kPlain) id.game = "testgame", id.rank = 1;
    else id.why = "not the game";
    return id;
  };
  r.clues.push_back(c);
  if (with_reader) rekit::ds::register_ds_dump(r);
  return r;
}
}  // namespace

TEST(ds_dump_the_source_walk_finds_a_game_only_through_the_registered_reader) {
  const std::string cart = write(make_ncsd(make_ncch(Spec())), "ds_walk.3ds");
  const rekit::Found none = rekit::find_source(cart, clue_rules(false));
  EXPECT(none.kind == rekit::Found::kNothing);
  const rekit::Found f = rekit::find_source(cart, clue_rules(true));
  EXPECT(f.kind == rekit::Found::kDisc && f.game == "testgame" && f.on_disk);
  EXPECT(f.version == "remaster version 3");
  EXPECT(f.path == cart);
  const rekit::Found cia = rekit::find_source(write(make_cia(make_ncch(Spec())), "ds_walk.cia"), clue_rules(true));
  EXPECT(cia.kind == rekit::Found::kDisc && cia.game == "testgame");
}

TEST(ds_dump_the_source_walk_hands_back_the_console_message_for_an_encrypted_dump) {
  Spec s;
  s.scramble = true;
  const rekit::Found f = rekit::find_source(write(make_ncsd(make_ncch(s)), "ds_walk_enc.3ds"), clue_rules(true));
  EXPECT(f.kind == rekit::Found::kNothing);
  EXPECT(f.refused == rekit::ds::kEncryptedMessage);
  const rekit::Found ok = rekit::find_source(write(make_ncsd(make_ncch(Spec())), "ds_walk_ok.3ds"), clue_rules(true));
  EXPECT(ok.refused.empty());
  // A game whose clue is not in the dump finds nothing and says nothing to the player.
  Spec other;
  other.packed = true;
  const rekit::Found packed = rekit::find_source(write(make_ncsd(make_ncch(other)), "ds_walk_packed.3ds"), clue_rules(true));
  EXPECT(packed.kind == rekit::Found::kDisc);  // .code unpacks to the same bytes
}

TEST(ds_dump_unsafe_romfs_names_are_left_out_not_made_into_paths) {
  Spec s;
  s.sep = '>';
  const std::string nul("nul\0name", 8);
  s.romfs = {{"ok.txt", "fine"},        {"..", "x1"},        {".", "x2"},          {"a/b", "x3"},      {"back\\slash", "x4"},
             {"c:drive", "x5"},         {nul, "x6"},         {"ctl\x01z", "x7"},  {"dots.", "x8"},    {"..>inside.txt", "x9"},
             {"fine>deep.txt", "x10"}, {"CON.txt", "x11"},  {"com1", "x12"},       {"nul >x.txt", "x13"}};
  rekit::ds::Dump d;
  std::string err;
  EXPECT(d.open(write(make_ncsd(make_ncch(s)), "ds_unsafe.3ds"), &err));
  std::vector<std::string> romfs;
  for (const auto& f : d.files()) {
    if (f.path.rfind("romfs/", 0) == 0) romfs.push_back(f.path);
    size_t from = 0;  // no component of any path is empty, "." or ".."
    for (size_t at; from <= f.path.size(); from = at + 1) {
      at = f.path.find('/', from);
      if (at == std::string::npos) at = f.path.size();
      const std::string part = f.path.substr(from, at - from);
      EXPECT(!part.empty() && part != "." && part != "..");
      if (at == f.path.size()) break;
    }
    EXPECT(f.path.find('\\') == std::string::npos && f.path.find(':') == std::string::npos && f.path.find('\0') == std::string::npos);
  }
  EXPECT(romfs.size() == 2);
  EXPECT(text(d, "romfs/ok.txt") == "fine" && text(d, "romfs/fine/deep.txt") == "x10");
  EXPECT(d.notes().find("left out") != std::string::npos);
}

TEST(ds_dump_a_huge_offset_or_size_in_an_untrusted_dump_is_refused_without_a_crash) {
  Spec a;
  a.huge_dat = true;  // each file placed so that offset + size wraps past 2^64: left out
  rekit::ds::Dump d;
  std::string err;
  EXPECT(d.open(write(make_ncsd(make_ncch(a)), "ds_hugedat.3ds"), &err));
  EXPECT(d.find("romfs/a.txt") == nullptr && d.find("romfs/dir/b.bin") == nullptr);
  EXPECT(d.find("exefs/code.bin") != nullptr);
  Spec b;
  b.huge_level = true;  // an IVFC level whose size wraps the layout past 2^64: the RomFS is not trusted, the rest still reads
  EXPECT(d.open(write(make_ncsd(make_ncch(b)), "ds_hugelevel.3ds"), &err));
  EXPECT(!d.encrypted());
  EXPECT(d.find("romfs/a.txt") == nullptr);
  EXPECT(text(d, "exefs/code.bin") == kPlain);
  std::vector<rekit::ds::Check> c;
  EXPECT(!d.verify(&c));
  EXPECT(bad(c) == "partition 0 RomFS header; ");
  // The reads themselves: an offset that would wrap is refused.
  const auto* f = d.find("exefs/banner");
  uint8_t one;
  EXPECT(f && !d.read(*f, 0xFFFFFFFFFFFFFFFFull, 1, &one));
}

// ---- made-up CIA containers: every wrap and size check of the CIA path ------------------------------------------------
//
// A CIA is a header (0x2020 bytes), certificates, a ticket, the title metadata and the contents. Each case below changes
// one field of a good CIA so that exactly one check has to refuse it, with the sizes chosen to wrap a sum in 64 bits where
// the check subtracts to keep it from wrapping.
namespace {
constexpr size_t kTmdAt = 0x2040;                            // make_cia's title metadata
constexpr size_t kTmdH = 4 + 0x13C;                          // its fixed part (signature type 0x10004)
constexpr size_t kTmdCount = kTmdAt + kTmdH + 0x9E;          // the number of content records, big endian
constexpr size_t kTmdRec = kTmdAt + kTmdH + 0xC4 + 64 * 0x24;  // the first content record

struct CiaCase {
  const char* name;
  const char* wants;  // the plain words the refusal has to contain
  bool encrypted;     // true: refused as an encrypted dump
  void (*change)(Bytes&);
};

const CiaCase kCiaCases[] = {
    {"content size past the file", "cut short", false, [](Bytes& b) { put(b, 24, b.size(), 8); }},
    {"content size that wraps 64 bits", "cut short", false, [](Bytes& b) { put(b, 24, 0xFFFFFFFFFFFFFFFFull, 8); }},
    {"certificate size that puts the metadata past the file", "cut short", false, [](Bytes& b) { put(b, 8, 0xFFFFFFF0u, 4); }},
    {"ticket size that puts the metadata past the file", "cut short", false, [](Bytes& b) { put(b, 12, 0xFFFFFFF0u, 4); }},
    {"metadata size past the file", "cut short", false, [](Bytes& b) { put(b, 16, 0xFFFFFFFFu, 4); }},
    {"metadata too small to hold its header", "title metadata cannot be read", false, [](Bytes& b) { put(b, 16, 0x1FF, 4); }},
    {"metadata with an unknown signature type", "unknown signature type", false, [](Bytes& b) { put(b, kTmdAt, 0x10006, 4, true); }},
    {"no content records", "title metadata is damaged", false, [](Bytes& b) { put(b, kTmdCount, 0, 2, true); }},
    {"more content records than the metadata holds", "title metadata is damaged", false, [](Bytes& b) { put(b, kTmdCount, 0xFFFF, 2, true); }},
    {"one more content record than the metadata holds", "title metadata is damaged", false, [](Bytes& b) { put(b, kTmdCount, 2, 2, true); }},
    {"a content record that runs past the file", "cut short", false, [](Bytes& b) { put(b, kTmdRec + 8, b.size(), 8, true); }},
    {"a content record whose size wraps 64 bits", "cut short", false, [](Bytes& b) { put(b, kTmdRec + 8, 0xFFFFFFFFFFFFFFF0ull, 8, true); }},
    {"no main content (index 0 missing)", "no main content", false, [](Bytes& b) { put(b, kTmdRec + 4, 1, 2, true); }},
    {"a main content with no NCCH header", "not a 3DS game or the file is damaged", false, [](Bytes& b) { put(b, b.size() - make_ncch(Spec()).size() + 0x100, 0, 4); }},
    {"an encrypted main content", "GodMode9", true,
     [](Bytes& b) { put(b, kTmdRec + 6, 1, 2, true), put(b, b.size() - make_ncch(Spec()).size() + 0x100, 0, 4); }},
    {"a header that is not a CIA's", "not a 3DS game image", false, [](Bytes& b) { put(b, 0, 0x2021, 4); }},
};
}  // namespace

TEST(ds_dump_a_made_up_cia_is_refused_at_every_wrap_and_size_check) {
  rekit::ds::Dump good;
  std::string err;
  EXPECT(good.open(write(make_cia(make_ncch(Spec())), "ds_cia_good.cia"), &err));  // the unchanged CIA reads
  for (const CiaCase& c : kCiaCases) {
    Bytes b = make_cia(make_ncch(Spec()));
    c.change(b);
    rekit::ds::Dump d;
    const bool opened = d.open(write(b, "ds_cia_case.cia"), &err);
    if (opened || d.encrypted() != c.encrypted || err.find(c.wants) == std::string::npos) std::printf("  CIA case \"%s\": opened %d, encrypted %d, said \"%s\"\n", c.name, opened, d.encrypted(), err.c_str());
    EXPECT(!opened);
    EXPECT(d.encrypted() == c.encrypted);
    EXPECT(err.find(c.wants) != std::string::npos);
    EXPECT(d.files().empty());
  }
}

// ---- a dump kept in a folder, or in an archive ----------------------------------------------------------------------------

namespace {
std::string folder(const std::string& name) {
  const fs::path d = fs::path(REKIT_TEST_TMP) / name;
  std::error_code ec;
  fs::remove_all(d, ec);
  fs::create_directories(d);
  return d.string();
}
void put_file(const fs::path& p, const Bytes& b) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}
// What an archive copy left in `dir` (the kit's own names).
int copies_left(const std::string& dir) {
  int n = 0;
  std::error_code ec;
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (e.path().filename().string().rfind("rekit-dump-", 0) == 0) ++n;
  return n;
}
std::string as_text(const Bytes& b) { return std::string(b.begin(), b.end()); }
}  // namespace

TEST(ds_dump_a_picked_folder_holding_a_dump_is_found_through_the_reader) {
  const std::string d = folder("ds_folder");
  put_file(fs::path(d) / "notes.txt", str("hello"));
  put_file(fs::path(d) / "Games" / "cart.3ds", make_ncsd(make_ncch(Spec())));
  const rekit::Found f = rekit::find_source(d, clue_rules(true));
  EXPECT(f.kind == rekit::Found::kDisc && f.game == "testgame" && f.on_disk);
  EXPECT(f.path == d);  // what was picked
  EXPECT(f.steps.size() == 1 && f.steps[0].kind == rekit::Step::kDump && f.steps[0].entry == "Games/cart.3ds");
  // No reader registered: the folder is walked as before and holds nothing.
  EXPECT(rekit::find_source(d, clue_rules(false)).kind == rekit::Found::kNothing);
  // A folder three levels down is not looked in; hidden folders and links are not either.
  const std::string deep = folder("ds_folder_deep");
  put_file(fs::path(deep) / "a" / "b" / "c" / "cart.3ds", make_ncsd(make_ncch(Spec())));
  put_file(fs::path(deep) / ".hidden" / "cart.3ds", make_ncsd(make_ncch(Spec())));
  EXPECT(rekit::find_source(deep, clue_rules(true)).kind == rekit::Found::kNothing);
  const std::string two = folder("ds_folder_two");
  put_file(fs::path(two) / "a" / "b" / "cart.cia", make_cia(make_ncch(Spec())));
  const rekit::Found g = rekit::find_source(two, clue_rules(true));
  EXPECT(g.kind == rekit::Found::kDisc && g.steps.size() == 1 && g.steps[0].entry == "a/b/cart.cia");
}

TEST(ds_dump_only_files_with_a_readers_ending_are_offered_to_the_readers) {
  const std::string d = folder("ds_folder_offer");
  put_file(fs::path(d) / "a.txt", str("one"));
  put_file(fs::path(d) / "sub" / "b.DAT", str("two"));
  put_file(fs::path(d) / "sub" / "c.3DS", str("not a dump"));
  rekit::SourceRules r = clue_rules(true);
  int offered = 0;
  r.readers.push_back([&](const std::string& p, const rekit::SourceRules&, rekit::Found*, std::string*) {
    ++offered;
    return p.empty();
  });
  rekit::find_source(d, r);
  EXPECT(offered == 1);  // only c.3DS
}

TEST(ds_dump_an_encrypted_dump_in_a_folder_gets_the_console_message) {
  Spec s;
  s.scramble = true;
  const std::string d = folder("ds_folder_enc");
  put_file(fs::path(d) / "cart.3ds", make_ncsd(make_ncch(s)));
  const rekit::Found f = rekit::find_source(d, clue_rules(true));
  EXPECT(f.kind == rekit::Found::kNothing && f.refused == rekit::ds::kEncryptedMessage);
  // A good dump beside it is found, and nothing is said.
  put_file(fs::path(d) / "good.3ds", make_ncsd(make_ncch(Spec())));
  const rekit::Found g = rekit::find_source(d, clue_rules(true));
  EXPECT(g.kind == rekit::Found::kDisc && g.refused.empty());
}

#if REKIT_HAVE_LIBARCHIVE
namespace {
rekit::SourceRules archive_rules(const std::string& tmp, bool with_reader = true) {
  rekit::SourceRules r = clue_rules(with_reader);
  r.temp_dir = tmp;
  return r;
}
}  // namespace

TEST(ds_dump_a_zip_holding_a_dump_is_found_and_the_temporary_copy_is_deleted) {
  const std::string tmp = folder("ds_zip_tmp");
  const std::string zip = temp_file("ds_in.zip", write_archive("zip", {{"readme.txt", "hi"}, {"carts/game.3ds", as_text(make_ncsd(make_ncch(Spec())))}}));
  rekit::Found f = rekit::find_source(zip, archive_rules(tmp));
  EXPECT(f.kind == rekit::Found::kDisc && f.game == "testgame" && !f.on_disk);
  EXPECT(f.path == zip);
  EXPECT(f.steps.size() == 1 && f.steps[0].kind == rekit::Step::kDump && f.steps[0].entry == "carts/game.3ds");
  EXPECT(f.version == "remaster version 3");
  EXPECT(f.detail.find("rekit-dump-") == std::string::npos);  // the log names the entry, not the copy
  EXPECT(f.unpacked && copies_left(tmp) == 1);  // kept with the find (BT-238; tests/test_unpacked.cpp)
  f = {};
  EXPECT(copies_left(tmp) == 0);
  // A CIA in a 7z, and a zip inside a zip.
  const std::string sz = temp_file("ds_in.7z", write_archive("7zip", {{"game.cia", as_text(make_cia(make_ncch(Spec())))}}));
  rekit::Found c = rekit::find_source(sz, archive_rules(tmp));
  EXPECT(c.kind == rekit::Found::kDisc && c.steps.size() == 1 && c.steps[0].entry == "game.cia");
  const std::string outer = temp_file("ds_outer.zip", write_archive("zip", {{"inner/pack.zip", write_archive("zip", {{"game.cxi", as_text(make_ncch(Spec()))}})}}));
  rekit::Found n = rekit::find_source(outer, archive_rules(tmp));
  EXPECT(n.kind == rekit::Found::kDisc && n.steps.size() == 2);
  if (n.steps.size() == 2) EXPECT(n.steps[0].kind == rekit::Step::kArchive && n.steps[0].entry == "inner/pack.zip" && n.steps[1].kind == rekit::Step::kDump && n.steps[1].entry == "game.cxi");
  c = {}, n = {};
  EXPECT(copies_left(tmp) == 0);
  // No reader registered: nothing found and nothing copied.
  EXPECT(rekit::find_source(zip, archive_rules(tmp, false)).kind == rekit::Found::kNothing);
  EXPECT(copies_left(tmp) == 0);
}

TEST(ds_dump_an_encrypted_dump_in_a_zip_gets_the_console_message_and_leaves_no_copy) {
  Spec s;
  s.scramble = true;
  const std::string tmp = folder("ds_zip_enc_tmp");
  const std::string zip = temp_file("ds_enc.zip", write_archive("zip", {{"game.3ds", as_text(make_ncsd(make_ncch(s)))}}));
  const rekit::Found f = rekit::find_source(zip, archive_rules(tmp));
  EXPECT(f.kind == rekit::Found::kNothing && f.refused == rekit::ds::kEncryptedMessage);
  EXPECT(copies_left(tmp) == 0);
  // Another entry that is fine wins, and nothing is said.
  const std::string both = temp_file("ds_both.zip", write_archive("zip", {{"a.3ds", as_text(make_ncsd(make_ncch(s)))}, {"b.3ds", as_text(make_ncsd(make_ncch(Spec())))}}));
  const rekit::Found g = rekit::find_source(both, archive_rules(tmp));
  EXPECT(g.kind == rekit::Found::kDisc && g.refused.empty() && g.steps.size() == 1 && g.steps[0].entry == "b.3ds");
}

TEST(ds_dump_a_name_already_taken_in_the_temporary_folder_is_never_written_to) {
  const std::string tmp = folder("ds_zip_taken_tmp");
  const std::string zip = temp_file("ds_taken.zip", write_archive("zip", {{"game.3ds", as_text(make_ncsd(make_ncch(Spec())))}}));
  const auto name = [&](uint64_t n) {
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(n));
    return (fs::path(tmp) / (std::string("rekit-dump-") + hex + ".3ds")).string();
  };
  const auto slurp = [](const std::string& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  // The first name the copy would take is already a file: it is kept as it is, and the next name is used.
  put_file(name(1), str("KEEP ME"));
  std::vector<uint64_t> names = {1, 2};
  size_t at = 0;
  rekit::SourceRules r = archive_rules(tmp);
  r.temp_random = [&] { return names[std::min(at++, names.size() - 1)]; };
  rekit::Found f = rekit::find_source(zip, r);
  EXPECT(f.kind == rekit::Found::kDisc);
  EXPECT(slurp(name(1)) == "KEEP ME");
  EXPECT(fs::exists(name(2)));  // the copy made under the second name, gone with the find
  f = {};
  EXPECT(!fs::exists(name(2)));
  // Every name is taken: nothing is written, the dump is not found, and the log says why.
  names = {1};
  at = 0;
  const rekit::Found g = rekit::find_source(zip, r);
  EXPECT(g.kind == rekit::Found::kNothing && g.detail.find("temporary file could not be made") != std::string::npos);
  EXPECT(slurp(name(1)) == "KEEP ME");
#if !defined(_WIN32)
  // A link left at the name (to a player's file) is not followed.
  const std::string victim = (fs::path(tmp) / "victim.txt").string();
  put_file(victim, str("PLAYER FILE"));
  fs::remove(name(3));
  fs::create_symlink(victim, name(3));
  names = {3, 4};
  at = 0;
  const rekit::Found h = rekit::find_source(zip, r);
  EXPECT(h.kind == rekit::Found::kDisc);
  EXPECT(slurp(victim) == "PLAYER FILE");
  EXPECT(fs::is_symlink(name(3)));
#endif
}

TEST(ds_dump_a_zip_is_not_opened_without_room_for_the_copy) {
  const std::string tmp = folder("ds_zip_room_tmp");
  const std::string zip = temp_file("ds_room.zip", write_archive("zip", {{"game.3ds", as_text(make_ncsd(make_ncch(Spec())))}}));
  rekit::SourceRules r = archive_rules(tmp);
  r.temp_margin = ~0ull / 2;  // more free space than any disk has
  const rekit::Found f = rekit::find_source(zip, r);
  EXPECT(f.kind == rekit::Found::kNothing);
  EXPECT(f.refused.find("free space") != std::string::npos && f.refused.find("game.3ds") != std::string::npos);
  EXPECT(copies_left(tmp) == 0);
  r.temp_margin = 0;
  EXPECT(rekit::find_source(zip, r).kind == rekit::Found::kDisc);
}
#endif
