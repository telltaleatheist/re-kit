// The games catalog fetched and cached (launcher split b7); sdl_catalog.h.
#include "frontend/sdl/sdl_catalog.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/launcher_settings.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "core/catalog.h"
#include "frontend/sdl/sdl_update.h"
#include "rekit/hash.h"
#include "rekit/portable.h"
#include "upgrades/update/games.h"
#include "upgrades/update/sources.h"

namespace fs = std::filesystem;
namespace u = upgrades::update;

namespace sdlfe::catalog {

namespace {

std::string read_file(const fs::path& p);

// The cached catalog when its stored games.json.sig checks against the keys in use (shipped and learned, less
// the revoked), else nothing: a cache an older launcher fetched unsigned (1.7.1 and before), or one signed by a key
// since revoked, counts as no cache.
std::optional<core::SignedList> signed_cache(const std::string& write_dir, bool* unsigned_there = nullptr) {
  if (unsigned_there) *unsigned_there = false;
  if (write_dir.empty()) return std::nullopt;
  const fs::path dir = cache_dir(write_dir);  // where fetch() writes it (portable: the launcher's own folder)
  std::string text = read_file(dir / "games.json");
  if (text.empty()) return std::nullopt;
  std::optional<core::SignedList> l = core::signed_list(std::move(text), read_file(dir / "games.json.sig"), u::signing_keys());
  if (unsigned_there) *unsigned_there = !l;
  return l;
}

// A signed list read, what is wrong with it not said (read() says it).
std::optional<core::FetchedList> read_quietly(const std::optional<core::SignedList>& l, const std::string& version) {
  std::vector<std::string> ignored;
  std::string why;
  return l ? core::FetchedList::read(*l, u::list_rules(version), &ignored, &why) : std::nullopt;
}

// The catalog's addresses in the order asked: MW3_CATALOG_URL's in checks ("A|B"), else the cached catalog's own
// (catalog_sources: read from the cache, which a check run's fetch asks before the cache is in use) and then
// sources.json's, each once.
std::vector<std::string> sources(const std::string& write_dir) {
  if (const char* env = sdlfe::family::env("CATALOG_URL")) {
    const std::string s = env;
    const size_t bar = s.find('|');
    if (bar == std::string::npos) return {s};
    return {s.substr(0, bar), s.substr(bar + 1)};
  }
  const std::optional<core::FetchedList> cached = read_quietly(signed_cache(write_dir), "unknown");
  return addresses(cached ? cached->catalog().catalog_sources : std::vector<std::string>(), u::active_sources().catalog);
}

// The catalog in use, said: its homes and addresses, and each game's original download.
void say_in_use(const std::string& write_dir) {
  std::string homes, where;
  for (const u::CatalogHome& h : u::active_homes()) homes += (homes.empty() ? "" : ", ") + h.key;
  for (const std::string& s : sources(write_dir)) where += (where.empty() ? "" : ", ") + s;
  std::printf(REKIT_LOG "launcher: catalog: homes: %s\n", homes.empty() ? "(none)" : homes.c_str());
  std::printf(REKIT_LOG "launcher: catalog: asked at %s\n", where.c_str());
  for (const u::CatalogGame& g : u::active_catalog().games) {
    if (!g.original.empty()) std::printf(REKIT_LOG "launcher: catalog: %s names an original download\n", g.key.c_str());
    if (!g.compact.empty()) std::printf(REKIT_LOG "launcher: catalog: %s names a compact download\n", g.key.c_str());
  }
}

// The keys signed catalogs changed (<cache>/keys.txt): a key a line learned from next_keys, "revoked <key>" one
// revoked by revoked_keys (shipped or learned, kept revoked across starts). Read at the start, before the cache is
// checked.
fs::path keys_file(const std::string& write_dir) { return fs::path(cache_dir(write_dir)) / "keys.txt"; }
void read_learned(const std::string& write_dir) {
  std::vector<std::string> keys, revoked;
  std::ifstream f(keys_file(write_dir));
  for (std::string line; std::getline(f, line);) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.rfind("revoked ", 0) == 0) revoked.push_back(line.substr(8));
    else if (!line.empty()) keys.push_back(line);
  }
  u::revoke_keys(revoked);
  u::learn_keys(keys);
}
// A taken catalog's revoked_keys honored, then its next_keys learned (a revoked one is not), and keys.txt rewritten.
void write_learned(const std::string& write_dir, const core::FetchedList& taken) {
  const std::vector<std::string> &next = taken.catalog().next_keys, &revoked = taken.catalog().revoked_keys;
  if (next.empty() && revoked.empty()) return;
  u::revoke_keys(revoked);
  u::learn_keys(next);
  std::string text;
  for (const std::string& k : u::learned_keys()) text += k + "\n";
  for (const std::string& k : u::revoked_keys()) text += "revoked " + k + "\n";
  std::error_code ec;
  const fs::path file = keys_file(write_dir), part = file.string() + ".part";
  { std::ofstream(part, std::ios::binary) << text; }
  fs::rename(part, file, ec);
  if (ec) fs::remove(part, ec);
  else
    std::printf(REKIT_LOG "launcher: catalog: its keys taken (%d next, %d revoked)\n", static_cast<int>(next.size()), static_cast<int>(revoked.size()));
}

