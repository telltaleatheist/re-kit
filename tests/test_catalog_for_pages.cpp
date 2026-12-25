// A game's "system", "year" and "look" in the games list (BT-277): passed on to the launcher's pages, a wrong one left out alone.
#include <string>
#include <vector>

#include "check.h"
#include "rekit/catalog.h"

namespace {
std::string list(const std::string& more) {
  return "{\"catalog\": 1, \"revision\": 9, \"families\": [{\"key\": \"zephyr\", \"name\": \"Z\", \"order\": 1}], \"games\": [{\"key\": \"kite\", \"family\": \"zephyr\", "
         "\"order\": 1, \"state\": \"released\", \"name\": \"Kite\", \"title\": \"KITE\", \"heading\": \"KITE\", \"button\": \"KITE\", \"description\": \"A game.\", "
         "\"repo\": \"kite\", \"tag_prefix\": \"v\", \"program\": \"kite\", \"badge\": \"kite.png\", \"min_launcher\": \"1.0.0\", "
         "\"assets\": {\"windows\": \"K-{tag}.zip\", \"mac\": \"K-{tag}.dmg\", \"linux\": \"K-{tag}.AppImage\"}" + more + "}]}";
}
struct Read {
  bool ok, strict;
  rekit::CatalogGame g;
  std::vector<std::string> left_out;
};
Read read(const std::string& more) {
  Read r;
  rekit::Catalog c;
  std::string why;
  r.strict = rekit::read_catalog(list(more), &c, &why, nullptr);
  r.ok = rekit::read_catalog(list(more), &c, &why, &r.left_out) && c.games.size() == 1;
  if (r.ok) r.g = c.games[0];
  else std::printf("  not read: %s\n", why.c_str());
  return r;
}
}  // namespace

TEST(catalog_reads_what_a_games_pages_are_given) {
  Read r = read(", \"system\": {\"key\": \"3ds\", \"name\": \"Nintendo 3DS\", \"later\": 1}, \"year\": 2013, "
                "\"look\": { \"sky\":[ \"#a\\u00fc\", -0.5e+3, 0, null, true ], \"a \\\"b\\\"\\n\": {} }");
  EXPECT(r.ok && r.strict && r.left_out.empty());
  EXPECT(r.g.system_key == "3ds" && r.g.system_name == "Nintendo 3DS" && r.g.year == 2013);
  EXPECT(r.g.look == "{\"sky\": [\"#a\xc3\xbc\", -0.5e+3, 0, null, true], \"a \\\"b\\\"\\n\": {}}");
  r = read("");
  EXPECT(r.ok && r.strict && r.left_out.empty() && r.g.system_key.empty() && r.g.system_name.empty() && r.g.year == 0 && r.g.look.empty());
  // Written out at 4,096 bytes it is still taken, at one more not: {"a": "..."} is 9 beside the text.
  r = read(", \"look\": {\"a\": \"" + std::string(4087, 'x') + "\"}");
  EXPECT(r.ok && r.g.look.size() == 4096 && r.left_out.empty());
}

TEST(catalog_leaves_out_a_wrong_one_of_them_alone) {
  const std::string system = "\"system\": {\"key\": \"3ds\", \"name\": \"Nintendo 3DS\"}", year = "\"year\": 2013", look = "\"look\": {\"a\": 1}";
  const auto one = [&](const std::string& s, const std::string& y, const std::string& l) { return ", " + s + ", " + y + ", " + l; };
  std::vector<std::string> bad[3];
  for (const char* v : {"7", "null", "\"3ds\"", "{}", "{\"key\": \"3ds\"}", "{\"name\": \"N\"}", "{\"key\": \"\", \"name\": \"N\"}", "{\"key\": 3, \"name\": \"N\"}", "{\"key\": \"3ds\", \"name\": \"a\\nb\"}"})
    bad[0].push_back(one(std::string("\"system\": ") + v, year, look));
  bad[0].push_back(one("\"system\": {\"key\": \"3ds\", \"name\": \"" + std::string(61, 'x') + "\"}", year, look));
  for (const char* v : {"\"2013\"", "13", "0", "20133", "0213", "-201", "19.5", "2e10", "null"}) bad[1].push_back(one(system, std::string("\"year\": ") + v, look));
  for (const char* v : {"7", "null", "[]", "\"{}\"", "{\"a\": 01}", "{\"a\": [1, {\"b\": 1-2}]}", "{\"a\": 1.}", "{\"a\": -}", "{\"a\": 1e}"}) bad[2].push_back(one(system, year, std::string("\"look\": ") + v));
  bad[2].push_back(one(system, year, "\"look\": {\"a\": \"" + std::string(4088, 'x') + "\"}"));
  const char* const names[] = {"system", "year", "look"};
  for (int k = 0; k < 3; ++k)
    for (const std::string& more : bad[k]) {
      const Read r = read(more);
      const bool good = r.ok && !r.strict && r.left_out.size() == 1 && r.left_out[0].find(std::string("(kite): its ") + names[k]) != std::string::npos &&
                        r.g.system_name == (k == 0 ? "" : "Nintendo 3DS") && r.g.year == (k == 1 ? 0 : 2013) && r.g.look == (k == 2 ? "" : "{\"a\": 1}");
      if (!good) std::printf("  taken, or more left out: %.120s\n", more.c_str());
      EXPECT(good);
    }
}
