#pragma once
// Packages of made-up pages, for the tests: signed with a test key (tests/test_keys.h).
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "pages/keeper.h"
#include "pages/package.h"
#include "rekit/catalog.h"
#include "rekit/hash.h"
#include "test_keys.h"
#include "zip_maker.h"

namespace pages_support {
namespace fs = std::filesystem;
using rekit::pages::Keeper;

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

struct Place {  // one computer: a data folder, and a launcher in it
  fs::path root;
  Keeper::Setup setup;
  explicit Place(const char* name, const std::string& launcher = "3.0.0", int own = 13, const std::string& own_launcher = "3.0.0") : root(fs::path(REKIT_TEST_TMP) / name) {
    fs::remove_all(root), fs::create_directories(root / "data");
    setup = {(root / "data" / "pages").string(), "zephyr", launcher, 1, (root / "own").string(), {test_keys::public_key(1)}};
    app(launcher, own, own_launcher);
  }
  void app(const std::string& launcher, int own, const std::string& own_launcher) {  // the launcher, or its update
    fs::create_directories(root / "own");
    std::ofstream(root / "own" / "page.json") << page_json(own, own_launcher);
    setup.launcher = launcher;
  }
  std::string put(int number, const std::string& launcher = "3.0.0") {  // fetched and taken in by a launcher of its own
    const std::string z = zip(page_json(number, launcher));
    return Keeper(setup).take(entry(number, launcher, z), z);
  }
  std::string file(int number, const char* end = ".zip") const { return setup.dir + "/zephyr-pages-" + std::to_string(number) + end; }
  std::string files() const {
    std::vector<int> n;
    for (int i = 1; i < 30; ++i)
      if (fs::exists(file(i))) n.push_back(i);
    std::string s;
    for (const int i : n) s += (s.empty() ? "" : " ") + std::to_string(i);
    return s;
  }
};
inline std::string said(const std::vector<Keeper::Set>& order) {  // "15 14 own13"
  std::string s;
  for (const Keeper::Set& o : order) s += (s.empty() ? "" : " ") + std::string(o.sha256.empty() ? "own" : "") + std::to_string(o.number);
  return s;
}
// A start of the launcher whose window shows the first of them.
inline std::string start(Place& p) {
  Keeper k(p.setup);
  const std::string s = said(k.order());
  k.up(0);
  return s;
}
inline void write(const std::string& at, const std::string& text) { std::ofstream(at, std::ios::binary) << text; }
inline std::string read(const std::string& at) {
  std::ifstream f(at, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

}  // namespace pages_support