std::string read_file(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void say_left_out(const std::string& log, const std::vector<std::string>& ignored) {
  for (const std::string& i : ignored) std::printf(REKIT_LOG "launcher: catalog: %s: left out: %s\n", log.c_str(), i.c_str());
}
void say_not_used(const std::string& log, const std::string& why) { std::printf(REKIT_LOG "launcher: catalog: %s: not used: %s\n", log.c_str(), why.c_str()); }

// A signed list read; its ignored entries said in the log under `log`.
std::optional<core::FetchedList> read(const core::SignedList& l, const std::string& version, const std::string& log) {
  std::vector<std::string> ignored;
  std::string why;
  std::optional<core::FetchedList> f = core::FetchedList::read(l, u::list_rules(version), &ignored, &why);
  if (f) say_left_out(log, ignored);
  else say_not_used(log, why);
  return f;
}

// A PNG's first bytes.
bool is_png(const std::string& s) { return s.size() > 8 && s.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0; }

// The art a catalog names that the launcher does not carry, fetched beside it (the catalog's address
// with games.json replaced by art/<name>), kept only when it is a PNG; none already carried or cached.
// Each art 2.5.0 draws with its sum: the cover and the banner. The badge, the heading badge and the card stay in the
// catalog for launchers before 2.5.0, which draw them; this one never fetches them (docs/launcher.md, The covers).
std::vector<std::pair<std::string, std::string>> art_of(const u::CatalogGame& g) {
  return {{g.cover, g.cover_sha256}, {g.banner, g.banner_sha256}};
}

void fetch_picture(const std::string& base, const std::string& name, const std::string& sum, const fs::path& dir, bool allow_file) {
  std::error_code ec;
  if (fs::exists(dir / name, ec) && rekit::sha256_path_hex(dir / name) == sum) return;
  std::string png, error;
  if (!sdlfe::curl_get(base + name, sdlfe::settings::whole(sdlfe::settings::kArtSeconds), &png, &error, allow_file) || !is_png(png))
    return void(std::printf(REKIT_LOG "launcher: catalog: art %s not fetched: %s\n", name.c_str(), error.empty() ? "not a PNG" : error.c_str()));
  if (rekit::sha256_hex(reinterpret_cast<const uint8_t*>(png.data()), png.size()) != sum)
    return void(std::printf(REKIT_LOG "launcher: catalog: art %s not kept: not the catalog's sha256\n", name.c_str()));
  const fs::path part = dir / (name + ".part");
  { std::ofstream(part, std::ios::binary) << png; }
  fs::rename(part, dir / name, ec);
  if (ec) fs::remove(part, ec);
}

void fetch_art(const core::FetchedList& l, const std::string& url, const fs::path& dir, const std::string& carried_dir, bool allow_file) {
  const size_t slash = url.rfind('/');
  if (slash == std::string::npos) return;
  const std::string base = url.substr(0, slash + 1) + "art/";
  const fs::path carried = carried_dir;
  for (const u::CatalogGame& g : l.catalog().games)
    for (const auto& [name, sum] : art_of(g)) {
      std::error_code ec;
      if (name.empty() || fs::exists(carried / name, ec)) continue;
      if (!sum.empty()) fetch_picture(base, name, sum, dir, allow_file);
      else std::printf(REKIT_LOG "launcher: catalog: art %s not fetched: the catalog gives no sha256 for it\n", name.c_str());  // nobody vouches for it
    }
  for (const rekit::LauncherBanner& b : l.catalog().launcher_banner)
    for (const rekit::LauncherBanner::Picture& p : b.pictures) fetch_picture(base, p.file, p.sha256, dir, allow_file);
}

core::Revisions g_revisions;
std::mutex g_used_mutex;
std::optional<core::SignedList> g_used;  // the fetched catalog put in use, as cached: what keep() copies

fs::path kept_dir(const std::string& write_dir) { return fs::path(cache_dir(write_dir)) / "kept"; }

bool holds(const u::Catalog& c, const std::string& key) {
  return std::any_of(c.games.begin(), c.games.end(), [&](const u::CatalogGame& g) { return g.key == key; });
}

// A plain key only: it names a file.
bool plain_key(const std::string& key) {
  return !key.empty() && key.size() < 64 && std::all_of(key.begin(), key.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
  });
}

