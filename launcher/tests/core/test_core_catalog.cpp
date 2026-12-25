// Which games list may be used, and the one in use, with no launcher (docs/plan-launcher-core.md, step 5).
#include <type_traits>

#include "check.h"
#include "core/catalog.h"
#include "test_keys.h"

using namespace sdlfe::core;
using rekit::Catalog;
using rekit::CatalogGame;

namespace {
std::string game(const std::string& key, int order, const std::string& words, const std::string& family = "zephyr", const std::string& repo = "") {
  return "{\"key\": \"" + key + "\", \"family\": \"" + family + "\", \"order\": " + std::to_string(order) + ", \"state\": \"released\", \"name\": \"" + words +
         "\", \"title\": \"" + words + "\", \"heading\": \"" + words + "\", \"button\": \"" + words + "\", \"description\": \"" + words + "\", \"repo\": \"" +
         (repo.empty() ? key : repo) + "\", \"tag_prefix\": \"" + key + "-v\", \"program\": \"" + key +
         "\", \"assets\": {\"windows\": \"W-{tag}.zip\", \"mac\": \"M-{tag}.dmg\", \"linux\": \"L-{tag}.AppImage\"}, \"min_launcher\": \"1.5.2\", \"badge\": \"b.png\"}";
}
std::string list(int revision, const std::vector<std::string>& games, const std::vector<std::string>& families = {"zephyr"}) {
  std::string g, f;
  for (const std::string& x : games) g += (g.empty() ? "" : ", ") + x;
  for (const std::string& x : families) f += (f.empty() ? "" : ", ") + ("{\"key\": \"" + x + "\", \"name\": \"" + x + "\", \"order\": 1}");
  return "{\"catalog\": 1, \"revision\": " + std::to_string(revision) + ", \"homes\": [{\"key\": \"gh\", \"releases\": \"https://example.invalid/{repo}?per_page={count}\", "
         "\"order\": 1}], \"families\": [" + f + "], \"games\": [" + g + "]}";
}
const ListRules kRules{"kites", "3.0.0", {}};

// Signed by the test key 1, read with nothing left out.
FetchedList fetched(const std::string& text) {
  std::vector<std::string> ignored;
  std::string why;
  const auto l = signed_list(text, test_keys::sign(text, 1), {test_keys::public_key(1)});
  auto f = FetchedList::read(l.value(), kRules, &ignored, &why);
  EXPECT(f && ignored.empty());
  return f.value();
}
std::string places(const CatalogInUse& c) {
  std::string s;
  for (size_t i = 0; c.now() && i < c.now()->by_game.size(); ++i) s += (s.empty() ? "" : " ") + std::string(c.now()->info[i].key) + "=" + c.now()->by_game[i]->name;
  return s;
}
}  // namespace

// The family's own list, as games.cpp gives it: revision 5, a kite and a glider.
const BuiltInList& upgrades::update::builtin_list() {
  static const BuiltInList l([] {
    Catalog c;
    std::string why;
    EXPECT(rekit::read_catalog(list(5, {game("kite", 1, "Kite"), game("glider", 2, "Glider")}), &c, &why, nullptr));
    return c;
  }());
  return l;
}
namespace {
const BuiltInList& own() { return upgrades::update::builtin_list(); }

// A list no one checked is none of the types that lead to the one in use.
static_assert(!std::is_constructible_v<SignedList, std::string, std::string>);
static_assert(!std::is_constructible_v<FetchedList, Catalog> && !std::is_constructible_v<FetchedList, std::string>);
static_assert(!std::is_constructible_v<BuiltInList, Catalog> && !std::is_constructible_v<UsableCatalog, Catalog>);
static_assert(!std::is_default_constructible_v<KeptEntry> && !std::is_constructible_v<KeptEntry, CatalogGame>);
}  // namespace

TEST(launcher_core_catalog_only_a_signed_list_is_one) {
  const std::string text = list(6, {game("kite", 1, "Kite")});
  const std::string one = test_keys::public_key(1), two = test_keys::public_key(2);
  const auto l = signed_list(text, test_keys::sign(text, 1), {two, one});
  EXPECT(l && l->text() == text && l->signature() == test_keys::sign(text, 1));
  EXPECT(!signed_list(text, test_keys::sign(text, 1), {two}));        // another key's
  EXPECT(!signed_list(text, test_keys::sign(text, 1), {}));
  EXPECT(!signed_list(text, "", {one}));
  EXPECT(!signed_list(text + " ", test_keys::sign(text, 1), {one}));  // another text's

  // Signed isn't enough: a repo of someone else's is left out, and what is no list is none.
  std::vector<std::string> ignored;
  std::string why;
  const std::string theirs = list(6, {game("kite", 1, "Kite", "zephyr", "someone/kite"), game("glider", 2, "Glider", "zephyr", "kites/glider")});
  const auto f = FetchedList::read(*signed_list(theirs, test_keys::sign(theirs, 1), {one}), kRules, &ignored, &why);
  EXPECT(f && f->catalog().games.size() == 1 && f->catalog().games[0].key == "glider" && ignored.size() == 1);
  EXPECT(!FetchedList::read(*signed_list("<html>", test_keys::sign("<html>", 1), {one}), kRules, &ignored, &why) && !why.empty());
}

