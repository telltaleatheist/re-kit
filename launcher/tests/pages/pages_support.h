#pragma once
// Packages of made-up pages, for the tests: signed with a test key (tests/test_keys.h).
#include <map>
#include <string>

#include "pages/package.h"
#include "rekit/catalog.h"
#include "rekit/hash.h"
#include "test_keys.h"
#include "zip_maker.h"

namespace pages_support {

inline std::string page_json(int number, const std::string& launcher, const std::string& name = "zephyr", int interface_no = 1) {
  return "{\"interface\": " + std::to_string(interface_no) + ", \"start\": \"index.html\", \"questions\": \"questions.css\", \"pages\": \"" + name + "\", \"number\": " + std::to_string(number) +
         ", \"launcher\": \"" + launcher + "\"}";
}
// Its files; `more` replaces or adds, "\x01" as the text takes one out.
inline std::string zip(const std::string& about, const std::map<std::string, std::string>& more = {}) {
  std::map<std::string, std::string> files = {{"page.json", about}, {"index.html", "<!doctype html><button>PLAY</button>"}, {"questions.css", "p { color: #fff }"}, {"fonts/a.woff2", "font"}, {"fonts/a.txt", "license"}};
  for (const auto& [n, t] : more) files[n] = t;
  std::vector<zip_maker::File> list;
  for (const auto& [n, t] : files)
    if (t != "\x01") list.push_back({n, t});
  return zip_maker::zip(list);
}
// The list's entry for `bytes`, signed by the key `seed`.
inline rekit::LauncherPages entry(int number, const std::string& launcher, const std::string& bytes, uint8_t seed = 1) {
  rekit::LauncherPages e;
  e.number = number, e.launcher = launcher, e.file = "zephyr-pages-" + std::to_string(number) + ".zip", e.size = bytes.size();
  e.sha256 = rekit::sha256_hex(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
  e.sig = {test_keys::sign(bytes, seed).substr(0, 128)}, e.urls = {"https://example.invalid/" + e.file};
  return e;
}

}  // namespace pages_support