// `l` (a fetched catalog that holds `key`) as <kept>/<key>.json and .json.sig, when not so already.
void write_kept(const std::string& write_dir, const std::string& key, const core::SignedList& l) {
  if (!plain_key(key)) return;
  const fs::path dir = kept_dir(write_dir), file = dir / (key + ".json"), sig = dir / (key + ".json.sig");
  if (read_file(file) == l.text() && read_file(sig) == l.signature()) return;
  std::error_code ec;
  fs::create_directories(dir, ec);
  for (const auto& [to, body] : {std::pair<const fs::path*, const std::string*>{&sig, &l.signature()}, {&file, &l.text()}}) {
    const fs::path part = to->string() + ".part";
    { std::ofstream(part, std::ios::binary) << *body; }
    fs::rename(part, *to, ec);
    if (ec) return (void)fs::remove(part, ec);
  }
  std::printf(REKIT_LOG "launcher: catalog: %s's entry kept beside the cache\n", key.c_str());
}

// The kept entries of games still here put back in `c` where it lacks their key (their family too, when missing);
// those of games gone forgotten. True when one was put back.
bool put_back_kept(const Here& h, core::UsableCatalog* c) {
  bool added = false;
  std::error_code ec;
  const fs::path dir = kept_dir(h.write_dir);
  if (h.write_dir.empty() || !fs::is_directory(dir, ec)) return false;
  std::vector<fs::path> files;
  for (const auto& e : fs::directory_iterator(dir, ec))
    if (e.path().extension() == ".json") files.push_back(e.path());
  std::sort(files.begin(), files.end());
  for (const fs::path& f : files) {
    const std::string key = f.stem().string();
    if (c->holds(key)) continue;
    const std::string why = h.here ? h.here(key) : std::string();
    if (why.empty()) {
      fs::remove(f, ec), fs::remove(f.string() + ".sig", ec);
      std::printf(REKIT_LOG "launcher: catalog: %s forgotten: not in the catalog, and not installed or linked here\n", key.c_str());
      continue;
    }
    const std::string text = read_file(f), sig = read_file(f.string() + ".sig");
    std::optional<core::KeptEntry> k;
    const std::optional<core::SignedList> l = core::signed_list(text, sig, u::signing_keys());
    if (l) {
      if (const std::optional<core::FetchedList> list = read(*l, h.version, "kept " + key)) k = core::KeptEntry::from(*list, key);
    } else {
      std::vector<std::string> ignored;
      std::string bad;
      k = core::KeptEntry::without_downloads(key, text, u::list_rules(h.version), &ignored, &bad);
      if (!bad.empty()) say_not_used("kept " + key, bad);
      else say_left_out("kept " + key, ignored);
    }
    if (!k || !c->put_back(*k)) continue;
    added = true;
    std::printf(REKIT_LOG "launcher: catalog: %s kept: %s\n", key.c_str(), why.c_str());
    if (!l) std::printf(REKIT_LOG "launcher: catalog: %s kept: %s: it plays and uninstalls, and nothing is downloaded or updated from it\n", key.c_str(),
                        sig.empty() ? "saved without a signature" : "its signature does not check against the launcher's keys");
  }
  return added;
}