TEST(launcher_core_catalog_games_keep_their_places) {
  CatalogInUse use;
  std::string missing;
  EXPECT(!use.start(UsableCatalog(own()), {"glider", "balloon"}, &missing) && missing == "balloon" && !use.now());
  // The known games first, in the family's order, then the others by the list's: more than ten.
  std::vector<std::string> games = {game("kite", 1, "Kite"), game("glider", 2, "Glider")};
  for (int k = 0; k < 12; ++k) games.push_back(game("g" + std::to_string(k), 20 - k, "G"));
  EXPECT(use.start(UsableCatalog(own(), fetched(list(6, games))), {"glider", "kite"}));
  EXPECT(use.now()->by_game.size() == 14 && places(use).rfind("glider=Glider kite=Kite g11=G g10=G ", 0) == 0);
  EXPECT(!use.start(UsableCatalog(own()), {"glider", "kite"}));

  // While open: a new name in the same place, one dropped keeps its entry, a new one last whatever its order.
  const CatalogInUse::Now* before = use.now();
  EXPECT(use.replace(UsableCatalog(own(), fetched(list(7, {game("kite", 3, "Big Kite"), game("balloon", 0, "Balloon")}))), {"glider", "kite"}));
  EXPECT(use.now()->by_game.size() == 15 && places(use).rfind("glider=Glider kite=Big Kite g11=G ", 0) == 0);
  EXPECT(use.now()->by_game.back()->key == "balloon" && use.now()->catalog.games[0].key == "balloon" && use.now()->catalog.revision == 7);
  EXPECT(before && before->by_game.size() > 1 && before->by_game[1]->name == "Kite" && std::string(before->info[1].name) == "Kite");  // still read by another thread
}

TEST(launcher_core_catalog_a_kept_entry_only_fills_a_gap) {
  std::vector<std::string> ignored;
  std::string why;
  const std::string had = list(4, {game("kite", 1, "Old Kite"), game("balloon", 0, "Balloon", "hot air"), game("theirs", 3, "Theirs", "zephyr", "someone/theirs")}, {"zephyr", "hot air"});
  const auto kept = [&](const std::string& key, const std::string& text) { return KeptEntry::without_downloads(key, text, kRules, &ignored, &why); };
  UsableCatalog c(own());
  const auto balloon = kept("balloon", had);
  EXPECT(balloon && c.put_back(*balloon) && !c.put_back(*balloon));
  EXPECT(c.holds("balloon") && c.catalog().games.size() == 3);
  EXPECT(c.catalog().games[0].key == "balloon" && c.catalog().families.size() == 2 && c.catalog().revision == 5);
  // It never speaks for a game that is listed, nor for one of another owner's.
  const auto kite = kept("kite", had);
  EXPECT(kite && !c.put_back(*kite) && c.catalog().games[1].name == "Kite");
  EXPECT(!kept("theirs", had) && why.empty() && ignored.size() == 1);
  EXPECT(!kept("plane", had) && why.empty());
  EXPECT(!kept("balloon", "{}") && !why.empty());
}

