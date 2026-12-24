// The games list (docs/plan-launcher-core.md, 1.1): which ones may be put in use, and the one in use.
//
// Only a UsableCatalog can be put in use, and it is made of three things: the launcher's own list, lists whose signature
// checked, and the entries kept for games still here (without their downloads when unsigned). Nothing else makes one, so
// an unchecked list does not compile.
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "rekit/catalog.h"
#include "upgrades/update/games.h"

namespace sdlfe::core {
class BuiltInList;
}
namespace upgrades::update {
const sdlfe::core::BuiltInList& builtin_list();  // games.cpp: the family's, built in
}

namespace sdlfe::core {

class BuiltInList {
 public:
  const rekit::Catalog& catalog() const { return c_; }

 private:
  friend const BuiltInList& upgrades::update::builtin_list();
  explicit BuiltInList(rekit::Catalog c) : c_(std::move(c)) {}
  rekit::Catalog c_;
};

// A list's text signed by one of the keys it was checked against. Only signed_list makes one.
class SignedList {
 public:
  const std::string& text() const { return text_; }
  const std::string& signature() const { return sig_; }

 private:
  friend std::optional<SignedList> signed_list(std::string text, std::string sig, const std::vector<std::string>& keys);
  SignedList(std::string text, std::string sig) : text_(std::move(text)), sig_(std::move(sig)) {}
  std::string text_, sig_;
};
// The one check of a list's signature (rekit/sign.h); nothing when it is good for none of `keys`.
std::optional<SignedList> signed_list(std::string text, std::string sig, const std::vector<std::string>& keys);

// What a list that isn't built in must keep to (read_fetched_catalog's rules).
struct ListRules {
  std::string owner;     // the family's: its games' repos are under it
  std::string launcher;  // this launcher's version: an entry that needs a newer one is left out
  rekit::CatalogChecks checks;
};
bool read_entries(const std::string& json, const ListRules& r, rekit::Catalog* out, std::vector<std::string>* ignored, std::string* why);
// `fetched` over `own` (merged_catalog's rules).
rekit::Catalog merge_lists(const rekit::Catalog& own, const rekit::Catalog& fetched, std::vector<std::string>* ignored);

// A signed list, read.
class FetchedList {
 public:
  static std::optional<FetchedList> read(const SignedList& l, const ListRules& r, std::vector<std::string>* ignored, std::string* why);
  const SignedList& list() const { return list_; }
  const rekit::Catalog& catalog() const { return c_; }
  int revision() const { return c_.revision; }

 private:
  explicit FetchedList(const SignedList& l) : list_(l) {}
  SignedList list_;
  rekit::Catalog c_;
};

// The last entry of a game on this computer that later lists dropped, from the list kept for it (<cache>/kept/<key>.json
// and .sig; BT-230). Each is nothing when the list names no such game.
class KeptEntry {
 public:
  static std::optional<KeptEntry> from(const FetchedList& l, const std::string& key);
  // The list's signature isn't good: saved without one by an earlier launcher, by a key since revoked, or changed.
  // The game is still shown, played and uninstalled, but its entry comes without all that names something to fetch, and
  // as one removed from the list (not shown once it is gone from here). `why`: the text is no list.
  static std::optional<KeptEntry> without_downloads(const std::string& key, const std::string& text, const ListRules& r,
                                                    std::vector<std::string>* ignored, std::string* why);

 private:
  static std::optional<KeptEntry> of(const rekit::Catalog& c, const std::string& key);
  friend class UsableCatalog;
  KeptEntry() = default;
  rekit::CatalogGame game_;
  std::optional<rekit::CatalogFamily> family_;
};

class UsableCatalog {
 public:
  explicit UsableCatalog(const BuiltInList& own) : c_(own.catalog()) {}
  UsableCatalog(const BuiltInList& own, const FetchedList& f, std::vector<std::string>* ignored = nullptr)
      : c_(merge_lists(own.catalog(), f.catalog(), ignored)) {}
  // False: its key is there already, or its family is in neither.
  bool put_back(const KeptEntry& k);
  bool holds(const std::string& key) const;
  const rekit::Catalog& catalog() const { return c_; }

 private:
  friend struct TestCatalog;  // defined in test programs only (below)
  explicit UsableCatalog(rekit::Catalog c) : c_(std::move(c)) {}
  rekit::Catalog c_;
};

// The catalog in use. A game keeps its place in it (its Game) for the run; the ones replaced stay alive, as other threads
// may still read them. Any thread reads it.
class CatalogInUse {
 public:
  struct Now {
    rekit::Catalog catalog;
    std::vector<const rekit::CatalogGame*> by_game;
    std::vector<upgrades::update::GameInfo> info;
  };
  // The first one: `known`, the family's games, have the first places, in that order. False: one is in use already, or
  // `c` lacks a known game (`missing`).
  bool start(const UsableCatalog& c, const std::vector<std::string>& known, std::string* missing = nullptr);
  // A newer one while open: every game keeps its place, one it lacks its last entry, and new ones follow.
  bool replace(const UsableCatalog& c, const std::vector<std::string>& known);
  const Now* now() const { return now_.load(std::memory_order_acquire); }  // null: none yet

 private:
  void use(std::unique_ptr<Now> n);
  std::mutex m_;
  std::vector<std::unique_ptr<const Now>> all_;
  std::atomic<const Now*> now_{nullptr};
};

// Which signed list is taken, by its revision against the launcher's own and the one in use.
class Revisions {
 public:
  enum Kind { kOlder, kSame, kNewer };  // than the launcher's own. The same one: its newest releases alone (BT-176)
  Kind at_start(const FetchedList* f, const BuiltInList& own);  // null: none
  void same_taken() { same_taken_ = true; }                      // the start's kSame is in use
  // While open: newer than both, or the launcher's own not taken yet, once. True: it is the one in use now.
  bool while_open(const FetchedList& f, const BuiltInList& own);
  int in_use() const { return in_use_; }

 private:
  std::atomic<int> in_use_{0};
  bool same_taken_ = false;
};

#ifdef REKIT_TEST_BUILD
struct TestCatalog {
  static UsableCatalog any(rekit::Catalog c) { return UsableCatalog(std::move(c)); }
};
#endif

}  // namespace sdlfe::core

#ifdef REKIT_TEST_BUILD
namespace upgrades::update {
inline bool use_catalog(const Catalog& c) { return use_catalog(sdlfe::core::TestCatalog::any(c)); }
inline bool replace_catalog(const Catalog& c) { return replace_catalog(sdlfe::core::TestCatalog::any(c)); }
}  // namespace upgrades::update
#endif
