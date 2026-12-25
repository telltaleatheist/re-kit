#include "core/catalog.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <utility>

#include "rekit/sign.h"

namespace sdlfe::core {

using rekit::Catalog;
using rekit::CatalogFamily;
using rekit::CatalogGame;

std::optional<SignedList> signed_list(std::string text, std::string sig, const std::vector<std::string>& keys) {
  if (rekit::signed_by(text, sig, keys).empty()) return std::nullopt;
  return SignedList(std::move(text), std::move(sig));
}

namespace {

// A file name the launcher may fetch and keep beside the catalog: letters, digits, '_', '-', '.', ending .png.
bool plain_png(const std::string& n) {
  if (n.size() < 5 || n.size() > 64 || n.compare(n.size() - 4, 4, ".png") != 0 || n.find("..") != std::string::npos) return false;
  for (char c : n)
    if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-' && c != '.') return false;
  return true;
}

// A name a fetched entry puts in a path (its key, its program, its assets): letters, digits and `extra`, no "..".
bool plain_name(const std::string& n, const char* extra) {
  if (n.empty() || n.size() > 96 || n.find("..") != std::string::npos) return false;
  for (char c : n)
    if (!std::isalnum(static_cast<unsigned char>(c)) && !std::strchr(extra, c)) return false;
  return true;
}

// A repo of the family's own owner, "<owner>/name" or its name alone: cut to its name.
bool own_repo(std::string* repo, const std::string& owner) {
  const size_t slash = repo->find('/');
  if (slash != std::string::npos && repo->substr(0, slash) != owner) return false;
  if (slash != std::string::npos) *repo = repo->substr(slash + 1);
  bool plain = !repo->empty() && repo->find("..") == std::string::npos;
  for (char c : *repo) plain = plain && (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.');
  return plain;
}

}  // namespace

bool read_entries(const std::string& json, const ListRules& r, Catalog* out, std::vector<std::string>* ignored, std::string* why) {
  ignored->clear();
  if (!rekit::read_catalog(json, out, why, ignored, r.checks)) return false;
  std::vector<CatalogGame> kept;
  const std::string &owner = r.owner, &launcher_version = r.launcher;
  if (std::string& repo = out->launcher_next.repo; !repo.empty()) {  // BT-206: the same rule as a game's repo
    const std::string said = repo;
    if (!own_repo(&repo, owner)) {
      ignored->push_back("launcher next: its repo " + said + " is not a repo under " + owner + " (left out)");
      out->launcher_next = {};
    }
  }
  for (CatalogGame& g : out->games) {
    const std::string where = "games (" + g.key + "): ";
    if (const std::string said = g.repo; !own_repo(&g.repo, owner)) {
      ignored->push_back(where + "its repo " + said + (said.find('/') != std::string::npos && said.rfind(owner + "/", 0) != 0 ? " is not under " + owner : " is not a repo's name"));
      continue;
    }
    bool plain = plain_name(g.key, "_-") && plain_name(g.program, "_-") && plain_name(g.tag_prefix, "_-.");
    for (const std::string& asset : g.asset) plain = plain && plain_name(asset, "_-.{}");
    if (!plain) {
      ignored->push_back(where + "its key, program, tag prefix or an asset is not a plain name");
      continue;
    }
    if (upgrades::update::release_version(launcher_version) && upgrades::update::compare_versions(g.min_launcher, launcher_version) > 0) {
      ignored->push_back(where + "it needs launcher " + g.min_launcher + " or newer (this is " + launcher_version + ")");
      continue;
    }
    if (!plain_png(g.badge) || (!g.heading_badge.empty() && !plain_png(g.heading_badge)) || (!g.card.empty() && !plain_png(g.card)) ||
        (!g.cover.empty() && !plain_png(g.cover)) || (!g.banner.empty() && !plain_png(g.banner))) {
      ignored->push_back(where + "its art is not a plain .png name");
      continue;
    }
    bool sums = true;
    for (const auto& [art, sum] : {std::pair<const std::string*, std::string*>{&g.badge, &g.badge_sha256}, {&g.heading_badge, &g.heading_badge_sha256},
                                   {&g.card, &g.card_sha256}, {&g.cover, &g.cover_sha256}, {&g.banner, &g.banner_sha256}})
      if (!sum->empty() && (art->empty() || !rekit::is_key_hex(sum))) sums = false;  // 64 hex digits, lower-cased
    if (!sums) {
      ignored->push_back(where + "an art's sha256 is not 64 hex digits, or names no art");
      continue;
    }
    kept.push_back(std::move(g));
  }
  out->games = std::move(kept);
  return true;
}

Catalog merge_lists(const Catalog& builtin, const Catalog& fetched, std::vector<std::string>* ignored) {
  if (fetched.revision < builtin.revision) return builtin;
  Catalog out = builtin;
  out.launcher_next = fetched.launcher_next;
  out.launcher_pages = fetched.launcher_pages;
  out.launcher_banner = fetched.launcher_banner;
  out.launcher_latest = fetched.launcher_latest;  // the newest releases (BT-97): a fetched one's, the built-in has none
  if (fetched.revision == builtin.revision) {  // the built-in is the live one less its latest entries (check_catalog.py)
    for (CatalogGame& g : out.games)
      for (const CatalogGame& f : fetched.games)
        if (f.key == g.key && f.tag_prefix == g.tag_prefix && f.repo == g.repo) g.latest = f.latest;
    return out;
  }
  out.revision = fetched.revision;
  if (fetched.has_homes) out.has_homes = true, out.homes = fetched.homes;
  out.catalog_sources = fetched.catalog_sources, out.next_keys = fetched.next_keys, out.revoked_keys = fetched.revoked_keys;
  out.counts = fetched.counts;
  out.report = fetched.report;
  out.featured = fetched.featured;
  for (const CatalogFamily& f : fetched.families) {
    auto at = std::find_if(out.families.begin(), out.families.end(), [&](const CatalogFamily& o) { return o.key == f.key; });
    if (at != out.families.end()) *at = f;
    else out.families.push_back(f);
  }
  for (const CatalogGame& g : fetched.games) {
    const bool family = std::any_of(out.families.begin(), out.families.end(), [&](const CatalogFamily& o) { return o.key == g.family; });
    if (!family) {
      if (ignored) ignored->push_back("games (" + g.key + "): its family " + g.family + " is not listed");
      continue;
    }
    auto at = std::find_if(out.games.begin(), out.games.end(), [&](const CatalogGame& o) { return o.key == g.key; });
    if (at == out.games.end()) out.games.push_back(g);
    else if (const std::string folder = at->folder; (*at = g).folder.empty()) at->folder = folder;  // a list that gives none: this launcher's own (BT-204)
  }
  std::stable_sort(out.games.begin(), out.games.end(), [](const CatalogGame& a, const CatalogGame& b) { return a.order < b.order; });
  std::stable_sort(out.families.begin(), out.families.end(), [](const CatalogFamily& a, const CatalogFamily& b) { return a.order < b.order; });
  return out;
}

std::optional<FetchedList> FetchedList::read(const SignedList& l, const ListRules& r, std::vector<std::string>* ignored, std::string* why) {
  FetchedList f(l);
  if (!read_entries(l.text(), r, &f.c_, ignored, why)) return std::nullopt;
  return f;
}

std::optional<KeptEntry> KeptEntry::from(const FetchedList& l, const std::string& key) { return of(l.catalog(), key); }

std::optional<KeptEntry> KeptEntry::without_downloads(const std::string& key, const std::string& text, const ListRules& r,
                                                      std::vector<std::string>* ignored, std::string* why) {
  Catalog c;
  why->clear();
  if (!read_entries(text, r, &c, ignored, why)) return std::nullopt;
  std::optional<KeptEntry> k = of(c, key);
  if (!k) return k;
  CatalogGame& g = k->game_;
  g.repo.clear();  // no releases to ask (upgrades::update::no_downloads)
  g.latest = {}, g.original.clear(), g.compact.clear(), g.windows_setup.clear(), g.credit_url.clear();
  for (int p = 0; p < 3; ++p) g.asset[p].clear(), g.file[p].clear();
  g.state = CatalogGame::kRemoved;
  return k;
}

std::optional<KeptEntry> KeptEntry::of(const Catalog& c, const std::string& key) {
  const auto g = std::find_if(c.games.begin(), c.games.end(), [&](const CatalogGame& x) { return x.key == key; });
  if (g == c.games.end()) return std::nullopt;
  KeptEntry k;
  k.game_ = *g;
  for (const CatalogFamily& f : c.families)
    if (f.key == g->family) k.family_ = f;
  return k;
}

namespace {
const auto by_order = [](const auto& a, const auto& b) { return a.order < b.order; };
}

bool UsableCatalog::holds(const std::string& key) const {
  return std::any_of(c_.games.begin(), c_.games.end(), [&](const CatalogGame& g) { return g.key == key; });
}

bool UsableCatalog::put_back(const KeptEntry& k) {
  if (holds(k.game_.key)) return false;
  if (std::none_of(c_.families.begin(), c_.families.end(), [&](const CatalogFamily& f) { return f.key == k.game_.family; })) {
    if (!k.family_) return false;
    c_.families.push_back(*k.family_);
  }
  c_.games.push_back(k.game_);
  std::stable_sort(c_.games.begin(), c_.games.end(), by_order);
  std::stable_sort(c_.families.begin(), c_.families.end(), by_order);
  return true;
}

void CatalogInUse::use(std::unique_ptr<Now> n) {
  for (const CatalogGame* e : n->by_game) n->info.push_back({e->key.c_str(), e->name.c_str(), e->repo.c_str(), e->tag_prefix.c_str(), e->program.c_str()});
  all_.push_back(std::move(n));
  now_.store(all_.back().get(), std::memory_order_release);
}

namespace {
const CatalogGame* game_of(const Catalog& c, const std::string& key) {
  const CatalogGame* e = nullptr;
  for (const CatalogGame& g : c.games)
    if (g.key == key) e = &g;
  return e;
}
void add_others(CatalogInUse::Now* n) {
  for (const CatalogGame& g : n->catalog.games)
    if (std::none_of(n->by_game.begin(), n->by_game.end(), [&](const CatalogGame* e) { return e->key == g.key; })) n->by_game.push_back(&g);
}
}  // namespace

bool CatalogInUse::start(const UsableCatalog& c, const std::vector<std::string>& known, std::string* missing) {
  std::lock_guard<std::mutex> lock(m_);
  if (now()) return false;
  auto n = std::make_unique<Now>(Now{c.catalog(), {}, {}});
  for (const std::string& k : known) {
    const CatalogGame* e = game_of(n->catalog, k);
    if (!e) {
      if (missing) *missing = k;
      return false;
    }
    n->by_game.push_back(e);
  }
  add_others(n.get());
  use(std::move(n));
  return true;
}

bool CatalogInUse::replace(const UsableCatalog& c, const std::vector<std::string>& known) {
  if (!now()) return start(c, known);
  std::lock_guard<std::mutex> lock(m_);
  const Now* old = now();
  auto n = std::make_unique<Now>(Now{c.catalog(), {}, {}});
  for (const CatalogGame* e : old->by_game)
    if (!game_of(n->catalog, e->key)) n->catalog.games.push_back(*e);
  std::stable_sort(n->catalog.games.begin(), n->catalog.games.end(), by_order);
  for (const CatalogGame* e : old->by_game) n->by_game.push_back(game_of(n->catalog, e->key));
  add_others(n.get());
  use(std::move(n));
  return true;
}

Revisions::Kind Revisions::at_start(const FetchedList* f, const BuiltInList& own) {
  const int mine = own.catalog().revision;
  const Kind k = !f || f->revision() < mine ? kOlder : f->revision() == mine ? kSame : kNewer;
  in_use_ = k == kNewer ? f->revision() : mine;
  return k;
}

bool Revisions::while_open(const FetchedList& f, const BuiltInList& own) {
  const int mine = own.catalog().revision;
  const bool same = f.revision() == mine && in_use_ == mine && !same_taken_;
  if (!same && (f.revision() <= in_use_ || f.revision() <= mine)) return false;
  if (same) same_taken_ = true;
  in_use_ = f.revision();
  return true;
}

}  // namespace sdlfe::core