// BT-230: signed, a kept entry is whole; without a good signature its game stays and nothing can be fetched for it.
TEST(launcher_core_catalog_an_unsigned_kept_entry_has_no_downloads) {
  std::string entry = game("balloon", 0, "Balloon");
  const std::string sum(64, 'a');
  const std::string source = "[{\"url\": \"https://example.invalid/b.zip\", \"sha256\": \"" + sum + "\", \"size\": 5, \"name\": \"b.zip\", \"note\": \"n\"}]";
  entry.insert(entry.size() - 1, ", \"files\": {\"windows\": \"B-{version}.zip\", \"mac\": \"B-{version}.dmg\", \"linux\": \"B-{version}.AppImage\", \"windows_setup\": \"B-Setup-{version}.exe\"}, "
               "\"original\": " + source + ", \"compact\": " + source + ", \"credit\": \"By a friend\", \"credit_url\": \"https://example.invalid/\", \"latest\": {\"tag\": \"balloon-v2.0.0\", "
               "\"files\": [{\"name\": \"B-2.0.0.zip\", \"size\": 5, \"sha256\": \"" + sum + "\"}]}");
  const std::string had = list(4, {entry});
  std::vector<std::string> ignored;
  std::string why;
  const auto whole = KeptEntry::from(fetched(had), "balloon");
  const auto bare = KeptEntry::without_downloads("balloon", had, kRules, &ignored, &why);
  EXPECT(whole && bare && ignored.empty() && !KeptEntry::from(fetched(had), "plane"));
  UsableCatalog a(own()), b(own());
  EXPECT(a.put_back(*whole) && b.put_back(*bare));
  const auto names_something = [](const CatalogGame& g) {
    std::string s = g.repo + g.windows_setup + g.credit_url + g.latest.tag;
    for (int p = 0; p < 3; ++p) s += g.asset[p] + g.file[p];
    for (const auto& o : g.original) s += o.url;
    for (const auto& o : g.compact) s += o.url;
    return !s.empty() || !g.latest.files.empty();
  };
  const CatalogGame &w = a.catalog().games[0], &n = b.catalog().games[0];
  EXPECT(w.repo == "balloon" && !w.windows_setup.empty() && !w.credit_url.empty() && w.latest.files.size() == 1 && w.original.size() == 1 && w.compact.size() == 1 && !w.file[0].empty());
  EXPECT(w.state == CatalogGame::kReleased && !upgrades::update::no_downloads(w));
  EXPECT(!names_something(n) && upgrades::update::no_downloads(n) && n.state == CatalogGame::kRemoved);
  EXPECT(n.key == w.key && n.name == w.name && n.program == w.program && n.tag_prefix == w.tag_prefix);  // what plays and uninstalls it

  // A later list without it leaves it so; one that names it again gives it back whole.
  CatalogInUse use;
  EXPECT(use.start(b, {"kite", "glider"}) && use.replace(UsableCatalog(own(), fetched(list(6, {}))), {"kite", "glider"}));
  EXPECT(use.now()->by_game.size() == 3 && !names_something(*use.now()->by_game[2]) && std::string(use.now()->info[2].repo).empty());
  EXPECT(use.replace(UsableCatalog(own(), fetched(list(7, {entry}))), {"kite", "glider"}) && std::string(use.now()->info[2].repo) == "balloon");
}

TEST(launcher_core_catalog_a_list_is_taken_by_its_revision) {
  const FetchedList older = fetched(list(4, {})), same = fetched(list(5, {})), newer = fetched(list(6, {})), newest = fetched(list(7, {}));
  {
    Revisions r;
    EXPECT(r.at_start(nullptr, own()) == Revisions::kOlder && r.in_use() == 5);
    EXPECT(!r.while_open(older, own()) && r.in_use() == 5);
    EXPECT(r.while_open(same, own()) && !r.while_open(same, own()) && r.in_use() == 5);  // its newest releases, once
    EXPECT(r.while_open(newer, own()) && r.in_use() == 6 && !r.while_open(newer, own()));
    EXPECT(!r.while_open(same, own()) && !r.while_open(older, own()) && r.while_open(newest, own()) && r.in_use() == 7);
  }
  Revisions r;
  EXPECT(r.at_start(&older, own()) == Revisions::kOlder && r.in_use() == 5);
  EXPECT(r.at_start(&same, own()) == Revisions::kSame && r.in_use() == 5);
  r.same_taken();
  EXPECT(!r.while_open(same, own()));
  EXPECT(r.at_start(&newest, own()) == Revisions::kNewer && r.in_use() == 7 && !r.while_open(newer, own()));
}

// The launcher's own pages and its banner: the newest list's alone, also when it has none (they were taken back).
TEST(launcher_core_catalog_pages_and_banner_are_the_newest_lists) {
  Catalog ours, theirs;
  ours.revision = 5, theirs.revision = 5, theirs.launcher_pages.resize(2), theirs.launcher_banner.resize(3);
  std::vector<std::string> ignored;
  const auto both = [&] {
    const Catalog c = merge_lists(ours, theirs, &ignored);
    return std::to_string(c.launcher_pages.size()) + " " + std::to_string(c.launcher_banner.size());
  };
  EXPECT(both() == "2 3");
  theirs.revision = 6;
  EXPECT(both() == "2 3");
  std::swap(ours.launcher_pages, theirs.launcher_pages), std::swap(ours.launcher_banner, theirs.launcher_banner);
  EXPECT(both() == "0 0");
}