// The fetched catalog in use copied for each of its own games (not the built-in's) installed or linked here.
void refresh_kept(const Here& h, const core::FetchedList& fetched) {
  if (h.write_dir.empty() || !h.here) return;
  for (const u::CatalogGame& g : fetched.catalog().games)
    if (!holds(u::builtin_catalog(), g.key) && !h.here(g.key).empty()) write_kept(h.write_dir, g.key, fetched.list());
}

}  // namespace

void keep(const std::string& write_dir, const std::string& key) {
  if (write_dir.empty() || holds(u::builtin_catalog(), key)) return;
  std::optional<core::SignedList> used;
  {
    std::lock_guard<std::mutex> lock(g_used_mutex);
    used = g_used;
  }
  const std::optional<core::FetchedList> f = read_quietly(used, "unknown");
  if (!f || !holds(f->catalog(), key)) return;  // kept already
  write_kept(write_dir, key, f->list());
}

std::string cache_dir(const std::string& write_dir) {
  if (rekit::portable().on) return (fs::path(rekit::portable().data) / "catalog").string();  // the launcher's own folder
  return write_dir.empty() ? std::string() : (fs::path(write_dir) / "catalog").string();
}
std::string banner_picture(const std::string& write_dir, const rekit::LauncherBanner::Picture& p) {
  const std::string dir = cache_dir(write_dir);
  std::error_code ec;
  const fs::path file = fs::path(dir) / p.file;
  if (dir.empty() || !fs::is_regular_file(file, ec)) return {};
  // Asked at every look at the state: the sum is worked out again only for a file that changed.
  using Seen = std::tuple<uintmax_t, fs::file_time_type, std::string>;
  static std::mutex m;
  static std::map<std::string, Seen> seen;
  const uintmax_t size = fs::file_size(file, ec);
  const fs::file_time_type at = fs::last_write_time(file, ec);
  const std::lock_guard<std::mutex> lock(m);
  Seen& s = seen[file.string()];
  if (std::get<2>(s).empty() || std::get<0>(s) != size || std::get<1>(s) != at) s = {size, at, rekit::sha256_path_hex(file)};
  return std::get<2>(s) == p.sha256 ? file.string() : std::string();
}
std::string pages_dir(const std::string& write_dir) {
  const std::string beside = cache_dir(write_dir);
  return beside.empty() ? beside : (fs::path(beside).parent_path() / "pages").string();
}

