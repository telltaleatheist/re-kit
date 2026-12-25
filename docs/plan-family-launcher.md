# One launcher for every family (plan, 2026-12-16)

The aim: a second family of games (retro-re) gets a launcher of its own without forking the BattleTech one. The
launcher becomes one program whose code lives here, in the kit, as a module that games never build in. Each family's
repo holds only its settings, its art and its build. The games do their own work (finding files, installing,
updating, setting up) through the contract in DESIGN.md. The launcher starts them by command, shows the progress and
says what happened. The decisions this rests on are at the end (Decided). The measurements of today's launcher, and
which of its slow spots the move fixes, are in section 5.

Surveyed on mw3-re main 926b47fec (launcher 2.4.2) and this kit's main 776b8f6.

## 1. Where things are today

The launcher is about 13,500 lines of mw3-re's `src/frontend/sdl/launcher*.cpp`, `sdl_games`, `sdl_update`,
`sdl_catalog` and the support files beside them, plus `src/upgrades/update` (about 2,000 lines: the catalog's reader,
`sources.json`, the releases logic, WHAT'S NEW). It links only `mw3rmlui` (RmlUi), `mw3update` and this kit's
`rekit_sdl`. The game code went out in the launcher split (mw3-re's docs/launcher-split.md, steps b0 to b7).

Half of the contract the plan needs is already here:

| Owner's model (BT-87's comments) | Today |
|---|---|
| The game's kit finds the files, installs and sets up | Done for every kit game: `--status`, and `--setup --describe/--search/--look/--install/--copies/--add/--first-run/--shared` as JSON lines with a `cancel` line on stdin (DESIGN.md, The launcher contract). The launcher never sends a verb a status does not advertise. |
| The game's kit updates itself at the launcher's asking | Only for copies the launcher must not write over: `--update --to <tag>` (`"update": 1`). Copies the launcher installed are swapped by the launcher's own code. |
| The launcher only shows progress | True for setups and `--update`. Downloads, sums, the swap and the original files' fetch are still the launcher's own code. |
| Counts of installs and updates | Both sides send them (docs/counts.md; the launcher's in mw3-re's docs/launcher.md, Counts). Opens are not counted. |
| Every address comes from configuration | The catalog's addresses and keys come from `sources.json`; everything else from the signed catalog (`homes`, `counts`, `catalog_sources`). But `sources.json`, the product's names, the update's repos (`mw3-re`, and `mech3-re` for 1.2.x copies), the asset names (`BattleTech-Launcher-`, `MW3-Rebuild-`), the write folder's name and the `MW3_*` check variables are BattleTech's, built in. |

**Two copies of the same logic.** The kit's `rekit/update.h` and `src/sdl/update.cpp` (about 1,600 lines, written for
a game's own UPDATE NOW) read the same shapes as the launcher's `upgrades/update` and `sdl_update`: the signed catalog's
`homes` and `counts`, GitHub's releases list, tag prefixes, `{tag}` and `{version}` file names, `SHA256SUMS` and its
`.sig`, and the swap of a program folder or a Mac app. The header says so ("The same shapes as mw3-re's launcher
reads"). Each fix so far had to be made twice: the Mac disk image's two layouts and the stale `.old` folder are two
examples. The move ends that.

**Game-specific code left in the launcher.** `games.h` still has `enum class Game { kMw3, kPm, kMw1, kMw1r, kChi,
kChirm }` with special cases (34 uses), and 78 lines handle MechWarrior 3's and Pirate's Moon's older path (`mw3.cfg`,
`pm_install=`, `mw3_notes`, `find_install_older`). That is for game releases older than the served setup, the end of
mw3-re's launcher-split.md, b6. A second family must not inherit it: it stays BattleTech's (section 2, The BattleTech
layer).

## 2. The split

### What moves into the kit: `rekit_launcher` (a module, BT-90)

The whole launcher program: its screens included, not only the logic. A family launcher is then this module built with
a family's settings, so two launchers can't drift apart. Games never link it (their `rekit` and `rekit_sdl` stay as
they are).

| Piece | From mw3-re | Notes |
|---|---|---|
| Catalog | `sdl_catalog`, `upgrades/update/games`, `sources` | Fetch from the addresses, the `.sig` against the family's keys, `next_keys` and `revoked_keys`, the cache, merging over the built-in one, keeping an installed game's entry. One reader for both sides (BT-95): the kit's `read_catalog` (`rekit/catalog.h`, its own object, so a game that never calls it doesn't link it) reads the whole format; `read_update_catalog` reads homes with the same home reader and stays tolerant (a bad home left out). |
| Releases and downloads | `sdl_update`, `sdl_games` | The kit's `parse_releases`, `judge_update`, `sums_line` and `swap_in` replace the launcher's copies. `download_checked` (signed sums from any home, unsigned from GitHub's list only) moves as is. |
| The contract's client | `sdl_games` (`kit_status`, `kit_setup`, `LaterAsk`) | Asking a status, running a served verb with its JSON lines and cancel, the verb-by-status rule, a status read among other text. |
| One bar for a press | `launcher_job` | Unchanged. |
| Counts | `count_update`, `launcher_start` | One sender for both sides (docs/counts.md). |
| Self-update | `sdl_update` (the swap per platform, the Windows Setup's `/RELAUNCH`) | The family's repo and asset names are settings. |
| Finding copies not installed by the launcher | `find_link`, `identify`, `launcher_pins` | No game names in it. |
| The screens | `launcher.cpp`, `launcher_ui`, the RmlUi files | The panels, a game's page, the work screen, settings. Words that name a family come from its settings; a game's own words come from its catalog entry and status, as today. |
| Run logs, crash box, the start-folder picker, focus | `run_log`, `crash_report`, `launcher_pick_start`, `sdl_focus` | Family-free already. |

### What each family's repo keeps

A family's repo (mw3-re for BattleTech, retro-re for the retro family) holds only:

- `family.json`, baked in at build time:
  - the name;
  - the product's names (window title, program file, Mac app, the Windows Setup's AppId and its name);
  - its names on the player's disk (BT-177): the write folder (`own_folder`), an earlier family folder (`old_folder`, `""`
    for none), the root record (`root_record`) and the settings file (`settings_file`), all required;
  - its name in the usage report and the counts (`report_name`: `battletech`; BT-190, BT-218), required: the counts' site
    takes only the names it knows, so a new family's is added there first;
  - the first word of its launcher's log lines (`log_word`: `mw3`; BT-178), required. BattleTech's never changes: scripts and
    reports look for it;
  - what its games keep of a player's (`saves_words`: `pilots, saves`; BT-177), required, for "Your pilots, saves, settings
    and mods are kept.";
  - whose web pages it takes when they are updated on their own (`pages`: `battletech`; plan-launcher-pages.md, 3), left out: none;
  - the look file (the theme, BT-85);
  - the catalog's addresses, the counts address and the download page;
  - the update's repos and asset name patterns, including old names still served;
  - the User-Agent's name;
  - the other family's row (BT-89).
