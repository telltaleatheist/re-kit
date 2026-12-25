// "launcher.pages" in the games list (BT-258): what is read of it, and that a bad entry is left out alone.
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "check.h"
#include "rekit/catalog.h"

namespace {
using Fields = std::map<std::string, std::string>;  // a field's name -> its JSON

Fields entry(int number) {
  return {{"number", std::to_string(number)}, {"launcher", "\"3.0.0\""}, {"file", "\"pages-" + std::to_string(number) + ".zip\""}, {"size", "2000"},
          {"sha256", "\"" + std::string(64, 'A') + "\""}, {"sig", "[\"" + std::string(128, 'b') + "\"]"},
          {"urls", "[\"https://one.invalid/p.zip\", \"https://two.invalid/p.zip\"]"}};
}
std::string json(const Fields& f) {
  std::string s;
  for (const auto& [k, v] : f) s += (s.empty() ? "" : ", ") + ("\"" + k + "\": " + v);
  return "{" + s + "}";
}
std::string list(const std::string& pages) {
  return "{\"catalog\": 1, \"revision\": 9, \"homes\": [{\"key\": \"gh\", \"releases\": \"https://example.invalid/{repo}?per_page={count}\", \"order\": 1}], "
         "\"families\": [{\"key\": \"zephyr\", \"name\": \"Z\", \"order\": 1}], \"games\": [{\"key\": \"kite\", \"family\": \"zephyr\", \"order\": 1, "
         "\"state\": \"released\", \"name\": \"K\", \"title\": \"K\", \"heading\": \"K\", \"button\": \"K\", \"description\": \"K\", \"repo\": \"kite\", "
         "\"tag_prefix\": \"kite-v\", \"program\": \"kite\", \"assets\": {\"windows\": \"W-{tag}.zip\", \"mac\": \"M-{tag}.dmg\", \"linux\": \"L-{tag}.AppImage\"}, "
         "\"min_launcher\": \"1.5.2\", \"badge\": \"b.png\"}], \"launcher\": {\"latest\": {\"tag\": \"v3.0.0\", \"notes\": \"\", \"files\": [{\"name\": \"a.zip\", "
         "\"size\": 1, \"sha256\": \"" + std::string(64, 'c') + "\"}]}, \"pages\": " + pages + "}}";
}
struct Read {
  bool ok;
  rekit::Catalog c;
  std::vector<std::string> left_out;
};
Read read(const std::string& pages, bool file_downloads = false) {
  Read r;
  std::string why;
  r.ok = rekit::read_catalog(list(pages), &r.c, &why, &r.left_out, {false, file_downloads});
  if (!r.ok) std::printf("  not read: %s\n", why.c_str());
  return r;
}
}  // namespace

TEST(catalog_reads_the_pages_entries_of_the_launcher) {
  const Read r = read("[" + json(entry(14)) + ", " + json(entry(13)) + "]");
  EXPECT(r.ok && r.left_out.empty() && r.c.launcher_pages.size() == 2);
  if (r.c.launcher_pages.size() != 2) return;
  const rekit::LauncherPages& p = r.c.launcher_pages[0];
  EXPECT(p.number == 14 && p.launcher == "3.0.0" && p.file == "pages-14.zip" && p.size == 2000);
  EXPECT(p.sha256 == std::string(64, 'a') && p.sig == std::vector<std::string>{std::string(128, 'b')});
  EXPECT(p.urls == (std::vector<std::string>{"https://one.invalid/p.zip", "https://two.invalid/p.zip"}));
  EXPECT(r.c.launcher_pages[1].number == 13);
  EXPECT(read("[]").left_out.empty());

  // The built-in list has none: read strictly, nothing of "launcher" is taken.
  rekit::Catalog own;
  std::string why;
  EXPECT(rekit::read_catalog(list("[" + json(entry(14)) + "]"), &own, &why, nullptr) && own.launcher_pages.empty());
}

