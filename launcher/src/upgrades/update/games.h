#pragma once
// Ours, not the original's: the launcher downloading each game from its own repo's Releases (2026-11-22,
// docs/launcher.md, Games on demand). Each card asks its game's repo for the newest release; nothing is installed
// until the player presses INSTALL or UPDATE. This part is the logic only (which repo, tag and file, the record of
// an installed game, a card's verdict); the fetching and unpacking are the front end's (frontend/sdl/sdl_games.h).
#include <string>
#include <vector>

#include "upgrades/update/update.h"

namespace upgrades::update {

// A game by its place in the catalog in use (game_at): the family's known games first (family_games.h), then the
// catalog's others. The module names no game.
enum class Game : int {};

// The games catalog (docs/launcher-split.md, b0; 2026-11-26): the families and the games as data, games.json, built
// into the launcher. A game's options and notes are not in it: they are its own --status's.
struct CatalogFamily {
  std::string key, name;  // "mw3", "MechWarrior 3"
  int order = 0;
};
struct CatalogGame {
  std::string key;          // "pm": its folder under the games folder, its record's game=, its page (game:<key>)
  std::string family;       // a CatalogFamily's key
  int order = 0;            // its panel's place, top to bottom
  enum State { kComingSoon, kReleased, kRemoved } state = kReleased;  // read only, until the fetched catalog (b7)
  std::string name;         // "Pirate's Moon", for the words
  std::string title;        // its panel's name: "PIRATE'S MOON"
  std::string heading;      // its screens' header: "MECHWARRIOR 3: PIRATE'S MOON"
  std::string button;       // its panel button's name (the log's, a pad's): "PIRATE'S MOON"
  std::string description;  // its panel's blurb
  std::string repo;         // its GitHub repo (telltaleatheist/<repo>)
  std::string tag_prefix;   // "pm-v": its tags are this and X.Y.Z
  std::string program;      // its program's file name without .exe: "mw3pm"
  std::string asset[3];     // each Platform's file in a release, "{tag}" standing for the tag
  // "files" (2026-11-28, launcher 2.3.0, docs/launcher.md Release file names): the release names from then on, each
  // Platform's and the Windows Setup's, "{version}" standing for X.Y.Z (the tag less its prefix) or "{tag}" for the
  // tag; asked first, `asset` the fallback. Empty: none. A separate key, as every launcher up to 2.2.0 drops an entry
  // whose `assets` lacks {tag}.
  std::string file[3];
  std::string windows_setup;
  std::string badge;        // its panel's art (assets/launcher/ui)
  std::string heading_badge;  // its own setup's header art; "" the badge
  std::string card;         // a card's art, none yet
  // Each art's SHA-256 (64 hex, lower case; 2026-11-26): fetched art is kept only when it matches, and art with no
  // sum is never fetched (the carried file or none). The signed catalog vouches for the art this way.
  std::string badge_sha256, heading_badge_sha256, card_sha256;
  // The covers (2.5.0, 2026-12-17, docs/launcher.md, The covers): "cover", a square cut from a screenshot's full
  // height, and "banner", a wide one, each with its sum as the badge's; "" none (the badge drawn). Launchers before
  // 2.5.0 never read them. "screenshots": the real screenshots they were cut from (catalog/art/PROVENANCE.json),
  // read and checked, never fetched.
  std::string cover, cover_sha256, banner, banner_sha256;
  struct Shot {
    std::string file, sha256;
  };
  std::vector<Shot> screenshots;
  std::vector<std::string> needs;  // other games' keys it needs to play
  std::string min_launcher;  // the oldest launcher version that reads the entry ("1.5.2")
  // The launcher's list heading this game's panel is under ("": none); a heading is drawn above a panel whose section
  // differs from the panel above it (2026-11-27).
  std::string section;
  std::string series;  // a cover's and the banner's series line (2.5.2, BT-110: "MECHWARRIOR"); "": its section
  // Revision 20 (BT-112): its game files' row's name on a page ("MECHWARRIOR 1 (1989)"; "": its title), and a credit
  // over its WHAT'S NEW ("Built on Elthial's MechWarrior SDL port.") with its https address.
  std::string files_title, credit, credit_url;
  bool panel_before_release = true;  // false: no panel until a release is found or it is installed
  // "original" (2026-11-26): where the original game's files can be fetched from, the same file at each address,
  // tried in order. Read and checked (an https address, a 64-hex sha256, a size, a plain file name); absent, nothing
  // is ever fetched. No live catalog names one.
  struct Original {
    std::string url, sha256, name, note;  // the sha256 lower case; `name` the file's ("MechWarrior 3 (USA).zip")
    unsigned long long size = 0;
    std::string game_min;  // "compact" only: the oldest game version that sets it up ("1.7.0"), "" any
  };
  std::vector<Original> original;
  // "compact" (2026-11-27, docs/launcher.md, The original game files): the same files made small (the game's
  // docs/compact.md), read with the same checks, tried after every "original"; one with game_min only when the game's
  // own version is known and reaches it. Launchers before 1.9.0 never read the key.
  std::vector<Original> compact;
};
constexpr int kMaxOriginals = 4;
// A home (2026-11-26, docs/launcher.md, Where the launcher looks): where a repo's releases list is asked, as an
// address with {repo} in it (and {count}, the releases wanted), e.g.
// "https://api.github.com/repos/<owner>/{repo}/releases?per_page={count}". GitHub is one like any other. Asked in
// `order`; the first is where a download comes from first.
struct CatalogHome {
  std::string key, releases;
  int order = 0;
};
constexpr int kMaxHomes = 4, kMaxCatalogSources = 6, kMaxNextKeys = 4, kMaxRevokedKeys = 8;
struct Catalog {
  int version = 0;   // "catalog": 1, the format
  int revision = 0;  // "revision": which wins, the built-in or a fetched one (the higher)
  std::vector<CatalogFamily> families;
  std::vector<CatalogGame> games;  // by order
  // "homes": where every repo's releases are asked, by order. A fetched catalog without the list, or with a bad one
  // (left out, said in `ignored`), leaves the built-in's in force.
  bool has_homes = false;
  std::vector<CatalogHome> homes;
  // "catalog_sources": the catalog's own further addresses, asked first at the next start (before sources.json's);
  // "next_keys": public keys a signed catalog vouches for, learned for the next catalogs (key rotation). A fetched
  // catalog's only: the built-in one's are not used. "revoked_keys": keys (shipped or learned) that never verify
  // again once a signed catalog naming them is taken (a leaked key cannot mint itself successors).
  std::vector<std::string> catalog_sources, next_keys, revoked_keys;
  // "counts" (2.1.0, docs/launcher.md, Counts): the https address a finished update is reported to (which game,
  // from and to which version, the launcher's version, which home it came from); "" sends nothing. A newer fetched
  // catalog's own wins over the built-in's, none included, so the site can switch it off.
  std::string counts;
  // "featured" (2.5.0, 2026-12-17): the game the main screen's banner opens on, [{"key": "mcg", "until": "2027-01-17"},
  // {"key": "mw3"}]: the first entry whose until (a YYYY-MM-DD, the last day it is featured; none, always) has not
  // passed and whose game is shown (featured_key). A newer fetched catalog's list wins over the built-in's, none
  // included. A bad list: refused (strict) or left out.
  struct Featured {
    std::string key, until;
  };
  std::vector<Featured> featured;
};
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
bool use_catalog(const Catalog& c);
// A newer catalog put in use while the launcher is open (2026-11-27): every game keeps its Game (its index), a game
// the new one lacks keeps its last entry (catalogs never drop one), and new games follow, up to kMaxGames. The
// catalog it replaces stays alive (a thread may still hold its entries). False when `c` lacks one of the six known.
bool replace_catalog(const Catalog& c);
const Catalog& active_catalog();
// The homes in use this run (the catalog in use's), by order: what the releases lists and the catalog fetch ask
// before GitHub, and so what a download falls back on (other_homes).
const std::vector<CatalogHome>& active_homes();
// The family's GitHub owner (family.json's "owner", held as its address: check_paths.py).
std::string catalog_owner();
// Its games this run, kMaxGames at most: the family's known games (family_games.h, in that order), then the
// catalog's others (a fetched catalog's new games, on the setup kit's contract: their Game is their place, 6 and up).
constexpr int kMaxGames = 10;  // the launcher's per-game button ids leave room for ten
int game_count();
Game game_at(int i);
// The catalog's entry of a game this run; every one of game_count()'s has one.
const CatalogGame& catalog_game(Game g);
// The Game an entry's key names this run; false for a key the catalog in use does not hold.
bool game_of_key(const std::string& key, Game* g);

// A fetched catalog (b7): read as parse_catalog does, but a bad entry is left out (said in `ignored`) and the rest
// kept, and so is one the launcher must not trust: a repo under another GitHub owner than catalog_owner(), a
// min_launcher newer than `launcher_version` (a release's; a build's "unknown" checks none), art that is not a
// plain .png name. Its families are checked at the merge. False with `why` only when the whole is not a catalog (not
// JSON, no lists, a newer format).
bool read_fetched_catalog(const std::string& json, const std::string& launcher_version, Catalog* out,
                          std::vector<std::string>* ignored, std::string* why);
// `fetched` over `builtin` when its revision is higher, else `builtin` as it is: a family or game by its key
// replaced, a new one added, the rest the built-in's. A game whose family neither lists is left out (in `ignored`).
// (A fetched one need list only what it changes; the games past kMaxGames are left out when it is put in use.)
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
// A catalog file name with "{version}" and "{tag}" filled in for this tag of a game whose tags start with `prefix`.
std::string catalog_file_name(const std::string& pattern, const std::string& tag, const std::string& prefix);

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
};
// Over every home's answer for its repo (2026-11-22: git.owenmorgan.com and GitHub): the newest release on
// either; failed only when no answer reads, saying the first one's reason. `release` carries the other home's copy
// (other_homes) for the download to fall back on.
GameCheck judge_game(Game g, const std::string& installed, const std::vector<Answer>& answers, Platform p);

// A tag as a player reads it: "1.2.3" from "pm-v1.2.3", "1.0.7" from "mw1-v1.0.7".
std::string game_version(const std::string& tag);
// Two of a game's tags (or versions) by their numbers: <0, 0, >0.
int compare_game(const std::string& a, const std::string& b);

// The sources a download of a game's original files tries, in order: every "original", then each "compact" the game
// sets up: no game_min, or `installed` (the game's own version, its status's: "v1.7.0", "pm-v1.2.12") known and not
// older than it.
std::vector<CatalogGame::Original> original_sources(const CatalogGame& g, const std::string& installed);

// The size of a download for the words: "48 MB".
std::string size_words(uint64_t bytes);

}  // namespace upgrades::update
