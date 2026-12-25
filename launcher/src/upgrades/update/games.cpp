#include "upgrades/update/games.h"
#include "core/catalog.h"
#include "frontend/sdl/family_games.h"
#include "frontend/sdl/family.h"
#include "frontend/sdl/run_log.h"
#include "upgrades/update/whats_new.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <tuple>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "upgrades/update/json_reader.h"
#include "upgrades/update/sources.h"

namespace upgrades::update {

// games.json as built in (games_catalog.cpp, written from it by CMake).
extern const char kBuiltinCatalog[];

namespace {

using detail::Json;

// The catalog's key of each known game, in place order (the family's, family_games.h).
std::vector<std::string> known_keys() {
  std::vector<std::string> k;
  for (const sdlfe::family::KnownGame& g : sdlfe::family::known_games()) k.push_back(g.key);
  return k;
}

// Never destroyed: a thread may still read it as the program ends.
sdlfe::core::CatalogInUse& in_use() {
  static auto& c = *new sdlfe::core::CatalogInUse;
  return c;
}

const sdlfe::core::CatalogInUse::Now& active() {
  std::string missing;
  if (!in_use().now() && !in_use().start(sdlfe::core::UsableCatalog(builtin_list()), known_keys(), &missing) && !missing.empty()) {
    std::printf("the built-in games catalog (games.json) has no %s\n", missing.c_str());  // a build's own data: the catalog test stops this first
    sdlfe::RunLog::end(1);
  }
  return *in_use().now();
}

}  // namespace

// Checks name file:/// addresses (a stand-in catalog or release): MW3_GAMES_API or MW3_SOURCES_FILE set; downloads
// MW3_GAMES_API alone.
static rekit::CatalogChecks catalog_checks() {
  rekit::CatalogChecks c;
  c.file_addresses = sdlfe::family::env("GAMES_API") || sdlfe::family::env("SOURCES_FILE");
  c.file_downloads = sdlfe::family::env("GAMES_API") != nullptr;
  return c;
}

bool parse_catalog(const std::string& json, Catalog* out, std::string* why) { return rekit::read_catalog(json, out, why, nullptr, catalog_checks()); }

sdlfe::core::ListRules list_rules(const std::string& launcher_version) { return {catalog_owner(), launcher_version, catalog_checks()}; }

bool read_fetched_catalog(const std::string& json, const std::string& launcher_version, Catalog* out,
                          std::vector<std::string>* ignored, std::string* why) {
  return sdlfe::core::read_entries(json, list_rules(launcher_version), out, ignored, why);
}

Catalog merged_catalog(const Catalog& builtin, const Catalog& fetched, std::vector<std::string>* ignored) {
  return sdlfe::core::merge_lists(builtin, fetched, ignored);
}

std::string featured_key(const std::vector<Catalog::Featured>& featured, const std::string& today,
                         const std::vector<std::string>& shown) {
  for (const Catalog::Featured& f : featured)
    if ((f.until.empty() || today <= f.until) && std::find(shown.begin(), shown.end(), f.key) != shown.end()) return f.key;
  return {};
}

std::string today_date() {
  if (const char* t = sdlfe::family::env("TODAY"); t && rekit::catalog_date(t)) return t;
  const std::time_t now = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &now);
#else
  localtime_r(&now, &tm);
#endif
  char d[16];
  std::strftime(d, sizeof d, "%Y-%m-%d", &tm);
  return d;
}

std::string catalog_owner() {
  return sdlfe::family::get().owner;
}

