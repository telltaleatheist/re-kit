// Zip (rekit/zip.h) from memory: what it reads, and what it refuses before anything is unpacked (BT-258).
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "rekit/zip.h"
#include "zip_maker.h"

namespace {
constexpr rekit::Zip::Limits kLimits{4, 1000};

// "" when it opens.
std::string refused(const std::string& bytes, rekit::Zip::Limits limits = kLimits) {
  rekit::Zip z;
  std::string why;
  return z.open_bytes(bytes, limits, &why) ? "" : why;
}
bool says(const std::string& why, const char* words) {
  if (why.find(words) != std::string::npos) return true;
  return std::printf("  it says \"%s\", not \"%s\"\n", why.c_str(), words), false;
}
// "abcabcabc..." 60 letters, raw deflate (Python's zlib, level 9, no header).
const std::string kDeflated("\x4b\x4c\x4a\x4e\x24\x17\x01\x00", 8);
}  // namespace

TEST(zip_reads_from_memory_what_it_reads_from_a_file) {
  std::string abc;
  for (int i = 0; i < 20; ++i) abc += "abc";
  std::vector<zip_maker::File> files = {{"page.json", "{}"}, {"a/b.css", ""}, {"abc.txt", kDeflated, 60, -1, 8}};
  std::string bytes = zip_maker::zip(files);
  // The crc is the unpacked text's, not the deflated bytes'.
  const uint32_t of_packed = rekit::zip_crc(reinterpret_cast<const uint8_t*>(kDeflated.data()), kDeflated.size());
  const uint32_t of_text = rekit::zip_crc(reinterpret_cast<const uint8_t*>(abc.data()), abc.size());
  for (size_t at; (at = bytes.find(zip_maker::le(of_packed, 4))) != std::string::npos;) bytes.replace(at, 4, zip_maker::le(of_text, 4));
  const std::string path = std::string(REKIT_TEST_TMP) + "/from-memory.zip";
  std::ofstream(path, std::ios::binary) << bytes;
  rekit::Zip from_file, from_memory;
  std::string why;
  EXPECT(from_file.open(path));
  EXPECT(from_memory.open_bytes(bytes, kLimits, &why));
  EXPECT(why == std::string());
  for (rekit::Zip* z : {&from_file, &from_memory}) {
    EXPECT(z->entries.size() == size_t{3});
    if (z->entries.size() != 3) return;
    std::vector<uint8_t> out;
    for (size_t i = 0; i < 3; ++i) {
      EXPECT(z->read(z->entries[i], &out, &why));
      EXPECT(z->entries[i].name == files[i].name);
      EXPECT(std::string(out.begin(), out.end()) == (i == 2 ? abc : files[i].data));
    }
  }
}

TEST(zip_in_memory_refuses_what_is_too_much_or_not_whole) {
  const std::string good = zip_maker::zip({{"a", "1"}, {"b", "2"}});
  EXPECT(refused(good) == std::string());
  // Too much, by what it says of itself.
  EXPECT(says(refused(zip_maker::zip({{"a", ""}, {"b", ""}, {"c", ""}, {"d", ""}, {"e", ""}})), "more than 4 files"));
  EXPECT(says(refused(zip_maker::zip({{"a", "", 600}, {"b", "", 401}})), "more than 1000 bytes"));
  EXPECT(refused(zip_maker::zip({{"a", "", 600}, {"b", "", 400}})) == std::string());
  EXPECT(says(refused(zip_maker::zip({{"a", "", 0xffffffffll}, {"b", "", 0xffffffffll}})), "bytes unpacked"));  // the sum doesn't wrap
  // Two of one name, on a system that takes both for the same too.
  EXPECT(says(refused(zip_maker::zip({{"a/page.css", "1"}, {"a/page.css", "2"}})), "twice"));
  EXPECT(says(refused(zip_maker::zip({{"a/page.css", "1"}, {"A/Page.css", "2"}})), "twice"));
  EXPECT(says(refused(zip_maker::zip({{"a\\b", "1"}, {"a/b", "2"}})), "twice"));
  EXPECT(says(refused(zip_maker::zip({{"folder/", ""}})), "a folder"));
  EXPECT(says(refused(zip_maker::zip({{"a", "1", -1, -1, 12}})), "deflate"));
  // Not whole.
  EXPECT(says(refused(""), "not a whole zip"));
  EXPECT(says(refused("PK"), "not a whole zip"));
  EXPECT(says(refused(zip_maker::zip({{"a", "1"}}, 2)), "not a whole zip"));      // it says one more than there is
  EXPECT(says(refused(zip_maker::zip({{"a", "1"}, {"b", "2"}}, 1)), "not a whole zip"));  // and one fewer
  EXPECT(says(refused("a program" + good), "not a whole zip"));
  for (size_t n = 0; n < good.size(); ++n)
    if (refused(good.substr(0, n)).empty()) EXPECT(n == good.size());
}

// Every byte of a small zip changed, one at a time: opened or refused, read or not, nothing it says is believed past its
// end. (A sanitizer sees a read outside.)
TEST(zip_in_memory_reads_nothing_past_its_end) {
  const std::string good = zip_maker::zip({{"a", "one"}, {"b", kDeflated, 60, -1, 8}});
  int opened = 0;
  for (size_t i = 0; i < good.size(); ++i)
    for (const int by : {1, 0x80, 0xff}) {
      std::string bad = good;
      bad[i] = static_cast<char>(bad[i] ^ by);
      rekit::Zip z;
      std::string why;
      if (!z.open_bytes(bad, kLimits, &why)) continue;
      ++opened;
      for (const auto& e : z.entries) {
        std::vector<uint8_t> out;
        if (z.read(e, &out, &why)) EXPECT(out.size() <= kLimits.bytes);
      }
    }
  EXPECT(opened > 0);
  // A table said to be nearly 4 GB: refused by where that would begin, on Windows too (its long is 32 bits).
  std::string table = zip_maker::zip({{"a", "1"}});
  table.replace(table.size() - 10, 4, zip_maker::le(0xfffffff0u, 4));
  EXPECT(says(refused(table), "not a whole zip"));
  rekit::Zip z;
  std::string why;
  EXPECT(z.open_bytes(zip_maker::zip({{"a", "1", 1, 0x7fffffff}, {"b", "2", -1, -1, 0, true}}), kLimits, &why));
  std::vector<uint8_t> out;
  EXPECT(!z.read(z.entries[0], &out, &why) && says(why, "cut short"));
  EXPECT(!z.read(z.entries[1], &out, &why) && says(why, "CRC"));
}
