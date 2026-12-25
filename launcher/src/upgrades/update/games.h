#pragma once
// Ours, not the original's: the launcher downloading each game from its own repo's Releases (2026-11-22,
// docs/launcher.md, Games on demand). Each card asks its game's repo for the newest release; nothing is installed
// until the player presses INSTALL or UPDATE. This part is the logic only (which repo, tag and file, the record of
// an installed game, a card's verdict); the fetching and unpacking are the front end's (frontend/sdl/sdl_games.h).
#include <cstdint>
#include <string>
#include <vector>

#include "rekit/catalog.h"
#include "upgrades/update/update.h"

namespace sdlfe::core {  // core/catalog.h
struct ListRules;
class UsableCatalog;
}  // namespace sdlfe::core

namespace upgrades::update {

// A game by its place in the catalog in use (game_at): the family's known games first (family_games.h), then the
// catalog's others. The module names no game.
enum class Game : int {};

// The games catalog: the kit's (rekit/catalog.h, BT-95).
using rekit::Catalog;
using rekit::CatalogFamily;
using rekit::CatalogGame;
using rekit::CatalogHome;
using rekit::kMaxCatalogSources;
using rekit::kMaxHomes;
using rekit::kMaxNextKeys;
using rekit::kMaxOriginals;
using rekit::kMaxRevokedKeys;
using rekit::Latest;
using rekit::LauncherNext;
using rekit::kMaxLatestFiles;
using rekit::kMaxLatestNotes;
// The key `featured` names on `today` (YYYY-MM-DD) among the games `shown`; "" none.
std::string featured_key(const std::vector<Catalog::Featured>& featured, const std::string& today,
                         const std::vector<std::string>& shown);
// Today's date where the launcher runs, YYYY-MM-DD (MW3_TODAY in checks).
std::string today_date();
// A catalog's JSON read and checked: every key once, each game's family listed, a known state, the fields the
// launcher needs present. False and `why` (the entry and what is wrong) when not.
bool parse_catalog(const std::string& json, Catalog* out, std::string* why);
const std::string& builtin_catalog_text();  // games.json as built in (MW3_BUILTIN_CATALOG_FILE's in the checks)
const char* shipped_catalog_text();         // games.json as built in, always
const Catalog& builtin_catalog();
// The catalog in use this run (b7, 2026-11-26): the built-in one unless the launcher's start set another (the fetched
// one cached, merged over it) before any game was looked up. A later use_catalog is refused (false): the catalog's
// strings stay put for the run (GameInfo points into them).
bool use_catalog(const sdlfe::core::UsableCatalog& c);
// A newer catalog put in use while the launcher is open (2026-11-27): every game keeps its Game (its index), a game
// the new one lacks keeps its last entry (catalogs never drop one), and new games follow. The
// catalog it replaces stays alive (a thread may still hold its entries). False when `c` lacks one of the six known.
bool replace_catalog(const sdlfe::core::UsableCatalog& c);
const Catalog& active_catalog();
// The homes in use this run (the catalog in use's), by order: what the releases lists and the catalog fetch ask
// before GitHub, and so what a download falls back on (other_homes).
const std::vector<CatalogHome>& active_homes();
// The family's GitHub owner (family.json's "owner", held as its address: check_paths.py).
std::string catalog_owner();
// Its games this run: the family's known games (family_games.h, in that order), then the
// catalog's others (a fetched catalog's new games, on the setup kit's contract: their Game is their place, 6 and up).
int game_count();
Game game_at(int i);
// The catalog's entry of a game this run; every one of game_count()'s has one.
const CatalogGame& catalog_game(Game g);
// Its entry names nothing to fetch: kept from a list whose signature isn't good (core::KeptEntry::without_downloads).
inline bool no_downloads(const CatalogGame& g) { return g.repo.empty(); }
// The Game an entry's key names this run; false for a key the catalog in use does not hold.
bool game_of_key(const std::string& key, Game* g);

// A fetched catalog (b7): read as parse_catalog does, but a bad entry is left out (said in `ignored`) and the rest
// kept, and so is one the launcher must not trust: a repo under another GitHub owner than catalog_owner(), a
// min_launcher newer than `launcher_version` (a release's; a build's "unknown" checks none), art that is not a
// plain .png name. Its families are checked at the merge. False with `why` only when the whole is not a catalog (not
// JSON, no lists, a newer format).
bool read_fetched_catalog(const std::string& json, const std::string& launcher_version, Catalog* out,
                          std::vector<std::string>* ignored, std::string* why);
sdlfe::core::ListRules list_rules(const std::string& launcher_version);  // that reading's, for the core's
// `fetched` over `builtin` when its revision is higher, else `builtin` as it is: a family or game by its key
// replaced, a new one added, the rest the built-in's. A game whose family neither lists is left out (in `ignored`).
// (A fetched one need list only what it changes.)
Catalog merged_catalog(const Catalog& builtin, const Catalog& fetched, std::vector<std::string>* ignored = nullptr);

// The catalog's entry as the code's older shape (its strings the catalog in use's, alive for the program's run).
struct GameInfo {
  const char* key;      // "mw3", "pm", "mw1": its folder under the games folder, its record's game=
  const char* name;     // "Pirate's Moon", for the words
  const char* repo;     // its GitHub repo (telltaleatheist/<repo>)
  const char* prefix;   // its tags: "v", "pm-v", "mw1-v" followed by X.Y.Z
  const char* program;  // its program's file name without .exe: "mw3", "mw3pm", "mw1"
};
const GameInfo& game_info(Game g);

// A release tag of this game: its prefix and X.Y.Z, nothing after ("pm-v1.2.3"; not "pm-v1.2.3-rc1").
bool game_tag(Game g, const std::string& tag);

// The file a game's release has for a platform, as its packaging names it (docs/release.md; the catalog's `assets`):
//   MechWarrior 3   MW3-alone-<tag>-win64.zip    MW3-alone-<tag>-mac.dmg    MW3-alone-<tag>-x86_64.AppImage
//   Pirate's Moon   mw3pm-<tag>-win64.zip        PM-Rebuild-<tag>-mac.dmg   PM-Rebuild-<tag>-x86_64.AppImage
//   MW1 Remake      MW1-Remake-<tag>-win64.zip   MW1-Remake-<tag>-mac.dmg   MW1-Remake-<tag>-x86_64.AppImage
//   MW1 Rebuild     MW1-Rebuild-<tag>-win64.zip  MW1-Rebuild-<tag>-mac.dmg  MW1-Rebuild-<tag>-x86_64.AppImage
//   Inception Reb.  CHI-Rebuild-<tag>-win64.zip  CHI-Rebuild-<tag>-mac.dmg  CHI-Rebuild-<tag>-x86_64.AppImage
//   Inception Rem.  CHI-Remake-<tag>-win64.zip   CHI-Remake-<tag>-mac.dmg   CHI-Remake-<tag>-x86_64.AppImage
// Windows takes the zip, never the Setup: the launcher unpacks into a folder of its own.
// From 2.3.0 the catalog's `files` come first (Mech3-v1.8.3-win64.zip, Mech3-PM-v1.4.3-mac.dmg), its `assets` second:
// catalog_asset_names gives both in that order (one when they agree), game_asset_name the first, game_asset the first
// a release has (release_asset).
std::vector<std::string> catalog_asset_names(const CatalogGame& c, const std::string& tag, Platform p);
const Asset* release_asset(const Release& r, const std::vector<std::string>& names);
std::vector<std::string> game_asset_names(Game g, const std::string& tag, Platform p);
std::string game_asset_name(Game g, const std::string& tag, Platform p);
const Asset* game_asset(Game g, const Release& r, Platform p);

// The newest release of the game that has this platform's file: not a draft or a prerelease. Null when none.
const Release* newest_game(Game g, const std::vector<Release>& releases, Platform p);

// What the launcher keeps beside an installed game (its folder's rebuild-game.txt): a few key=value lines. The
// file also marks the folder as the launcher's own, the only kind it ever replaces or removes.
struct InstalledGame {
  std::string game;    // its key
  std::string tag;     // "pm-v1.2.3"; for a file of unknown origin, its program's own version
  std::string file;    // the package it came from
  std::string sha256;  // that file's, lower case
  std::string from;    // "github" (INSTALL, UPDATE) or "file" (INSTALL FROM FILE)
};
constexpr const char* kInstalledName = "rebuild-game.txt";
std::string installed_text(const InstalledGame& in);
bool parse_installed(const std::string& text, InstalledGame* out);

// A card's answer from its repo's releases: `installed` is the installed game's tag (empty when none).
struct GameCheck {
  enum Kind { kAsking, kFailed, kNoRelease, kNewer, kUpToDate } kind = kAsking;
  Release release;    // kNewer, kUpToDate: the newest one
  const Asset* asset() const;  // its file for this platform (from `release`)
  Platform platform = this_platform();
  std::string words;  // for the log and the status line
  std::vector<Notes> notes;  // every release's notes the homes gave, newest first (2.2.0, WHAT'S NEW)
  bool other_system = false;  // kNoRelease: there is one, for another system only
  bool from_catalog = false;  // judged from the catalog's latest (BT-97): `notes` the newest release's only
};
// Over every home's answer for its repo (2026-11-22: git.owenmorgan.com and GitHub): the newest release on
// either; failed only when no answer reads, saying the first one's reason. `release` carries the other home's copy
// (other_homes) for the download to fall back on.
GameCheck judge_game(Game g, const std::string& installed, const std::vector<Answer>& answers, Platform p);

// The release a catalog's `latest` names (BT-97), its files at each home with a "downloads" address (in the homes'
// order: the first such home's as `assets`, the rest as other_homes), each with its size and sum. No home with one:
// an empty tag.
Release latest_release(const Latest& l, const std::vector<CatalogHome>& homes, const std::string& repo);
// A game's check from the catalog in use (BT-97), asking nothing: true with `out` set when its entry has a latest
// with a file for `p` that a home can serve and `installed` is not newer than it (the catalog lagging); false when
// the releases lists must be asked.
bool judge_latest(Game g, const std::string& installed, Platform p, GameCheck* out);

// The launcher's own check from the catalog in use (BT-97), as judge_latest: true with `out` set when the catalog
// names the launcher's newest release with a package for `p` a home can serve and `current` is not newer.
bool judge_launcher_latest(const std::string& current, Platform p, Verdict* out);
// The same from the catalog's "next" (BT-206), asked first: false when it names none, none newer than its latest and
// this one, no file for this computer (platform_asset), or a system newer than this one or not read: `why` for the
// log, and `too_old` the words for a player whose system is too old for it.
bool judge_launcher_next(const std::string& current, Platform p, Verdict* out, std::string* why, std::string* too_old);
std::string next_id(const LauncherNext& n);  // its tag and its files' sums: another one is another release; "" none

// A tag as a player reads it: "1.2.3" from "pm-v1.2.3", "1.0.7" from "mw1-v1.0.7".
std::string game_version(const std::string& tag);
// Two of a game's tags (or versions) by their numbers: <0, 0, >0.
int compare_game(const std::string& a, const std::string& b);
// A release's version ("v1.5.2", "v1.5.2-16-gHASH-dirty", "1.5.2"); a build's "unknown" or bare commit is not one,
// and takes every entry (a development build).
bool release_version(const std::string& v);

// The sources a download of a game's original files tries, in order: every "original", then each "compact" the game
// sets up: no game_min, or `installed` (the game's own version, its status's: "v1.7.0", "pm-v1.2.12") known and not
// older than it.
std::vector<CatalogGame::Original> original_sources(const CatalogGame& g, const std::string& installed);

// The size of a download for the words: "48 MB".
std::string size_words(uint64_t bytes);

}  // namespace upgrades::update

#ifdef REKIT_TEST_BUILD  // any list put in use, for test programs
#include "core/catalog.h"
#endif
