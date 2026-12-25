#pragma once
// The games catalog (games.json) read whole: its families, games, homes, the catalog's own addresses and keys, counts
// and featured (the launcher's reader, moved here in BT-95; docs/plan-family-launcher.md). A game reads only its homes and counts
// (read_update_catalog, rekit/update.h); this is the launcher's.
#include <string>
#include <vector>

#include "rekit/update.h"

namespace rekit {

// The games catalog (docs/launcher-split.md, b0; 2026-11-26): the families and the games as data, games.json, built
// into the launcher. A game's options and notes are not in it: they are its own --status's.
struct CatalogFamily {
  std::string key, name;  // "mw3", "MechWarrior 3"
  int order = 0;
};
// "latest" (BT-97, docs/launcher.md, The newest release in the catalog): a release as publish_catalog.py found it,
// its tag, its notes and every file but SHA256SUMS and its .sig with its size and sum (from the release's signed
// SHA256SUMS), so a start asks no releases list and a download checks against the signed catalog. Empty tag: none.
struct Latest {
  std::string tag, notes;
  struct File {
    std::string name, sha256;  // the sha256 lower case
    uint64_t size = 0, unpacked = 0;  // unpacked: installed, "unpacked" (BT-206); 0 not said
    SmallFile small_file{};
  };
  std::vector<File> files;
};
constexpr int kMaxLatestFiles = 24, kMaxLatestNotes = 16000;
struct CatalogGame {
  std::string key;          // "pm": its folder under the games folder, its record's game=, its page (game:<key>)
  std::string family;       // a CatalogFamily's key
  int order = 0;            // its panel's place, top to bottom
  enum State { kComingSoon, kReleased, kRemoved } state = kReleased;  // read only, until the fetched catalog (b7)
  std::string name;         // "Pirate's Moon", for the words
  std::string folder;       // its folder's name in the family folder ("Pirate's Moon"); "" its name (BT-204)
  std::string title;        // its panel's name: "PIRATE'S MOON"
  std::string heading;      // its screens' header: "MECHWARRIOR 3: PIRATE'S MOON"
  std::string button;       // its panel button's name (the log's, a pad's): "PIRATE'S MOON"
  std::string description;  // its panel's blurb
  std::string repo;         // its GitHub repo (telltaleatheist/<repo>)
  std::string tag_prefix;   // "pm-v": its tags are this and X.Y.Z
  std::string program;      // its program's file name without .exe: "mw3pm"
  std::string asset[3];     // each platform's file (windows, mac, linux) in a release, "{tag}" standing for the tag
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
  // For a launcher's own pages, passed on to them (BT-277); none if the list gives none. What it was made for (a key for a
  // page to branch on, a name to show), its year, and `look`, an object only the family's own pages understand, as JSON.
  std::string system_key, system_name, look;
  int year = 0;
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
  Latest latest;  // a fetched catalog's only (BT-97): the built-in one's never used
};
// `needs`: the oldest system each platform's file runs on, as written ("13.0"; "" none given or not a text): whoever
// offers it reads them, and one it can't read is not met. `repo`: the release's own, when not the launcher's.
struct LauncherNext {
  Latest release;  // its tag empty: none
  std::string repo, needs_windows, needs_mac, needs_linux;
};
// "launcher": {"pages": [...]} (BT-258, docs/plan-launcher-pages.md, 3.2): a package of the launcher's pages, with the
// zip's own signature lines. `launcher`: the oldest launcher it works with.
struct LauncherPages {
  int number = 0;
  std::string launcher, file, sha256;  // the sha256 lower case
  uint64_t size = 0;
  std::vector<std::string> sig, urls;  // urls: the same file at each, asked in order
};
constexpr int kMaxLauncherPages = 4, kMaxPagesAddresses = 4;
// "launcher": {"banner": [...]} (BT-247, docs/plan-launcher-pages.md, 2.2): news, or another launcher. `until`: the last
// day it is shown, none: always.
struct LauncherBanner {
  std::string key, title, words, link, until;
  struct Picture {
    std::string name, file, sha256;  // file: beside the list, in art/
  };
  std::vector<Picture> pictures;
};
constexpr int kMaxLauncherBanner = 8, kMaxBannerPictures = 4;
constexpr int kMaxLookBytes = 4096;  // a game's "look", written out
constexpr uint64_t kMaxPagesBytes = 10u << 20;
constexpr int kMaxOriginals = 4;
// A home (2026-11-26, docs/launcher.md, Where the launcher looks): where a repo's releases list is asked, as an
// address with {repo} in it (and {count}, the releases wanted), e.g.
// "https://api.github.com/repos/<owner>/{repo}/releases?per_page={count}". GitHub is one like any other. Asked in
// `order`; the first is where a download comes from first.
using CatalogHome = ReleaseHome;
constexpr int kMaxHomes = kMaxReleaseHomes, kMaxCatalogSources = 6, kMaxNextKeys = 4, kMaxRevokedKeys = 8;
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
  // "report" (BT-100, docs/launcher.md, The report): the https address the launcher's anonymous report goes to; apart
  // from counts. Launchers before 2.5.4 ignore it.
  std::string report;
  // "featured" (2.5.0, 2026-12-17): the game the main screen's banner opens on, [{"key": "mcg", "until": "2027-01-17"},
  // {"key": "mw3"}]: the first entry whose until (a YYYY-MM-DD, the last day it is featured; none, always) has not
  // passed and whose game is shown (featured_key). A newer fetched catalog's list wins over the built-in's, none
  // included. A bad list: refused (strict) or left out.
  struct Featured {
    std::string key, until;
  };
  std::vector<Featured> featured;
  // "launcher": {"latest": ...} (BT-97): the launcher's own newest release, as a game's. A fetched catalog's only: the
  // built-in one is made before its launcher's release exists.
  Latest launcher_latest;
  // "launcher": {"next": ...} (BT-206): the release that comes after `latest`, whose files have other names (docs/
  // launcher.md, The next launcher). Launchers that can't take it never see it; taken out, it is no longer offered.
  LauncherNext launcher_next;
  // "launcher": {"pages": [...]} (BT-258): a fetched catalog's only, a bad one left out alone. Launchers before it ignore it.
  std::vector<LauncherPages> launcher_pages;
  std::vector<LauncherBanner> launcher_banner;  // the same rules
};
// What a check may name besides https:// (a stand-in catalog or release): file:/// addresses for the catalog's homes,
// catalog_sources and counts; file:/// downloads for its original and compact sources.
struct CatalogChecks {
  bool file_addresses = false, file_downloads = false;  // file_downloads: the launcher's pages too, also from http://127.0.0.1
};
// The catalog read; `ignored` null: the strict reading (any bad entry fails it all, a built-in one's), else a fetched
// one's (a bad entry left out, said there). False with `why`.
bool read_catalog(const std::string& json, Catalog* out, std::string* why, std::vector<std::string>* ignored, CatalogChecks checks = {});
// A date as the catalog writes one: YYYY-MM-DD.
bool catalog_date(const std::string& d);

}  // namespace rekit