bool fetch(const Here& h, bool allow_file) {
  if (h.write_dir.empty()) return false;
  const fs::path dir = cache_dir(h.write_dir);
  std::optional<core::FetchedList> best;
  std::string best_url;
  const std::vector<std::string> keys = u::signing_keys();
  // A signed cache's revision: the first signed answer at least it ends the asking, the other addresses not waited
  // for. No signed cache (a first start): every address waited for, the newest winning (BT-96).
  const std::optional<core::FetchedList> had = read_quietly(signed_cache(h.write_dir), h.version);
  const int floor = had ? had->revision() : -1;
  // Every address asked at once, its text and .sig together (BT-96); each said in the addresses' order.
  struct Asked {
    std::string url, text, sig, error, sig_error, said;
    bool ok = false, sig_ok = false, done = false, handled = false;
  };
  const std::vector<std::string> urls = sources(h.write_dir);
  std::vector<Asked> asked(urls.size());
  std::mutex m;
  std::condition_variable cv;
  std::atomic<bool> stop{false};
  std::vector<std::thread> asks;
  const int secs = sdlfe::settings::whole(sdlfe::settings::kCatalogSeconds);
  for (size_t i = 0; i < urls.size(); ++i) {
    Asked& a = asked[i];
    a.url = urls[i];
    const bool stand_in = a.url.rfind("file://", 0) == 0 || (sdlfe::family::sdl_env("DOWNLOAD_LOCAL_HTTP") && a.url.rfind("http://127.0.0.1:", 0) == 0);
    if (allow_file && !stand_in) {  // a check run never asks the real addresses
      a.said = "not asked in a check run", a.done = a.handled = true;
      continue;
    }
    asks.emplace_back([&, i] {
      Asked& x = asked[i];
      std::thread sig([&] { x.sig_ok = sdlfe::curl_get(x.url + ".sig", secs, &x.sig, &x.sig_error, allow_file, true, &stop); });
      x.ok = sdlfe::curl_get(x.url, secs, &x.text, &x.error, allow_file, true, &stop);
      sig.join();
      std::lock_guard<std::mutex> lock(m);
      x.done = true;
      cv.notify_all();
    });
  }
  size_t best_at = 0;
  {
    std::unique_lock<std::mutex> lock(m);
    for (bool enough = false; !enough;) {
      cv.wait(lock, [&] { return std::all_of(asked.begin(), asked.end(), [](const Asked& a) { return a.done; }) ||
                                 std::any_of(asked.begin(), asked.end(), [](const Asked& a) { return a.done && !a.handled; }); });
      for (size_t i = 0; i < asked.size() && !enough; ++i) {
        Asked& a = asked[i];
        if (!a.done || a.handled) continue;
        a.handled = true;
        if (!a.ok) {
          a.said = a.error;
          continue;
        }
        if (!a.sig_ok) {
          a.said = "not used: no signature (" + a.sig_error + ")";
          continue;
        }
        const std::optional<core::SignedList> l = core::signed_list(a.text, a.sig, keys);
        if (!l) {
          a.said = "not used: its signature does not check against the launcher's keys";
          continue;
        }
        a.said = "answered, signed";
        std::optional<core::FetchedList> f = read(*l, h.version, a.url);
        if (!f) continue;
        if (!best || f->revision() > best->revision() || (f->revision() == best->revision() && i < best_at))  // the first on a tie
          best = std::move(f), best_url = a.url, best_at = i;
        if (floor >= 0 && best->revision() >= floor) enough = true;
      }
      if (std::all_of(asked.begin(), asked.end(), [](const Asked& a) { return a.done; }) &&
          std::all_of(asked.begin(), asked.end(), [](const Asked& a) { return a.handled; }))
        enough = true;
    }
    stop = true;
  }
  for (std::thread& t : asks) t.join();
  for (const Asked& a : asked)
    std::printf(REKIT_LOG "launcher: catalog at %s: %s\n", a.url.c_str(),
                a.handled ? a.said.c_str() : ("not waited for: " + best_url + " answered with revision " + std::to_string(best ? best->revision() : 0) + ", the cache's " + std::to_string(floor)).c_str());
  if (!best) return false;
  std::error_code ec;
  fs::create_directories(dir, ec);
  // An unsigned cache is replaced by a signed catalog of any revision.
  if (const auto cached = read_quietly(signed_cache(h.write_dir), h.version); cached && cached->revision() >= best->revision()) {
    std::printf(REKIT_LOG "launcher: catalog: revision %d, the cache's is %d: kept\n", best->revision(), cached->revision());
    fetch_art(*cached, best_url, dir, h.carried, allow_file);  // art a failed fetch missed
    return false;
  }
  fetch_art(*best, best_url, dir, h.carried, allow_file);
  for (const auto& [name, body] : {std::pair<const char*, const std::string*>{"games.json.sig", &best->list().signature()}, {"games.json", &best->list().text()}}) {
    const fs::path part = dir / (std::string(name) + ".part");
    { std::ofstream(part, std::ios::binary) << *body; }
    fs::rename(part, dir / name, ec);
    if (ec) return fs::remove(part, ec), false;
  }
  sdlfe::note_next(u::next_id(best->catalog().launcher_next));
  write_learned(h.write_dir, *best);
  std::printf(REKIT_LOG "launcher: catalog: revision %d cached\n", best->revision());
  return true;
}

