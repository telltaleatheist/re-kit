// A package of the launcher's pages: what may be in one (docs/plan-launcher-pages.md, 3.1).
#include "check.h"
#include "pages_support.h"

using namespace pages_support;
using rekit::pages::Package;

namespace {
bool refused(const std::string& bytes, const char* words) {
  Package p;
  std::string why;
  if (!rekit::pages::read_package(bytes, &p, &why) && why.find(words) != std::string::npos) return true;
  return std::printf("  \"%s\", not \"%s\"\n", why.c_str(), words), false;
}
}  // namespace

TEST(launcher_pages_package_is_read_whole) {
  Package p;
  std::string why;
  EXPECT(rekit::pages::read_package(zip(page_json(14, "3.0.0")), &p, &why) && why.empty());
  EXPECT(p.about.number == 14 && p.about.launcher == "3.0.0" && p.about.name == "zephyr" && p.about.interface_no == 1 && p.about.start == "index.html" && p.about.questions == "questions.css");
  EXPECT(p.files.size() == 5 && p.files["fonts/a.woff2"] == "font");
  // The app's own page.json needs none of the new fields.
  rekit::pages::About a;
  EXPECT(rekit::pages::read_about("{\"interface\": 1}", &a, &why) && a.start == "index.html" && a.number == 0 && a.launcher.empty());
  EXPECT(std::string(rekit::pages::mime_type("a/b.svg")) == "image/svg+xml" && !rekit::pages::mime_type("a.txt") && !rekit::pages::mime_type(".html") && !rekit::pages::mime_type("a.HTML"));
}

TEST(launcher_pages_package_refuses_what_may_not_be_in_it) {
  const std::string good = page_json(14, "3.0.0");
  for (const char* name : {"../a.js", "/a.js", "a/../b.js", "a//b.js", ".hidden.js", "a/.b/c.js", "C:a.js", "a b.js", "\xc3\xa9.js", "a\\..\\b.js", "%2e%2e/a.js", "a\n.js"})
    EXPECT(refused(zip(good, {{name, ""}}), "a file's name"));
  EXPECT(refused(zip(good, {{std::string(118, 'a') + ".js", ""}}), "a file's name"));  // 121
  Package p;
  std::string why;
  EXPECT(rekit::pages::read_package(zip(good, {{std::string(117, 'a') + ".js", ""}}), &p, &why));
  for (const char* name : {"a.exe", "a", "a.dll", "a.HTML", "a.js.bat", "a.htm", "a.wasm"}) EXPECT(refused(zip(good, {{name, ""}}), "a type"));
  std::map<std::string, std::string> many;
  for (int i = 0; i < 296; ++i) many["m" + std::to_string(i) + ".js"] = "";
  EXPECT(refused(zip(good, many), "more than 300 files"));  // 301
  many.erase("m0.js");
  EXPECT(rekit::pages::read_package(zip(good, many), &p, &why));
  EXPECT(refused(std::string(rekit::pages::kMostZip + 1, 'x'), "more than 10 MB"));
  EXPECT(refused(zip_maker::zip({{"a.js", "", 11 << 20}, {"b.js", "", 11 << 20}}), "bytes unpacked"));

  EXPECT(refused(zip(good, {{"page.json", "\x01"}}), "no page.json"));
  for (const char* text : {"", "[]", "{\"interface\": 1", "{\"interface\": 1} x"}) EXPECT(refused(zip(text), "can't be read"));
  EXPECT(refused(zip("{\"interface\": \"1\"}"), "not a whole number") && refused(zip("{\"interface\": 1.5}"), "not a whole number") && refused(zip("{}"), "names no interface"));
  EXPECT(refused(zip("{\"interface\": 1, \"start\": 7}"), "not a text"));
  EXPECT(refused(zip(page_json(0, "3.0.0")), "whose pages") && refused(zip(page_json(14, "")), "whose pages") && refused(zip(page_json(14, "3.0.0", "")), "whose pages"));
  EXPECT(refused(zip(page_json(14, "3.x")), "not a version"));
  EXPECT(refused(zip(good, {{"index.html", "\x01"}}), "names index.html") && refused(zip(good, {{"questions.css", "\x01"}}), "names questions.css"));
  EXPECT(refused(zip("{\"interface\": 1, \"start\": \"questions.css\", \"pages\": \"z\", \"number\": 1, \"launcher\": \"3.0.0\"}"), "names questions.css"));
  EXPECT(refused(zip(good).substr(1), "not a whole zip"));
}

// As tools/pages/pages.py packs one: test_pages.py makes the same bytes.
TEST(launcher_pages_package_from_the_tool_is_read) {
  Package p;
  std::string why;
  EXPECT(read_package(pages_support::read(std::string(REKIT_SOURCE_DIR) + "/launcher/tests/pages/from-pages-py.zip"), &p, &why) && why.empty());
  EXPECT(p.about.number == 14 && p.about.name == "zephyr" && p.about.launcher == "3.0.0" && p.about.questions == "questions.css" && p.files.size() == 5);
  EXPECT(p.files["fonts/a.txt"] == "a license" && p.files["js/a.js"].rfind("/* 14 */", 0) == 0);
}