- The public keys, compiled in, never an editable file (Decided, 1). A family's launcher can't be pointed at another
  family's catalog: today's `sources.json` beside the program stops being read. Its built-in copy is the one, and
  check runs keep `MW3_SOURCES_FILE` under the family's prefix (below).
- Its art and icon (badges, title, emblem, backgrounds) and its built-in catalog (`games.json`).
- Its build scripts and its releases, as today. Games stay on their own repos.

The 76 check and setting variables the launcher reads (`MW3_CATALOG_URL`, `MW3_LAUNCHER_FRAMES` and the rest) take the family's prefix from
`family.json`. BattleTech's stays `MW3_`, so every test and runbook in mw3-re reads as before.

### The BattleTech layer

The older path for MechWarrior 3 and Pirate's Moon (above) stays in mw3-re, behind one hook the module calls when a
game's status is missing or too old (`older_game`). Another family has no such hook and simply shows "update it". The
hook goes when mw3-re's b6 ends: no game release in use is older than the served setup.

## 3. The games do the work: the command interface

The interface already exists. This section fills its gaps.

**Handshake.** The status's fields are the handshake: `"setup": 1|2`, `"update": 1`, `"play": 1`. The rule stays:
never a verb a status does not advertise. An older game gets the older path: its own screen, or for an install, the
launcher's own code. A game that doesn't know a verb answers "not a setup this game answers" (exit 2) since kit
dev2/served-shared. New fields only add; `kStatusVersion` stays 1.

**New verbs**, each behind a new status field:

| Verb | Field | What it does |
|---|---|---|
| `--update --to <tag>` on a copy the launcher installed | `"update": 2` | Today a launcher copy is refused ("update it from the launcher"). At 2, the game updates its own copy, the launcher's record (`rebuild-game.txt`) included, and the launcher's swap is not used. |
| `--uninstall [--remove-saves]` | `"uninstall": 1` | Removes the game's copy and the launcher's record. Saves and settings are kept unless `--remove-saves` is given (BT-99: leaving out a flag never loses saves). JSON lines as `--update`. Today the launcher removes its copies itself. |
| `--setup --configure` | `"configure": 1` | Opens the game's own settings window (its in-game menu's SETTINGS) without starting the game. That is the owner's "configure them" without a second settings screen in the launcher. |