// The cached art the catalog in use names (not carried) kept only while it is that catalog's sha256: art an older
// launcher fetched unchecked into the same write dir, or one with no sum, removed (drawn as none).
void check_cached_art(const Here& h) {
  const fs::path dir = cache_dir(h.write_dir), carried = h.carried;
  for (const u::CatalogGame& g : u::active_catalog().games)
    for (const auto& [name, sum] : art_of(g)) {
      std::error_code ec;
      if (name.empty() || fs::exists(carried / name, ec) || !fs::exists(dir / name, ec)) continue;
      if (!sum.empty() && rekit::sha256_path_hex(dir / name) == sum) continue;
      fs::remove(dir / name, ec);
      std::printf(REKIT_LOG "launcher: catalog: art %s in the cache: %s: removed\n", name.c_str(), sum.empty() ? "no sha256 for it" : "not its sha256");
    }
}

void at_start(const Here& h, bool check_run) {
  {  // where to look: a check run's <prefix>SOURCES_FILE, else the family's, built in (family.json; a sources.json beside
     // the program is not read, BT-94)
    const char* file = check_run ? sdlfe::family::env("SOURCES_FILE") : nullptr;
    std::string said;
    u::use_sources(u::load_sources(file ? std::string(file) : std::string(), file != nullptr, &said));
    std::printf(REKIT_LOG "launcher: %s\n", said.c_str());
    if (u::active_sources().keys.empty()) std::printf(REKIT_LOG "launcher: catalog: sources.json lists no key: no fetched catalog is taken\n");
    if (!h.write_dir.empty()) read_learned(h.write_dir);
  }
  const char* start = check_run ? sdlfe::family::env("CATALOG_START") : nullptr;  // checks: "late" or "none" (header)
  if (start && (std::strcmp(start, "late") == 0 || std::strcmp(start, "none") == 0)) {
    std::printf(REKIT_LOG "launcher: catalog: the start's fetch %s (%s)\n", start[0] == 'l' ? "left to the launcher's own" : "not made", sdlfe::family::var("CATALOG_START").c_str());
  } else if (check_run && sdlfe::live_check()) {  // a release checked without a window: the real addresses, https only
    std::printf(REKIT_LOG "launcher: catalog: a live check: the real addresses asked\n");
    fetch(h, false);
  } else if (check_run && (sdlfe::family::env("CATALOG_URL") || sdlfe::family::env("SOURCES_FILE"))) {
    fetch(h, true);
  } else if (check_run) {
    std::printf(REKIT_LOG "launcher: catalog: not asked in a check run\n");
  }
  const core::BuiltInList& builtin = u::builtin_list();
  const int mine = builtin.catalog().revision;
  bool not_signed = false;
  const std::optional<core::SignedList> cached = signed_cache(h.write_dir, &not_signed);
  if (not_signed) std::printf(REKIT_LOG "launcher: catalog: the cache is not signed: not used\n");
  const std::optional<core::FetchedList> fetched = cached ? read(*cached, h.version, "the cache") : std::nullopt;
  const core::Revisions::Kind kind = g_revisions.at_start(fetched ? &*fetched : nullptr, builtin);
  const bool from_cache = kind == core::Revisions::kNewer, same = kind == core::Revisions::kSame;
  core::UsableCatalog c(builtin);
  if (!fetched) {
    std::printf(REKIT_LOG "launcher: catalog: the built-in one (revision %d)\n", mine);
  } else if (same) {
    c = core::UsableCatalog(builtin, *fetched);
    std::printf(REKIT_LOG "launcher: catalog: the built-in one (revision %d), with the fetched one's newest releases\n", mine);
  } else if (!from_cache) {
    std::printf(REKIT_LOG "launcher: catalog: the cache's revision %d is not newer than the built-in %d: the built-in one\n", fetched->revision(), mine);
  } else {
    std::vector<std::string> ignored;
    c = core::UsableCatalog(builtin, *fetched, &ignored);
    say_left_out("the cache", ignored);
    refresh_kept(h, *fetched);
  }
  const bool put_back = put_back_kept(h, &c);
  if (!from_cache && !same && !put_back) {
  } else if (!u::use_catalog(c)) {
    std::printf(REKIT_LOG "launcher: catalog: the built-in one (the games were looked up already)\n");
  } else {
    if (same) g_revisions.same_taken();
    if (from_cache) {
      std::lock_guard<std::mutex> lock(g_used_mutex);
      g_used = cached;
    }
    if (from_cache) std::printf(REKIT_LOG "launcher: catalog: revision %d, fetched (%d games)\n", fetched->revision(), u::game_count());
    else if (put_back) std::printf(REKIT_LOG "launcher: catalog: the built-in one and the kept entries (%d games)\n", u::game_count());
  }
  if (!h.write_dir.empty()) check_cached_art(h);
  say_in_use(h.write_dir);
}

