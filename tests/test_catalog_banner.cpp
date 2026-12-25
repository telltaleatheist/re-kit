// "launcher.banner" in the games list (BT-247): what is read of it, and that a bad item is left out alone.
#include <string>
#include <vector>

#include "check.h"
#include "rekit/catalog.h"

namespace {
const std::string kSum(64, 'A');
std::string picture(const std::string& more = "") {
  return "{\"name\": \"wide\", \"file\": \"kites.png\", \"sha256\": \"" + kSum + "\"" + more + "}";
}
std::string item(const std::string& key, const std::string& rest = "") { return "{\"key\": \"" + key + "\", \"title\": \"Kites\"" + rest + "}"; }
std::string list(const std::string& banner) {
  return "{\"catalog\": 1, \"revision\": 9, \"homes\": [{\"key\": \"gh\", \"releases\": \"https://example.invalid/{repo}?per_page={count}\", \"order\": 1}], "
         "\"families\": [{\"key\": \"zephyr\", \"name\": \"Z\", \"order\": 1}], \"games\": [], \"launcher\": {\"latest\": {\"tag\": \"v3.0.0\", \"notes\": \"\", "
         "\"files\": [{\"name\": \"a.zip\", \"size\": 1, \"sha256\": \"" + std::string(64, 'c') + "\"}]}, \"banner\": " + banner + "}}";
}
struct Read {
  bool ok;
  rekit::Catalog c;
  std::vector<std::string> left_out;
};
Read read(const std::string& banner) {
  Read r;
  std::string why;
  r.ok = rekit::read_catalog(list(banner), &r.c, &why, &r.left_out);
  if (!r.ok) std::printf("  not read: %s\n", why.c_str());
  return r;
}
}  // namespace

TEST(catalog_reads_the_banner_items) {
  const Read r = read("[" + item("kites", ", \"words\": \"One line.\", \"link\": \"https://example.invalid/kites\", \"until\": \"2027-01-31\", \"pictures\": [" + picture() + "], \"later\": 1") +
                      ", " + item("news") + "]");
  EXPECT(r.ok && r.left_out.empty() && r.c.launcher_banner.size() == 2);
  if (r.c.launcher_banner.size() != 2) return;
  const rekit::LauncherBanner &b = r.c.launcher_banner[0], &plain = r.c.launcher_banner[1];
  EXPECT(b.key == "kites" && b.title == "Kites" && b.words == "One line." && b.link == "https://example.invalid/kites" && b.until == "2027-01-31");
  EXPECT(b.pictures.size() == 1 && b.pictures[0].name == "wide" && b.pictures[0].file == "kites.png" && b.pictures[0].sha256 == std::string(64, 'a'));
  EXPECT(plain.words.empty() && plain.link.empty() && plain.until.empty() && plain.pictures.empty());

  // The built-in list has none: nothing signed it.
  rekit::Catalog own;
  std::string why;
  EXPECT(rekit::read_catalog(list("[" + item("news") + "]"), &own, &why, nullptr) && own.launcher_banner.empty());
}

TEST(catalog_leaves_out_a_bad_banner_item_alone) {
  const std::string two = picture() + ", " + picture();
  const std::vector<std::string> bad = {
      "7", "{\"key\": \"kites\"}", "{\"title\": \"Kites\"}", item(""), item("Kites"), item("a/b"), item("../a"), item(std::string(41, 'a')),
      "{\"key\": \"kites\", \"title\": \"" + std::string(101, 'x') + "\"}", "{\"key\": \"kites\", \"title\": \"a\\nb\"}",
      item("kites", ", \"words\": 7"), item("kites", ", \"words\": \"" + std::string(301, 'x') + "\""),
      item("kites", ", \"link\": \"\""), item("kites", ", \"link\": 7"), item("kites", ", \"link\": null"),
      item("kites", ", \"link\": \"http://example.invalid/\""), item("kites", ", \"link\": \"HTTPS://example.invalid/\""), item("kites", ", \"link\": \"file:///etc/passwd\""),
      item("kites", ", \"link\": \"javascript:alert(1)\""), item("kites", ", \"link\": \"https://\""), item("kites", ", \"link\": \"https://user@example.invalid/\""),
      item("kites", ", \"link\": \"https://example.invalid/a b\""), item("kites", ", \"link\": \"https://example.invalid/a\\n--b\""), item("kites", ", \"link\": \" https://example.invalid/\""),
      item("kites", ", \"until\": \"\""), item("kites", ", \"until\": \"31.1.2027\""), item("kites", ", \"until\": 20270131"),
      item("kites", ", \"pictures\": " + picture()), item("kites", ", \"pictures\": [7]"), item("kites", ", \"pictures\": [" + two + "]"),
      item("kites", ", \"pictures\": [{\"name\": \"wide\", \"file\": \"kites.png\"}]"), item("kites", ", \"pictures\": [{\"name\": \"wide\", \"file\": \"kites.png\", \"sha256\": \"abc\"}]"),
      item("kites", ", \"pictures\": [{\"name\": \"a/b\", \"file\": \"kites.png\", \"sha256\": \"" + kSum + "\"}]"),
      item("kites", ", \"pictures\": [{\"name\": \"wide\", \"file\": \"../kites.png\", \"sha256\": \"" + kSum + "\"}]"),
      item("kites", ", \"pictures\": [{\"name\": \"wide\", \"file\": \"games.json\", \"sha256\": \"" + kSum + "\"}]"),
      item("news")};  // the key twice
  for (const std::string& one : bad) {
    const Read r = read("[" + item("news") + ", " + one + "]");
    const bool good = r.ok && r.left_out.size() == 1 && r.c.launcher_banner.size() == 1 && r.c.launcher_banner[0].key == "news" && r.c.launcher_latest.tag == "v3.0.0" &&
                      r.left_out[0].find("launcher banner[1]") != std::string::npos;
    if (!good) std::printf("  taken, or more left out: %s\n", one.c_str());
    EXPECT(good);
  }
  std::string nine;
  for (int i = 0; i < 9; ++i) nine += (i ? ", " : "") + item("n" + std::to_string(i));
  for (const std::string& whole : {"[" + nine + "]", std::string("{}"), std::string("null")}) {
    const Read r = read(whole);
    EXPECT(r.ok && r.left_out.size() == 1 && r.c.launcher_banner.empty() && r.c.launcher_latest.tag == "v3.0.0");
  }
}