// MW3_BUILTIN_CATALOG_FILE (checks): a fixed built-in read from that file in place of the shipped one, so the checks
// do not follow the live catalog the shipped copy is refreshed from at each release (tests/fixtures).
const std::string& builtin_catalog_text() {
  static const std::string text = [] {
    if (const char* file = sdlfe::family::env("BUILTIN_CATALOG_FILE"); file && *file) {
      std::ifstream f(file, std::ios::binary);
      std::string t((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
      if (!t.empty()) return t;
    }
    return std::string(kBuiltinCatalog);
  }();
  return text;
}

const char* shipped_catalog_text() { return kBuiltinCatalog; }

const sdlfe::core::BuiltInList& builtin_list() {
  static const sdlfe::core::BuiltInList c([] {
    Catalog out;
    std::string why;
    if (!parse_catalog(builtin_catalog_text(), &out, &why)) {  // a build's own data: the catalog test stops this first
      std::printf("the built-in games catalog (games.json) cannot be read: %s\n", why.c_str());
      sdlfe::RunLog::end(1);
    }
    return out;
  }());
  return c;
}
const Catalog& builtin_catalog() { return builtin_list().catalog(); }

bool use_catalog(const sdlfe::core::UsableCatalog& c) { return in_use().start(c, known_keys()); }
bool replace_catalog(const sdlfe::core::UsableCatalog& c) { return in_use().replace(c, known_keys()); }

const Catalog& active_catalog() { return active().catalog; }
const std::vector<CatalogHome>& active_homes() { return active().catalog.homes; }
int game_count() { return static_cast<int>(active().by_game.size()); }
Game game_at(int i) { return static_cast<Game>(i); }

bool game_of_key(const std::string& key, Game* g) {
  const auto& a = active();
  for (size_t i = 0; i < a.by_game.size(); ++i)
    if (a.by_game[i]->key == key) return *g = static_cast<Game>(i), true;
  return false;
}

const CatalogGame& catalog_game(Game g) {
  const auto& a = active();
  const size_t i = static_cast<size_t>(g);
  if (i >= a.by_game.size()) {
    std::fprintf(stderr, "games catalog: no game %zu this run (%zu)\n", i, a.by_game.size());
    std::abort();
  }
  return *a.by_game[i];
}

const GameInfo& game_info(Game g) {
  (void)catalog_game(g);  // the same check
  return active().info[static_cast<size_t>(g)];
}

bool game_tag(Game g, const std::string& tag) {
  const std::string prefix = game_info(g).prefix;
  if (tag.rfind(prefix, 0) != 0) return false;
  // The rest as package_tag reads a bare vX.Y.Z.
  return package_tag("v" + tag.substr(prefix.size()));
}


std::vector<std::string> catalog_asset_names(const CatalogGame& c, const std::string& tag, Platform p) {
  std::vector<std::string> out;
  if (!c.file[static_cast<int>(p)].empty()) out.push_back(rekit::release_file_name(c.file[static_cast<int>(p)], tag));
  const std::string old = rekit::release_file_name(c.asset[static_cast<int>(p)], tag);
  if (out.empty() || out[0] != old) out.push_back(old);
  return out;
}

std::vector<std::string> game_asset_names(Game g, const std::string& tag, Platform p) { return catalog_asset_names(catalog_game(g), tag, p); }
std::string game_asset_name(Game g, const std::string& tag, Platform p) { return game_asset_names(g, tag, p).front(); }

const Asset* release_asset(const Release& r, const std::vector<std::string>& names) {
  for (const std::string& want : names)
    for (const Asset& a : r.assets)
      if (a.name == want && !a.url.empty()) return &a;
  return nullptr;
}

const Asset* game_asset(Game g, const Release& r, Platform p) { return release_asset(r, game_asset_names(g, r.tag, p)); }

std::vector<CatalogGame::Original> original_sources(const CatalogGame& g, const std::string& installed) {
  std::vector<CatalogGame::Original> out = g.original;
  const bool known = release_version(game_version(installed));
  for (const CatalogGame::Original& c : g.compact)
    if (c.game_min.empty() || (known && compare_game(installed, c.game_min) >= 0)) out.push_back(c);
  return out;
}

const Release* newest_game(Game g, const std::vector<Release>& releases, Platform p) {
  const Release* best = nullptr;
  for (const Release& r : releases)
    if (!r.draft && !r.prerelease && game_tag(g, r.tag) && game_asset(g, r, p) && (!best || compare_game(r.tag, best->tag) > 0))
      best = &r;
  return best;
}

std::string installed_text(const InstalledGame& in) {
  return "# Installed by the " + sdlfe::family::get().launcher + ". This folder is the launcher's: UPDATE replaces it.\n"
         "game=" + in.game + "\ntag=" + in.tag + "\nfile=" + in.file + "\nsha256=" + in.sha256 + "\nfrom=" + in.from + "\n";
}

bool parse_installed(const std::string& text, InstalledGame* out) {
  *out = {};
  size_t at = 0;
  while (at < text.size()) {
    const size_t nl = text.find('\n', at);
    std::string line = text.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
    at = nl == std::string::npos ? text.size() : nl + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t eq = line.find('=');
    if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
    const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
    if (k == "game") out->game = v;
    else if (k == "tag") out->tag = v;
    else if (k == "file") out->file = v;
    else if (k == "sha256") out->sha256 = v;
    else if (k == "from") out->from = v;
  }
  return !out->game.empty();
}

const Asset* GameCheck::asset() const {
  for (int i = 0; i < game_count(); ++i)
    if (const Game g = game_at(i); game_tag(g, release.tag))
      if (const Asset* a = game_asset(g, release, platform)) return a;
  return nullptr;
}

GameCheck judge_game(Game g, const std::string& installed, const std::vector<Answer>& answers, Platform p) {
  GameCheck c;
  c.platform = p;
  const std::string name = game_info(g).name;
  const Homes h = read_homes(answers);
  if (h.read == 0) {  // every home failed: the first one's reason
    c.kind = GameCheck::kFailed;
    if (!h.failed) c.words = "Could not check for " + name + ".";
    else if (!h.parse_error.empty()) c.words = "Could not check for " + name + ": " + h.parse_error + ".";
    else c.words = "Could not reach the releases of " + name + (h.failed->fetch_error.empty() ? std::string(".") : ": " + h.failed->fetch_error + ".");
    return c;
  }
  c.notes = collect_notes(h.releases, [g](const Release& r) { return game_tag(g, r.tag); });
  const Release* newest = newest_game(g, h.releases, p);
  if (!newest) {
    c.kind = GameCheck::kNoRelease;
    for (const Platform o : {Platform::kWindows, Platform::kMac, Platform::kLinux}) c.other_system = c.other_system || newest_game(g, h.releases, o);
    c.words = "No release of " + name + " for this computer yet.";
    return c;
  }
  c.release = with_homes(h, newest->tag, [g, p](const Release& r) { return game_asset(g, r, p) != nullptr; });
  if (installed.empty() || compare_game(newest->tag, installed) > 0) {
    c.kind = GameCheck::kNewer;
    c.words = installed.empty() ? name + " " + game_version(newest->tag) + " can be installed."
                                : name + " " + game_version(newest->tag) + " is out (installed: " + game_version(installed) + ").";
  } else {
    c.kind = GameCheck::kUpToDate;
    c.words = name + " " + game_version(installed) + " is the newest.";
  }
  return c;
}

Release latest_release(const Latest& l, const std::vector<CatalogHome>& homes, const std::string& repo) {
  Release r;
  bool any = false;
  for (const CatalogHome& h : homes) {
    if (h.downloads.empty()) continue;
    std::vector<Asset> assets;
    for (const Latest::File& f : l.files) {
      std::string url = h.downloads;
      for (const auto& [mark, value] : {std::pair<std::string, std::string>{"{repo}", repo}, {"{tag}", l.tag}, {"{name}", f.name}})
        if (const size_t at = url.find(mark); at != std::string::npos) url.replace(at, mark.size(), value);
      assets.push_back({f.name, url, f.size, f.sha256, f.unpacked, f.small_file});
    }
    if (!any) r.assets = std::move(assets), r.first_home = &h == &homes.front(), any = true;
    else r.other_homes.push_back(std::move(assets)), r.other_unsigned_sums.push_back(false);
  }
  if (any) r.tag = l.tag, r.notes = l.notes;
  return r;
}

bool judge_latest(Game g, const std::string& installed, Platform p, GameCheck* out) {
  const CatalogGame& e = catalog_game(g);
  if (e.latest.tag.empty() || (!installed.empty() && compare_game(installed, e.latest.tag) > 0)) return false;
  GameCheck c;
  c.platform = p;
  c.release = latest_release(e.latest, active_homes(), e.repo);
  if (c.release.tag.empty() || !game_asset(g, c.release, p)) return false;
  const std::string name = game_info(g).name;
  c.notes.push_back({e.latest.tag, e.latest.notes});
  c.from_catalog = true;
  if (installed.empty() || compare_game(e.latest.tag, installed) > 0) {
    c.kind = GameCheck::kNewer;
    c.words = installed.empty() ? name + " " + game_version(e.latest.tag) + " can be installed."
                                : name + " " + game_version(e.latest.tag) + " is out (installed: " + game_version(installed) + ").";
  } else {
    c.kind = GameCheck::kUpToDate;
    c.words = name + " " + game_version(installed) + " is the newest.";
  }
  *out = std::move(c);
  return true;
}

std::string next_id(const LauncherNext& n) {
  std::string id = n.release.tag;
  if (!id.empty())
    for (const Latest::File& f : n.release.files) id += " " + f.sha256;
  return id;
}

bool judge_launcher_next(const std::string& current, Platform p, Verdict* out, std::string* why, std::string* too_old) {
  const LauncherNext& n = active_catalog().launcher_next;
  const auto& fam = sdlfe::family::get();
  why->clear(), too_old->clear();
  if (n.release.tag.empty() || fam.self_repos.empty()) return false;
  if (const std::string& l = active_catalog().launcher_latest.tag; !l.empty() && compare_versions(n.release.tag, l) <= 0)
    return *why = n.release.tag + " is not newer than " + l, false;
  if (release_version(current) && compare_versions(current, n.release.tag) > 0) return false;
  Verdict v;
  v.release = latest_release(n.release, active_homes(), n.repo.empty() ? fam.self_repos.front() : n.repo);
  v.release.next = next_id(n);
  if (v.release.tag.empty()) return *why = "no home has a downloads address", false;
  if (!platform_asset(v.release, p)) return *why = n.release.tag + " has no file for this computer", false;
  v.notes.push_back({n.release.tag, n.release.notes});
  if (release_version(current) && compare_versions(n.release.tag, current) <= 0) {
    v.kind = Verdict::kUpToDate;
    v.words = "This is the newest " + fam.product + " (" + plain_version(current) + ").";
    return *out = std::move(v), true;
  }
  const std::string& needs = p == Platform::kWindows ? n.needs_windows : p == Platform::kMac ? n.needs_mac : n.needs_linux;
  const std::string here = system_version();
  if (const Fits f = system_fits(needs, here); f != Fits::kYes) {
    *why = n.release.tag + " needs " + (needs.empty() ? "a system it doesn't name" : needs) + ", this is " + (here.empty() ? "unknown" : here);
    if (f == Fits::kTooOld) *too_old = too_old_words(plain_version(n.release.tag), needs, here, p);
    return false;
  }
  v.kind = Verdict::kNewer;
  v.words = fam.product + " " + plain_version(n.release.tag) + " is out (this is " + plain_version(current) + ").";
  return *out = std::move(v), true;
}

bool judge_launcher_latest(const std::string& current, Platform p, Verdict* out) {
  const Latest& l = active_catalog().launcher_latest;
  if (l.tag.empty() || sdlfe::family::get().self_repos.empty() || (release_version(current) && compare_versions(current, l.tag) > 0)) return false;
  Verdict v;
  v.release = latest_release(l, active_homes(), sdlfe::family::get().self_repos.front());
  if (v.release.tag.empty() || !package_tag(v.release.tag) || !platform_asset(v.release, p)) return false;
  v.notes.push_back({l.tag, l.notes});
  if (!release_version(current) || compare_versions(l.tag, current) > 0) {
    v.kind = Verdict::kNewer;
    v.words = sdlfe::family::get().product + " " + plain_version(l.tag) + " is out (this is " + plain_version(current) + ").";
  } else {
    v.kind = Verdict::kUpToDate;
    v.words = "This is the newest " + sdlfe::family::get().product + " (" + plain_version(current) + ").";
  }
  *out = std::move(v);
  return true;
}

std::string size_words(uint64_t bytes) {
  const uint64_t mb = (bytes + 512 * 1024) / (1024 * 1024);
  return mb == 0 ? std::string("under 1 MB") : std::to_string(mb) + " MB";
}

}  // namespace upgrades::update