bool may_fetch(bool check_run, bool* allow_file) {
  const bool stand_in = sdlfe::family::env("CATALOG_URL") || sdlfe::family::env("SOURCES_FILE");
  *allow_file = check_run ? stand_in && !sdlfe::live_check() : sdlfe::family::env("CATALOG_URL") != nullptr;
  return !check_run || sdlfe::live_check() || stand_in;
}

int in_use_revision() { return g_revisions.in_use(); }

bool apply_newer(const Here& h) {
  const std::optional<core::SignedList> cached = signed_cache(h.write_dir);
  const std::optional<core::FetchedList> fetched = cached ? read(*cached, h.version, "the cache") : std::nullopt;
  if (!fetched || !g_revisions.while_open(*fetched, u::builtin_list())) return false;  // tried once, whatever comes of it
  std::vector<std::string> ignored;
  core::UsableCatalog c(u::builtin_list(), *fetched, &ignored);
  say_left_out("the cache", ignored);
  refresh_kept(h, *fetched);
  put_back_kept(h, &c);
  if (!u::replace_catalog(c)) {
    std::printf(REKIT_LOG "launcher: catalog: revision %d not put in use: it lacks a game the launcher knows\n", fetched->revision());
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(g_used_mutex);
    g_used = cached;
  }
  std::printf(REKIT_LOG "launcher: catalog: revision %d in use (fetched while open, %d games)\n", fetched->revision(), u::game_count());
  check_cached_art(h);
  say_in_use(h.write_dir);
  return true;
}

std::vector<std::string> addresses(const std::vector<std::string>& catalogs, const std::vector<std::string>& shipped) {
  std::vector<std::string> out;
  for (const std::vector<std::string>* l : {&catalogs, &shipped})
    for (const std::string& s : *l)
      if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
  return out;
}

}  // namespace sdlfe::catalog