// A stand-in's address, in checks alone.
TEST(catalog_takes_pages_from_this_computer_in_checks_alone) {
  Fields f = entry(14);
  f["urls"] = "[\"http://127.0.0.1:81/p.zip\", \"file:///p.zip\"]";
  for (const bool check : {false, true}) {
    rekit::Catalog c;
    std::string why;
    std::vector<std::string> left_out;
    EXPECT(rekit::read_catalog(list("[" + json(f) + "]"), &c, &why, &left_out, {check, check}) && c.launcher_pages.size() == (check ? 1u : 0u) && left_out.size() == (check ? 0u : 1u));
  }
  f["urls"] = "[\"http://127.0.0.1.example.invalid/p.zip\"]";
  rekit::Catalog c;
  std::string why;
  std::vector<std::string> left_out;
  EXPECT(rekit::read_catalog(list("[" + json(f) + "]"), &c, &why, &left_out, {true, true}) && c.launcher_pages.empty());
}

TEST(catalog_leaves_out_a_bad_pages_entry_alone) {
  const std::string hex(128, 'b');
  const std::vector<std::pair<const char*, std::vector<std::string>>> bad = {
      {"number", {"0", "-1", "1.5", "\"14\"", "1000000000", "true"}},
      {"size", {"0", "10485761", "\"2000\"", "99999999999999999999"}},
      {"launcher", {"\"\"", "\"3.0.\"", "\"v3.0.0\"", "\"3..0\"", "3"}},
      {"file", {"\"\"", "\"../p.zip\"", "\"a/p.zip\"", "\"p.exe\"", "\".zip\"", "\"C:p.zip\"", "7"}},
      {"sha256", {"\"abc\"", "\"" + std::string(64, '?') + "\"", "\"\""}},
      {"sig", {"[]", "\"" + hex + "\"", "[\"" + hex + "0\"]", "[\"" + std::string(128, '?') + "\"]", "[1]", "[\"" + hex + "\", \"" + hex + "\", \"" + hex + "\", \"" + hex + "\", \"" + hex + "\"]"}},
      {"urls", {"[]", "\"https://one.invalid/p.zip\"", "[\"http://one.invalid/p.zip\"]", "[\"https://one.invalid/p.zip\", \"file:///p.zip\"]", "[null]",
                "[\"https://a.invalid/p\", \"https://b.invalid/p\", \"https://c.invalid/p\", \"https://d.invalid/p\", \"https://e.invalid/p\"]"}}};
  int tried = 0;
  const auto left_out = [&](const std::string& one, const char* what) {
    ++tried;
    const Read r = read("[" + one + ", " + json(entry(13)) + "]");
    const bool good = r.ok && r.left_out.size() == 1 && r.c.launcher_pages.size() == 1 && r.c.launcher_pages[0].number == 13 && r.c.launcher_latest.tag == "v3.0.0" &&
                      r.c.games.size() == 1 && r.left_out[0].find("launcher pages[0]") != std::string::npos;
    if (!good) std::printf("  taken, or more left out: %s: %s\n", what, one.c_str());
    return good;
  };
  for (const auto& [key, values] : bad) {
    for (const std::string& v : values) {
      Fields f = entry(14);
      f[key] = v;
      EXPECT(left_out(json(f), key));
    }
    Fields f = entry(14);
    f.erase(key);
    EXPECT(left_out(json(f), key));
  }
  EXPECT(left_out("7", "no entry"));
  EXPECT(tried == 45);

  std::string five;
  for (int i = 1; i <= 5; ++i) five += (i > 1 ? ", " : "") + json(entry(i));
  for (const std::string& whole : {"[" + five + "]", std::string("{}"), std::string("null")}) {
    const Read r = read(whole);
    EXPECT(r.ok && r.left_out.size() == 1 && r.c.launcher_pages.empty() && r.c.launcher_latest.tag == "v3.0.0");
  }

  // A file:/// address only where a check allows it, and never out of its folder.
  Fields f = entry(14);
  f["urls"] = "[\"file:///tmp/p.zip\"]";
  EXPECT(read("[" + json(f) + "]").c.launcher_pages.empty() && read("[" + json(f) + "]", true).c.launcher_pages.size() == 1);
  f["urls"] = "[\"file:///tmp/../p.zip\"]";
  EXPECT(read("[" + json(f) + "]", true).c.launcher_pages.empty());
}