**Progress, errors, cancel.** Setup and update already send JSON lines with `done`, `step`, `fraction`, `words` and
`why`, and stop on a `cancel` line. The two message shapes (`setup_serve`'s and `UpdateMessage`) become one reader in
the module. Old games keep sending what they send, which the reader takes as today.

**First install.** No kit is on disk before the first install. So the launcher downloads the package itself, checks it
against `SHA256SUMS` (signed, or GitHub's), unpacks it into the game's folder and writes the record. From then on it
asks the game: `--status`, then `--setup` verbs for the original files. The fetch of the original files can move to
the game too (`--setup --fetch-original`, the kit's `setup_original` already does the fetch inside a game). Until it
does, the launcher keeps its own fetch.

**Old copies.** Installed BattleTech copies keep today's path until each game releases a kit with `"update": 2`.
Revenge goes first (Decided, 2): its next release takes `"update": 2`, the launcher hands its UPDATE to the game, and
two releases' updates have to work through the game before the next game moves.

## 4. Counts: opens

Today installs and updates are counted. The owner wants opens too: how often each game is opened, and how often the
launcher is. They're said in the release notes and the readme, they're opt-out with the same switch as today's counts,
and nothing names the player.

- **What is sent:** `GET <counts>?kind=open&game=<key>&v=<version>&n=<opens>&via=<game|launcher>`. `game` is
  `launcher` for the launcher itself. `n` is the opens not yet sent, so a computer that is offline for a week sends one
  request with `n=12` later. No time of day is sent, and nothing about the machine.
- **How:** each program keeps `rekit-opens.txt` in its user folder (the opens not yet sent and the last day sent). At
  a start, on the start check's thread after the window is up, it adds one. At most once a day it sends the count and
  resets it on an answer of 200. Never retried in the same run, 3 s at most, never in a setup's or an update's path
  (docs/counts.md's rules). Offline costs nothing; the count waits.
- **Where:** the signed catalog's `counts`, else the game's own `UpdateSource::counts_url`, else nothing (as today).
  The site adds a `kind=open` to the counts it keeps.
- **Off:** the game's switch (`UpdateSource::counts_on`) and the launcher's `send_update_counts`. Turning it on later
  sends nothing old.
- **The launcher's own opens:** the same, through the module, `via=launcher`. A game the launcher starts counts its
  own open; the launcher does not count it again.
- **Dev and test runs never count:** `RE_KIT_TEST=1` sends nothing and adds nothing to the pending count. Neither
  does a check run (any of the family's check variables set, such as `MW3_LIVE_CHECK` or `MW3_LAUNCHER_FRAMES`).
- **What the site keeps:** per-day totals per game, version and `via`, nothing else. It keeps no addresses and no
  request logs for the counts address. This is what the release notes promise.
- **Tests:** a stand-in server, as docs/counts.md.

## 5. Today's launcher, measured

The released launcher 2.4.2 (`BattleTech-Launcher-v2.4.2-mac.dmg`, its sum checked), on a Mac Studio (M1 Ultra) on a
home connection. The runs were headless: SDL's dummy video and audio, `--hidden`, and `MW3_LIVE_CHECK=1` so the real
addresses were asked. Each start used a fresh write folder, three runs. Times are from the program's start, read from
its log lines as they came.

| What | Time |
|---|---|
| The first frame (a player's start: the catalog is fetched on its own thread) | 160 to 170 ms |
| The catalog's three addresses, asked one after another, all three every start | 1.4 to 1.5 s (0.45 to 0.6 s each) |
| Every game's newest version known (18 releases lists asked one after another, about 0.2 to 0.37 s each) | 4.1 to 5.5 s after the catalog, 5.6 to 7.0 s after the start |
| A game's install (Revenge 1.2.0, 62 MB, from the press) | 10.4 s: 2.3 s before its first byte, 1.9 s download, 0.3 s check, 4.5 s mount and copy, 0.7 s status |
| A game's update (Revenge 1.1.1 to 1.2.0, from the press) | 6.9 s: 0.7 s before its first byte, 0.7 s download, 0.3 s check, 4.6 s mount and swap, 0.6 s status |
| Memory | 80 MB peak footprint (100 MB resident), software renderer |

Windows: measured on the PC (section 5.1): the same chain, faster asks, a 1.8 s install.

### The slow spots, and what fixes them

1. **The releases lists are asked one at a time.** Eighteen asks in a chain: every game on both homes, and the
   launcher's own check on two repos and both homes. A panel says "Checking for the newest version..." for 4 to 5 s,
   and a DOWNLOAD or UPDATE press waits for the chain. Asked together, they'd take about as long as the slowest one
   (0.4 s). Better still, the signed catalog carries each game's newest release: its tag, file names, sizes and sums,
   written at each release by the same script that signs the catalog. Then a start needs one request instead of 21,
   and the homes are asked only for a download. Fixed by the move (one release index for both sides) plus a catalog
   field older launchers ignore.

   This changes the release procedure. Today the catalog changes only when a game's names change (bt-deploy's step
   9). With the index, every game release raises the catalog's revision. The catalog is re-signed and uploaded after
   that release's files are live, every time. A catalog can lag a fresh release (not yet uploaded, or an old cache).
   So the index is a hint, never the only source: a DOWNLOAD or UPDATE press still asks that game's releases list
   before it downloads, and once a day the start check asks every installed game's list as today. A release the
   catalog hasn't caught up with shows within a day, or at once on a press.
2. **GitHub's limit.** Each start makes 9 calls to GitHub's API, which allows 60 an hour from one address without an
   account. About six starts in an hour, or a household of launchers, use it up, and GitHub's answers fail until the
   hour ends (the mirror still answers). Fixed by the same catalog field: no API call at a start.
3. **The catalog's three addresses are asked one after another, every start**, even when the first answers signed
   with the newest revision. That's 1.4 s. Installs and the original files' fetch wait for it (BT-63). Asked together,
   or stopping at the first signed answer whose revision is the cache's or higher, it takes about 0.5 s.
4. **The Mac install mounts a disk image.** Measured again (BT-98, 2026-12-17): the cost is not the mount but `hdiutil`
   checking the image's own checksums on a file it has not seen, 2 to 4 s for Revenge's 62 MB image, every install
   and update (each download is a new file). With `-noverify` the attach takes about 0.3 s and the copy 0.2 s; a
   zipped app unpacked with `ditto` took 0.22 s, so a new release asset per game would save only about 0.3 s more.
   The launcher (2.5.4) and the kit's own update pass `-noverify` for a file whose SHA-256 matched signed sums or the
   signed catalog; a disk image the player picks keeps hdiutil's check. Through the launcher, from "Installing" to
   installed: about 5.0 s before, 2.5 s after, for an install and an update alike.
5. **2.3 s before an install's first byte**: the release's `SHA256SUMS` and its `.sig` are fetched one after another
   after the releases list, and a fresh releases list is asked again first. With the release index (1), the sums come
   with the catalog's answer and the download starts at once.
6. **Two programs, two copies of the update code** (section 1): not a speed problem, but every fix so far was made
   twice. Fixed by the move.

Memory (80 MB) and the first frame (under 0.2 s) need nothing.

### 5.1 Windows

The released `BattleTech-Launcher-v2.4.2-win64.zip` (its sum checked) on the Windows PC (Windows 11) on the same home
connection, run the same way: headless, a fresh write folder each start, three starts, then Revenge's install, its
install from the 1.1.1 file and its update to 1.2.0. The Windows program writes its log to a file, not to its output,
so each line was timed as it landed in the file.

| What | Time |
|---|---|
| The catalog's three addresses, one after another | 0.52 to 0.61 s (0.15 to 0.23 s each) |
| Every game's newest version known (the same 18 asks in a chain, 0.08 to 0.2 s each) | 1.8 to 2.3 s after the catalog, 2.4 to 2.8 s after the start |
| The first frame | 2.0 to 2.1 s after the window's start (see below) |
| A game's install (Revenge 1.2.0, 53 MB) | 1.8 s: 0.4 s before its first byte, 0.75 s download, 0.25 s check, 0.27 s unpack, 0.1 s status |
| A game's update (Revenge 1.1.1 to 1.2.0) | 1.7 s: 0.35 s before its first byte, 0.7 s download, 0.23 s check, 0.3 s swap, 0.13 s status |
| An install from a downloaded file (Revenge 1.1.1's zip) | 0.64 s: 0.25 s check against its `SHA256SUMS`, 0.28 s unpack, 0.1 s status |
| Memory | 93 to 95 MB peak working set, 102 to 105 MB peak private |

What the Windows numbers change:

- The chain (1) and the catalog's addresses (3) cost less here than on the Mac (2.3 s and 0.6 s against 5.5 s and
  1.5 s): the asks themselves answer faster from this machine. They are still in a chain, so they still add up, and
  GitHub's limit (2) is the same. The fixes stand.
- The install has no slow step: a zip unpacks in a quarter of a second. That is what the Mac's app zip (4) should
  bring the Mac's install to.
- The first frame took 2.0 to 2.1 s from the window's start on every Windows run, against 0.16 s on the Mac. It is
  not the network: a start with nothing asked (no live check) took 2.0 s too. These runs use SDL's dummy video
  driver, whose present cost 65 to 75 ms a frame here (the frames ran at 12 to 14 a second), so the number may be the
  headless driver's and not a player's. A start in a real window on Windows would settle it; it needs the PC's
  screen, which these runs don't take. Until then it is an open question, not a slow spot.

## 6. How mw3-re's launcher moves onto it

Nothing installed launchers rely on changes (the deploy contract): the hub's releases stay the launcher's download and
update source, the asset names stay (`BattleTech-Launcher-*` with the `MW3-Rebuild-*` copies), the catalog's format
only gains optional fields, the tags stay `vX.Y.Z`, and the keys stay.

The order, each step a release on its own:

1. **The module, BattleTech's settings.** The launcher's sources move into this kit as `rekit_launcher`, unchanged but
   for the family settings. mw3-re builds the launcher from its pinned kit plus `family.json` and its art. Check: every
   `--launcher-shot` screen byte for byte (66 shots), and the launcher's tests pass from mw3-re against the module.
   Players see nothing.
2. **One copy of the update logic.** The launcher's catalog, releases and swap code is replaced by the kit's. Check:
   the launcher's update, catalog and games tests, and the kit's. (BT-95: the catalog reader, the releases list,
   versions, the JSON reader, `sums_line` and `swap_in` are one copy. The judges are not: the launcher's self-update
   `judge` (bare vX.Y.Z tags, two names per platform, the portable zip, two repos, unsigned GitHub sums by
   `unsigned_sums`, every release's notes) and `judge_game` (the catalog's names, files then assets, every home's copy)
   stay launcher-side, built only on the kit's primitives. Step 4 inherits merging them into `judge_update`. The
   launcher's version compare stays too: the kit's reads after a tag's last "v", the launcher's from its first digit
   ("v1.2.0-dev"). `catalog_file_pattern` keeps its stricter name check for games' own updates.)
3. **The faster start**: the asks together (5, slow spots 1 and 3), then the release index in the catalog (1, 2, 5),
   then the Mac's disk image attached without hdiutil's own check (4).
4. **Games do their own updates**: `"update": 2` in the kit, Revenge's next release, then the launcher hands its
   UPDATE over. One game at a time after Revenge's two updates have worked.
5. **Opens counted** (section 4), with the site's side and the notes.
6. **retro-re's launcher**: `family.json`, art, theme, built-in catalog, key, repo. Its first release, then the two
   families' rows (BT-89).

## 7. The stories

| Story | What | Waits on |
|---|---|---|
| BT-90 | The kit in modules (games build only what they use) | this plan |
| BT-94 | The launcher's code moves into the kit as `rekit_launcher`; mw3-re builds BattleTech's from it with `family.json` (step 1) | BT-90 |
| BT-95 | The launcher uses the kit's catalog, releases and swap code: one copy (step 2) | BT-94 |
| BT-96 | The launcher asks the catalog's addresses and the games' releases together (step 3, slow spots 1 and 3) | BT-94 |
| BT-97 | The signed catalog lists each game's newest release; a start asks GitHub nothing (step 3, slow spots 1, 2 and 5) | BT-96 |
| BT-98 | Mac: a checked download's disk image attached without hdiutil's own check (step 3, slow spot 4) | none |
| BT-99 | A game updates the copy the launcher installed (`"update": 2`), and uninstalls (`"uninstall": 1`); Revenge first (step 4) | BT-95 |
| BT-100 | Opens counted: each game's and the launcher's (section 4, step 5) | BT-94 |
| BT-84, BT-85, BT-86 | A family's name, folders and look from its settings | BT-90 |
| BT-89 | The two launchers point to each other | retro-re's first launcher |

## Decided

1. **One launcher program, not a fork** (the owner, 2026-12-15; decision 817 in the tracker). The code is a kit
   module. Each family's repo holds its settings, art and build. The catalog's public key is compiled in. Downloads
   stay per family, and games stay on their own repos.
2. **First install and old copies** (the owner, 2026-12-15). On a first install the launcher downloads and checks the
   package itself, then hands off to the game's kit. Installed BattleTech copies keep today's path until each game has
   moved. Revenge moves first, and its updates have to work before the rest.
3. **Counts** (the owner, 2026-12-15). Game opens come from each game's kit: anonymous, opt-out, said in the release
   notes, never delaying or blocking a start, and working offline.
