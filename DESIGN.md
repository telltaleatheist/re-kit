# re-kit: design

The shared "find your game files" kit for the -re games (2026-11-21:
one setup kit for Mac, Windows and Linux). Every game, started on its own,
finds or takes the player's original files the same way, and the launcher
drives the same code through each game, so there is one setup to maintain,
not one per game.

## What it is for

- A player starts any game (mech3-re, mech3-pm-re, mech1-remake-re,
  mech1-re, inception-re, ...) without the launcher. With no game files
  found it opens the setup screen: point at an installed copy, the disc or
  its drive, a disc image (.iso, .cue/.bin, Nero .nrg), or any of those inside an
  archive (.zip, .7z, .rar, .tar...), at any depth. Nothing is unpacked or
  installed by hand.
- From a disc, an image or an archive, the game is installed into a folder
  the player chooses (default: the common games folder), never by running
  the original's Windows installer.
- The launcher asks each game what it has (`--status`) and asks it to set
  itself up (`--setup`). It never carries a game's recipe.

## The rule

The kit knows no game. Nothing in it names MechWarrior or Inception; a game
describes itself through its **recipe** (below), which lives in the game's
own repo. Anything that is true of every old PC game (archives, disc images,
CD audio, InstallShield cabinets, safe paths, free space, the system's
pickers) is the kit's.

That holds for what a player sees too (2026-11-21: the same screen
serves MechWarrior 3, Pirate's Moon, MW1 and Inception). The setup screen
carries no "MW3 Rebuild" or any game's name, art or wording of its own: its
title and badge come from the game's **theme** (part of the recipe), and its
sentences name the game through the recipe ("Find MechWarrior 1's files",
"Copied into ..."). Everything else is one look in every game of a family
(2026-11-28; per family since BT-85, 2026-12-18: a game's own colours, fonts,
art and sounds are not used, `one_look`; a badge keeps its own shape and
should be a square emblem). The look is the family's theme file, not code:
its colours (`#rrggbb` or `#rrggbbaa`), its two fonts, its click and hover
sounds and the notices its files need. CMake builds the file named by
`REKIT_FAMILY_THEME` into `rekit_sdl` with the files beside it, so a family's
games carry its assets and no other family's, and changing the look is an
edit to that file. Fonts, sounds and notices may be left out: then it is the
system's font and no sound (`starter/theme.json`). A launcher's own repo has to
name its file before it adds the kit. A family whose `rekit::Family::theme` holds a theme file's
text draws with that instead (its files read as paths). BattleTech's is
`assets/battletech-theme.json`, the launcher's look (2026-11-27,
`rekit/sdl/theme.h`): dark slate panels with #3c4552 edges, the amber accent
#f2a51f, light words on #20262f buttons, Saira Condensed Bold and Medium
(OFL) and the launcher's click and hover sounds (`assets/`, THIRD-PARTY). The
same Theme draws the menu over a running game (docs/plan-in-game-menu.md).

## Layers

1. **core** (C++20, no SDL; libarchive, zlib, liblzma; target `rekit_core`):
   - sources: walking whatever was picked (folder, file, archive in archive)
     into a list of what it holds, read forward once; a disc's folder or drive;
   - archives (libarchive: zip/zip64, 7z, RAR4/5, tar and compressions,
     ISO 9660), raw CD sectors as 2048-byte data (`cooked_sectors`);
   - plain ZIP (self-extracting stubs too) and raw deflate;
   - staging: an install written to `<dir>.new` and renamed, a failure or a
     cancel leaving nothing; free-space checks; `safe_relative` paths;
   - the install search: registry values, default folders, Wine, Proton,
     Lutris, CrossOver and Whisky prefixes, beside the program;
   - the `--status` JSON and the `--setup` result.
   **Modules** beside it (BT-90), each its own target, so a game carries only
   the readers it uses (see "Modules" below):
   - `rekit_disc`: disc images (.iso, .bin/.img, a Nero .nrg) and cue sheets
     as sources, on disk and inside archives, with a cue's audio tracks listed
     (`register_disc_images`);
   - `rekit_cdaudio`: a cue's audio tracks written as `trackNN.wav`, or
     copied when they are files the game's player decodes
     (`write_cue_audio`; `CueStream` while an archive is read;
     docs/cd-audio.md);
   - `rekit_cabinets`: InstallShield 5 cabinets (DATA1.HDR/.CAB), read in
     place, MD5-checked;
   - `rekit_3ds`: a decrypted 3DS dump as a source (`register_ds_dump`).
2. **sdl** (SDL3): the system's file and folder pickers (never opened in a
   run no player is at), helper programs started with piped output, the
   setup screen itself (its own font and drawing, no game engine). It
   builds against SDL 3.2 or later; 3.4 is recommended (2026-11-28: a 3.4
   name is used only where 3.2 has another way, as the update helper's
   working folder, which the swap script also sets itself).
3. **recipe** (in each game's repo, against the kit's interface).

### Modules (BT-90, 2026-12-17)

A game links one of two archives, never both:

- **`rekit`**, the whole kit as before: the core with the disc, CD audio and
  cabinet modules, the disc module registered by itself before each walk. A
  game that links it and calls no `register_*` reads everything it read
  before. `rekit_sdl` is the SDL layer over it.
- **`rekit_core`**, the core alone, with the modules the game names beside it
  (`rekit_disc`, `rekit_cdaudio`, `rekit_cabinets`, `rekit_3ds`), each module
  that adds a reader registered once at start (`rekit::register_disc_images()`,
  `rekit::ds::register_ds_dump(rules)`). `rekit_sdl_core` is the SDL layer over
  it. A module the game doesn't link isn't in its program (`nm` shows none of
  its names); the 3DS module is in neither archive unless linked.

What a module plugs into: the walk holds no format of its own beyond folders
and archives. A reader module adds `SourceRules::readers` and the file endings
it reads (`reader_extensions`); the disc module fills the walk's disc hooks
(`src/source_modules.h`: an image entry in an archive, a cue sheet's text, a
folder, drive or image on disk). A game's own reader plugs in the same way
(`SourceRules::readers`), so logic only one game needs lives in that game.

An archive's entry a reader reads is unpacked to a temporary file, looked at, and
kept with the find (`Found::unpacked`, BT-238) while the disk has room for a copy
of it besides: the game's install reads that file and the archive isn't unpacked
twice. It goes with the last `Found` holding it: installed, failed, stopped, gone
back or closed. What a crash leaves goes at the next start (`clear_unpacked`),
which takes no file a running program holds. A served `--look` and `--install`
are two programs, so each unpacks once.

The search looks for disc images and known files; a game names the endings of its
own (`SearchHints::endings`, ".3ds"). None named: as before.

A file a module reads that the game registered no module for (a disc image or
cue sheet without `rekit_disc`, a 3DS dump without `rekit_3ds`) is refused:
`Found::refused` is `kCantReadMessage`, "This game can't read that kind of
file." Inside an archive such an entry is passed over and the log says why.

The core and module sources are compiled once (object libraries) and gathered
into each archive, so a whole-kit link resolves in one archive under GNU ld's
single pass; `rekit_core_tests` is the core's own test program (with
`rekit_disc` registered in its last test).

## The recipe

What a game tells the kit, roughly:

```cpp
namespace rekit {
struct Recipe {
  std::string id;      // "mech3", "mech3-pm", "mech1-remake", ...
  std::string title;   // "MechWarrior 3", for the screen's words
  // An installed copy: is this folder the game, which version, what is missing.
  std::function<Identity(const Folder&)> identify_install;
  // A disc or image: is this file list (an installer's, a disc's) the game.
  std::function<Identity(const FileList&)> identify_disc;
  // Installing a found disc into `out_dir` (most games: the kit's cabinet
  // reader plus a file list; a game may supply its own).
  std::function<Result(const Found&, const std::string& out_dir, const ProgressFn&)> install;
  // Where its installer wrote, for the search (registry keys, folder names).
  SearchHints search;
  // Work after the files are found, once: movies, a patch, our own data.
  std::vector<FirstRunStep> first_run;
  // Other games it needs (the MW1 remake: MechWarrior 3 and Pirate's Moon).
  std::vector<std::string> needs;
};
}
```

The setup screen's recipe (`rekit::sdl::Game`) may also carry `recognise`: when the
kit's walk finds no copy in what the player picked, the screen asks it what the pick
is, and shows its one sentence, as plain text, instead of "No copy of <title> was
found in <pick>." (Inception names its Amiga, C64 and Apple II copies this way, which
the kit can't read.) An empty answer, a throw or no hook keeps the kit's sentence.

`find` goes further: when the walk finds no copy, the screen asks it for one (a
`Found` the recipe's own `install` understands: Inception's Amiga disk image) and
offers it like any find. With it set, a picked file of no kind the kit knows is asked
about itself before its folder. `pick_words`, `find_sub` and `find_show` are the
screen's words for what to pick. A game that sets none of these has the screen as it
was. `file_list.on` lets the screen show the kit's own file list where the system's
file window is no use (The kit's own file list).

GAME FILES shows only what the recipe says the game can do (BT-237). A recipe that
names no download (`original_catalogs`, `original_key` and `catalog_keys`) has no
DOWNLOAD THEM, and the other two boxes share its room; one that names a download that
can't be had now keeps the box and says so. `file_list.folders = false`: no PICK A
FOLDER and no word of a folder, here and in the launcher, which `--describe` tells
(`"folders": false`, left out otherwise). The path in use is one line, cut in its middle
so that the file's name stays whole (`rekit/name_kept.h`). In the launcher the find
screen's words get up to six lines: their box grows past the stylesheet's three, and
what is under it moves down.

A setup that worked can still have left something out: a disc's music track in a form
the game can't play, say. The recipe gives such words apart from its summary, a whole
sentence each (`InstallResult::warnings`, and a need's `install` through its last
argument; BT-244). They are data all the way: the setup screen shows them on a last
screen, "<GAME> IS SET UP" with OK, in the window it is in (the large one when they
don't fit the small), and `SetupResult::warnings` and the served answer carry them.
Closing that screen is no cancel. With none, the setup ends as before.

## The launcher contract

Each game program answers:

- `game --status`: one JSON object on stdout, exit 0, nothing on screen.
  ```json
  {"kit": 1, "game": "mech3", "version": "1.2.2",
   "files": {"state": "ready", "where": "/path", "data": "1.2"},
   "first_run": {"pending": ["movies"]},
   "needs": []}
  ```
  `state` is `ready`, `missing` (nothing found) or `incomplete` (found, with
  `missing` listing what).
  The kit's own log lines go to stderr (a stopped update mended, a file of the
  player's kept), here and before every other answer: stdout holds the answer
  alone.
- `game --setup`: opens the setup screen; exit 0 when the game is ready,
  1 when the player cancelled, 2 on a failure (the reason on stdout as JSON).
- plain `game`: plays, opening the setup screen first when its files are
  missing.
- `game --setup --describe | --search | --look <pick> | --install <pick>
  [--folder <dir>]`: the same setup without a screen (`rekit/sdl/setup_serve.h`,
  2026-11-24), for a launcher that shows it on its own screens. JSON lines on
  stdout, `done` on the last; a `cancel` line on stdin stops it. The recipe
  stays the game's. What an install or an add left out is in `"warnings"`, a sentence
  each, and at the end of `"summary"` too, which is all an earlier launcher reads
  (`summary_alone` is the summary without them). PLAY that had to set a game up first
  stops on the games screen when there are any. A game that answers these says `"setup": 1` in its status
  (`Status::setup = kServedSetup`); a launcher starts any other plain, as
  before. One that also answers `--shared` (its recipe lists source_files)
  says `"setup": 2` (`kServedShared`); a game fills it with
  `rekit::sdl::served_setup(game)`. A launcher sends only the verbs a game's
  status names (2026-11-28): every release before this one started the game
  on `--setup --shared`. From now on any other `--setup --<verb>` (one this
  kit does not know, or a known one missing its pick) is answered done, not
  ok, "not a setup this game answers", exit 2, never the screen or the game;
  only no word, a start option (`kPlayOptions`' and `--with`) or
  `--then-play` (the in-game menu's CHANGE) first opens the screen. The game saves the returned `install_dir` as after its setup screen.
- For a launcher that starts and sets up every game this way (2026-11-25), each
  optional and left out when a game has nothing to say:
  - the status's `notes` (sentences for the player before playing), `user`
    (the game's user folder) and `play` (`kPlayOptions`: it takes
    `--windowed`, `--window WxH`, `--nosound`, `--hidden`, `--write-dir` and
    `--ready-file`, so a launcher may close at its first frame);
  - `game --setup --copies` (a line for each copy of the game on this computer:
    its folder, data version, whether it is in use, what it lacks),
    `--add <pick>` (what a disc holds that the files in use lack, added) and
    `--first-run <step>` (a pending step done now, with progress). A recipe
    answers them through `Game::copies`, `add` and `first_run`; without the
    hook the answer is "not a setup this game answers".
  - (2026-11-26) the status's `notes_once` and `files.lacks`. `notes_once`: N
    means the first N `notes` are shown once until they change (the launcher
    keeps a hash of the N it showed), the rest every time; left out, 0, every
    note every time. `lacks`, with `ready`: what the files in use lack and play
    without, in the words a `--copies` row's `missing` uses ("music",
    "movies", ...), which a game fills from the same code. `missing` stays
    what keeps a game from being ready; the two are never mixed.
  - (BT-197) the status's `files.in_place`: `true` when the files in use
    are the player's own, read where they are and never copied or written (A player's own copy is read where it is).
    `where` is then that folder, or the file itself for a game that is one file (a 750 MB dump, say). A launcher shows
    the file's name, never says the player may delete it, and never offers to remove it with an uninstall. If it is
    moved or deleted the state is `missing`, and `notes` says where it was. Left out means false. It is for a status
    only: `--look` answers `in_place` and `where` for a pick already, and then nothing is asked or copied. The kit fills
    it for a single file (`own_file_status`, below); a game that reads a player's folder in place sets it itself. An
    older launcher ignores the field and shows `where` as for any files; an older game never sends it.
  `kStatusVersion` stays 1: no field changes meaning, and a launcher that knows
  none of these reads a game that sets them as before.
- `game --update --to <tag>` (2026-11-28, G3; `rekit/sdl/update_serve.h`): a
  copy the launcher must not write over (one the game's own Setup installed,
  or one the player unpacked) updated at the launcher's asking. A game that
  answers it says `"update": 1` in its status (`kServedUpdate`, from
  `served_update(src)`). The launcher keeps its own swap for copies it
  installed; those are refused here ("update it from the launcher"), unless the
  game sets `UpdateSource::updates_launchers_copy` (BT-99): it then says
  `"update": 2` (`kServedUpdateLauncherCopy`), updates such a copy too and
  rewrites the launcher's record (`rebuild-game.txt`: `tag`, `file`, `sha256`;
  its other lines kept, so an older launcher reads it as its own). The in-game
  UPDATE NOW still refuses a launcher's copy.
  - The game trusts only `<tag>`: its own check (the signed catalog's homes, a
    SHA256SUMS signed with the game's keys) must find that tag as the newest
    release and newer than itself, or it refuses with the reason. Then UPDATE
    NOW's steps: the backup, update.log, the update note, the swap by kind,
    never a restart (the launcher starts the game).
  - JSON lines on stdout (`UpdateMessage`): `{"done": false, "step":
    "download", "fraction": 0.42, "got": 123456, "words": "..."}` for
    `check`, `download`, `backup`, `install`; the last `{"done": true, "ok":
    true, "version": "1.4.0"}`, or `"pending": "setup"` / `"folder"` (Windows:
    the kit's helper finishes it once the game has ended), or `"ok": false`
    with `why` (a player's words) or `cancelled`. A `cancel` line on stdin
    stops it before the install. Exit 0 done or handed over, 1 cancelled, 2
    refused or failed. The game's own log lines go to stderr.
  - After a hand-over the launcher waits for the helper's script (`helper` on the
    last line, kUpdateScriptName: it removes itself last, finished or not), never
    starting the program the helper is replacing (a running copy fails the folder
    swap and can fail a Setup's file replace), then asks `--status` once. A game
    whose line has no `helper` is asked `--status` every 2 s instead: the version is
    the tag's, done; `update_failed` (a player's words, "The update did not
    finish.") says the helper or the Setup did not finish; neither in 10
    minutes, "not finished yet". The helper's failure note
    (`rekit-update-failed.txt` in the kit's update folder; the Setup's exit
    code when it is not 0, so a declined permission prompt too) is what
    `update_failed` reads, read only: the next start logs and removes it, and
    `--update` clears a stale one first. A status without `update_failed`
    says nothing (unknown, never failed); an older launcher ignores both keys.
  - Counted once, by the game's next start, with `launcher=launcher` and
    `via=launcher` (the note's `agent`); the launcher sends no count of its
    own (`docs/counts.md`).
- `game --uninstall [--remove-saves]` (BT-99; `rekit/sdl/uninstall_serve.h`):
  `"uninstall": 1` (`kServedUninstall`). A copy the launcher installed goes: a
  folder copy's files its manifest (`rebuild-files.sha256`) names and the
  manifest, or its .app or AppImage; then the record, and the folder when
  nothing else is left (the player's files in it stay). A Windows Setup copy
  goes through its uninstaller (`unins000.exe /VERYSILENT`). Anything else is
  refused with the reason, nothing touched. The saves and settings stay unless
  `--remove-saves` is given, so running it by hand never loses them; the
  launcher passes nothing extra. Lines, exits and the cancel as `--update`; on
  Windows the removal is the helper's once the game has ended (`pending`
  `"folder"` or `"setup"`, `helper` named), and the launcher waits for the
  helper's script, then looks for the program. The launcher never removes the
  copy itself after a refusal.
- `game --controls` (BT-164; `rekit/controls.h`): `"controls": 1`
  (`kServedControls`, from `served_controls`). One JSON line: the recipe's
  controller setup (its entries in order, each one's kind, skip, `on_pad` and a
  stick's four keys; `keyboard_first`; `hotkey_default`) and the absolute path
  of the settings file it is saved in, exit 0; a game with none answers
  `{"kit": 1, "error": ...}`, exit 2. A launcher's CONTROLLERS page captures
  with the kit's own code and saves into that file, and only while the game is
  not running (a game that writes its settings at exit would undo the save).
  The kit starts its helpers (`--update`'s and `--uninstall`'s) out of any job
  the game is in (`CREATE_BREAKAWAY_FROM_JOB`, else in it), so a job that kills
  its processes when it closes (an ssh session's, a terminal's) doesn't end a
  helper the launcher has stopped waiting for.
- `game --setup --configure` (BT-133; `rekit/sdl/configure.h`): `"configure": 1`
  (`kServedConfigure`). The game's settings in a window of the kit's own,
  with no game files read and no mission started: the in-game menu in
  settings-only mode (DISPLAY, CONTROLLERS, RESET SETTINGS; the header says
  SETTINGS, its button DONE). Esc, DONE or the window closed: exit 0. The
  game's DisplaySetting `choose` saves for its next start, since no game
  window is live. A game checks `serves_configure` before `serves_setup`; an
  older game answers it "not a setup this game answers", exit 2. A launcher's
  CONFIGURE starts it and watches it as a run of the game, so PLAY waits, and
  greys CONFIGURE while it runs the game. A game started outside the launcher
  can't be seen: whichever of the two saves last wins.

Settings stay each game's own (its write folder and config); the kit reads
and writes only through the recipe's callbacks.

## Original files (2026-11-26)

A game may name a catalog where its original files can be downloaded.
Nothing is fetched unless the catalog lists a source and the player asks.

- **The first start does it alone (2026-11-27, docs/plan-in-game-menu.md
  section 1).** A fresh setup (no files in use) searches this computer
  first. A copy found is used at once: looked at and installed in a small
  window (what is coming, its size, the progress, CANCEL and USE MY OWN
  COPY INSTEAD), with no question. A copy with something to say (its files
  missing or damaged, an unknown edition: the recipe's `asks_first`, else
  a find with no version) stops on the confirm screen in the setup window
  instead, with the game's words for it: it may still be usable. None found, the catalog's download
  starts at once in the same small window, then installs. A failure, a
  cancel, the link or no source opens the setup window (an ordinary
  window, never fullscreen, so the system's pickers behave) on GAME FILES:
  FOUND ON THIS COMPUTER (USE THIS), USE MY OWN COPY (PICK A FILE, PICK A
  FOLDER, SEARCH AGAIN) and DOWNLOAD THEM (for a game that names one). A
  game that already has its files never opens the setup at all.
- **The window is there before the search ends (BT-281).** The search runs on a
  thread of its own (`Search`, setup_screen.cpp). At a first start it has a third
  of a second before the window opens: ended by then, the window opens on what
  comes next, as if the search took no time. Else the small window opens and says
  that it is looking, with PICK A FILE and QUIT, for half a second at least so
  that it never blinks; the search's end goes on in that same window. After PICK A
  FILE the search goes on too, but what it finds is only offered (USE THIS), and a
  pick being used ends it. SEARCH AGAIN is the same: nothing changes for a third
  of a second, then the status line says so, and every button works. A search
  let go of (a pick, QUIT) is told to end (`search_stop.h`: the kit's own waits,
  walks and lists look at it); one that a drive holds is left behind, so
  `Game::search` may be running after `run_setup` has returned and must own what it
  uses. Still waited for: a start that needs only other games' files
  (`needs_only`), which may end with no window at all, and SEARCH AGAIN on those
  games' rows. The launcher's setup (`--search`) has no window and is as it was.
- **No source is offered no button (BT-63).** When the signed catalog has no
  `original` or `compact` for a game's entry (its `"downloads"` switched off),
  the first start goes straight to its pickers, and the Needs screen's row for
  that game has no DOWNLOAD or RETRY, only SEARCH AGAIN, PICK A FOLDER and PICK
  A FILE (`NeedRow::no_source`, read_original's `kNoSourceWhy`). A catalog that
  could not be reached still offers RETRY.
- **A test run has no network (2026-11-27).** `RE_KIT_TEST=1` (a game's
  test runs set it): no catalog is asked and `fetch_url` refuses any
  address but file:///, before curl.
- **Two lists.** An entry's `"original"` sources come first, in order (the
  original download, such as a disc image), then its `"compact"` ones: a
  smaller repack of the same files that only newer games read. A compact
  source may give `"game_min"` (a dotted version); it is skipped unless
  `Game::version` (the program's version or release tag, `pm-v1.2.12`
  read as 1.2.12) is known and not lower.
- **A slow source is left for the next (2026-11-29).** Each source is
  tried in turn, and curl still gives one up when it stalls
  (`download_slow_*`). While a later source is listed, `fetch_original`
  also leaves one that is too slow or would take too long
  (`rekit/slow_watch.h`, the same rule for the launcher's own fetch). After
  `download_switch_after_seconds` (60) from its first request, its speed
  is the average over the last `download_switch_window_seconds` (30, at
  most the grace). Under `download_switch_bytes_per_second` (256 KB/s), it
  is too slow. At that speed, if it would end after
  `download_switch_max_seconds` (20 min) from its first request, it is
  too long: a 600 MB image at 400 KB/s moves on, and a nearly done one
  stays. 0 turns either rule off.
  - The next source is another file (the compact repack has its own bytes,
    size and SHA-256), so it starts from its first byte, and the part of
    the one left is removed.
  - The last source is never left this way.
  - The player sees the same stage words, with the next file's name on the
    second line. The log says which source was left, why and for which
    ("too slow (90 KB/s over the last 30 s, under 256 KB/s after 60 s)",
    "would take about 25 min more"), also when the next one arrives.
  - The values are in the kit's settings, clamped, so the shipped file,
    the catalog's live layer and the player's own file can set them
    (Settings below).

- **The recipe names it**: `Game::original_catalogs` (the https://
  addresses of one catalog, JSON shaped as mw3-re's `catalog/games.json`,
  asked in order), `Game::catalog_keys` (the public keys its signature must
  check against, Signed data below) and `Game::original_key` (the game's
  entry there). Any of them left empty means none is asked for, and the
  screen is as before. The kit names no catalog, key or game.
- **Only a signed catalog is read.** Each address's `<address>.sig` is
  fetched with it. The first catalog whose signature checks against one of
  the recipe's keys is used. An unsigned or wrongly signed copy is passed
  over and the next address asked, with each reason kept for the log line.
- **The entry's `"original"`** is a list of sources, the same file at each
  address, tried in order: `{"url", "sha256", "size", "name", "note"}`, at
  most four (`rekit/original.h`, `read_original`). Each address must be
  https:// with a plain host. The sha256 is 64 hex digits, the size is in
  bytes, and the name is a plain file name. One bad source and the whole
  list is not used. file:/// is taken only in checks
  (`REKIT_SETUP_ALLOW_FILE`).
- **The setup** asks the catalog on its own thread at the start, and the
  setup window stays usable while it waits. Only when the entry lists
  sources does DOWNLOAD THEM offer DOWNLOAD, with the first source's `note`
  and size. A catalog that doesn't answer, has no entry, or lists nothing
  says no download is available, with one log line (`original: none
  offered: ...`).
- **Starting it is the player's consent** (the first start's, or
  DOWNLOAD): no further question.
  "GETTING THE ORIGINAL GAME FILES" shows the progress and a CANCEL. The
  system's curl fetches each source in turn (`rekit/sdl/setup_original.h`),
  HTTPS only (redirects too), into `<temp>/rekit-original-<id>/<name>`. That
  folder is made with the kit's mark, `rekit-original-download.txt`, and a
  folder of that name without the mark that holds anything is never written
  to. A file of the wrong size or SHA-256 is deleted and the next source
  tried. The first good one is looked at exactly as a pick of that file
  would be, then installed at once into the default place, with no "Use
  these game files?" (the press was the go; 2026-11-26). Another folder
  stays a pick's (then CHANGE FOLDER).
- **The file is deleted** once it is installed, refused, passed over (BACK,
  pick other files) or the screen closes. The folder goes with its mark once
  nothing else is in it.
- **The launcher** does the same for a game it installs, before any screen.
  It reads the catalog it already has, fetches with the same checks into a
  marked folder of its own, and hands the file to the game's served
  `--setup` (`--look`, then `--install`), as PICK A FILE does (mw3-re
  docs/launcher.md, Games on demand). A game run by the launcher therefore
  needs nothing beyond its served setup.

### Original files two games share are fetched once (2026-11-28)

The MW1 Remake (`mw1`) and MW1 Rebuild (`mw1r`) take the same 1989 zip: the
same url and the same SHA-256 in both catalog entries. Whichever game gets it
first, the other never downloads it again. The same goes for any later shared
source.

- **The record.** When an install succeeds from a file whose SHA-256 is one
  of the sources the game lists (`source_files`), whether the setup's own
  download or the launcher's handed to `--setup --install`, the kit writes
  `rebuild-source.txt` into that install folder. It is UTF-8 `key=value`:
  `sha256=<the source's>`, `name=` and `at=`, beside the
  `rebuild-files.sha256` the install already writes into the folder the kit
  gave it (`default_out` or `L/install`). An install from a player's folder,
  or into another folder, writes no record.
- **Before any download** (the fresh setup's, DOWNLOAD THEM's, and the
  launcher's), `copy_shared_original` looks for another family game whose
  install came from one of this game's catalog sources:
  - **Where it looks:** each marked game folder in the family root (the
    record's and the default; `family_root.h`), its `install/`; and each game's
    user folder in the family settings root, its `install/` (every install
    before the family folder).
  - **What it takes:** only an `install/` holding a `rebuild-source.txt`
    whose sha256 is one of this game's sources, in a folder that is not this
    game's own. Nothing else is ever a source
    to copy.
- **The copy:**
  - The files go into `<L>/install.part`, made fresh. The kit's mark comes
    first, and an unmarked `.part` that holds anything is never written to.
    When everything is in and checked, the folder is renamed to
    `<L>/install`, so an interrupted copy never looks complete. The mark
    stays until the rename is done and comes out of `<L>/install` after it:
    a kill at any point leaves a marked `.part` or a marked `install`, which
    the next try knows as the kit's own and makes again. The source is
    only read, never written.
  - **Real copies:** each file is read and written as bytes, with no
    hardlink, no symlink and no clone (not even an APFS copy-on-write
    clone: `std::filesystem::copy_file` may clone on a Mac, so it isn't
    used). Two games then never share a file, and uninstalling either
    leaves the other whole.
  - **The check, against this game's own list:** the copy runs only when
    the receiving game's recipe carries `source_files` for that source: the
    name, size and sha256 of each file the source unpacks to. No other
    install's record is a trust anchor. Without the list the game downloads,
    as before. Games sharing a source ship the same list, generated once from
    the catalog's file by the kit's `tools/source_files.py`, so both lists
    come from one run. Hashes and sizes are not game material.
    - The list is what each game's install of the source holds, at the same
      paths: the zip's files, with the one top folder they all share left
      out, or (`--program BTECH.EXE`) those under the folder holding the
      game's program, less what the installs never take (`--leave-out`). `tools/source_files.py --check <list> <install>` on a fresh
      install made by each game confirms it; a game whose install lays the
      files out otherwise never matches and always downloads.
    - Every listed file is copied, hashed as it is written, and its size and
      sha256 must match the list; the copied result must also pass this
      game's own find rules (`find_source`), as a pick would.
    - On any mismatch, a missing or unreadable file, a source folder gone
      part way, or the rules refusing it, the `.part` folder is removed and
      the setup downloads as before. The reason goes in the log (`original:
      shared copy not used: ...`).
  - Then this game writes its own `rebuild-files.sha256` and
    `rebuild-source.txt` (adding `copied_from=<folder>`), and counts as set
    up. The setup's small window shows it as COPYING, with progress.
- **A player's own copy is never copied.** A copy the player installed or
  picked is read in place by each game that finds it: recorded as that game's
  found folder, exactly as its own search would, never copied into
  `L/install` and never written. Copying applies only to a family game's own
  `install/`, as above.
- **The launcher** has no game's list, so it asks the game: `--setup --shared
  [--folder L]` (served, rekit/sdl/setup_serve.h) runs the same copy into
  `L/install` and answers ok and where, or why not ("no other game holds
  these original files"). On a failure the launcher downloads as before and
  hands the file to `--setup --install`, whose install records the source. The launcher and the game behave the same, and the
  file is fetched once whichever side gets there first.
- **Checks:** a recipe without `source_files` never copies; a match copies;
  a source of another sha256 downloads; a
  corrupted file downloads; the source vanishing part way downloads (nothing
  left in `L`); a player's copy is read in place, not copied; an
  interrupted copy leaves only the `.part`, which the next try clears.

### Other games a game needs (2026-11-28)

The MW1 Remake plays on MechWarrior 3's and Pirate's Moon's original files as
well as its own (the 1989 game's). Started on its own, it gets everything
itself, and the setup window appears only when something fails or the
player declines. Under a launcher nothing here runs: the launcher gives the
other games with `--with` and installs what is missing through its own needs
flow.

- **`Game::needs`**, one entry for each other game, in order. Each gives:
  - `key`: its catalog entry ("mw3");
  - `title`: "MechWarrior 3";
  - `folder_name` and `folder_key`: its game folder's name and mark
    ("MechWarrior 3", "mw3"), as that game's own setup makes them;
  - `user_folder_name`: its user folder in the family settings root;
  - `find()`: where its files are now, or "". The game looks wherever that
    game's files may be: the saved and given paths, the family root's marked
    game folders' `install/`, the user folders' `install/`. The kit then also
    looks in that game's own two places below (`<root>/<folder_name>/install`
    and its user folder's `install/`) before any download, so a copy made
    earlier by that game's own setup, the launcher or an earlier run is
    always reused, never downloaded twice;
  - `accept(pick, &why)`: whether a picked folder is a copy it reads;
  - `install(found, out, progress, why, warnings)`: that game's own installer, for a disc,
    image or download (the game's code for that game, as its served
    `--install` runs it);
  - `version`: the version of that game's code the game carries, for the
    catalog's compact sources.
- **Found copies are read in place.** A copy `find()` or a pick names is used
  where it is and never copied. MechWarrior 3's and Pirate's Moon's files
  (625 MB and 323 MB) are not worth duplicating, so the shared-originals copy
  above is only for small sources, such as the 1989 zip.
- **Missing ones are downloaded, after one question.** After the game's own
  files (the fresh setup above, unchanged), the small window asks once for
  everything missing that the catalog offers: "MechWarrior 1 Remake also
  needs MechWarrior 3's and Pirate's Moon's game files. Download them?" with
  the total size, DOWNLOAD and NOT NOW. The launcher asks the same question.
  - Each need's first source that comes whole and matches is installed.
    Sources are fetched one after another, with the same checks, temp folder
    and progress as the game's own ("GETTING MECHWARRIOR 3'S GAME FILES",
    1 of 2), and each file is deleted once installed.
- **Where they go.** Into that game's own place, so the rebuilt game,
  installed later, reads them in place: `<family root>/<folder_name>/install`,
  with the folder claimed with that game's mark (`claim_game_folder`). This
  is the same `L/install` its own setup and the launcher use.
  - When the family root can't be written, or a folder by that name holds
    someone else's files, they go into that game's user folder's `install/`
    (`<family settings root>/<user_folder_name>/install`), where its setup
    looked before the family folder.
  - **Atomic, and one writer wins.** The kit claims the place by making
    `<L>/install.part` (a single `mkdir`, so two writers can't both succeed)
    with its mark, the writer's process id and the time inside. The
    installer fills `<L>/install.part/install`, and when that is whole it is
    renamed to `<L>/install`. A rename over an `install/` that holds files
    fails, and the writer then re-finds.
    - A writer that finds a non-empty `install/`, a `.part` without the
      kit's mark (another setup's), or a marked `.part` whose process is
      still running, writes nothing and re-finds. A marked `.part` whose
      process is gone is a killed try: it is cleared and made again.
  - **Who relies on it.** Each install the kit makes for another game
    writes `rebuild-files.sha256`, `rebuild-source.txt` and
    `rebuild-users.txt` (one line per game that relies on these files:
    `mw1`). That game's uninstall question and the launcher's remove read
    it to name the other games that use these files ("MechWarrior 1 Remake
    uses these files too"; the answer still defaults to No). The game never
    writes into another game's folder in any other way, and never into a
    copy it found.
  - **Scope.** The needs go into the same scope as the game's own install:
    a run for one user uses that user's family root, and never writes into
    an all-users root (a recorded root with `scope=all`, or one it cannot
    write). It never asks for rights; it falls back to the user folder.
  - **On a Mac** such a folder holds only `install/` and the mark. When that
    game's app is later dragged in or moved there (`move_mac_app_into`), the
    folder is its own: marked for its key.
- **The window, only after a failure or NOT NOW.** It opens on a section
  WHAT <GAME> NEEDS with one row each: the game's own files first, then each
  need.
  - A row shows FOUND and where, or MISSING and why (not downloaded, a
    checksum mismatch, offline, declined).
  - Its buttons: RETRY first after a failed or declined download (DOWNLOAD
    when none was tried), then SEARCH AGAIN, PICK A FOLDER and PICK A FILE (a
    disc, image or download, installed into its place as above). GET IT
    FROM THE LAUNCHER is an extra choice when a launcher is beside the game.
  - The own row's actions are the GAME FILES section's, as before.
  - PLAY is enabled only when every row is found, and the status line names
    what is still missing.
- **`SetupResult::needs`**: each need's folder, in order (the game saves them
  as it saves `--with`'s). A game without needs sees nothing new.
- **Checks:**
  - everything found shows no window;
  - a missing need is asked once and installed into the family folder, marked;
  - the root unwritable falls back to the user folder;
  - NOT NOW, a download failure and a mismatch each open the rows with RETRY first;
  - a pick is read in place, or installed when it is a disc or download;
  - PLAY stays off until every row is found;
  - a found copy is never copied;
  - two writers: the second writes nothing and re-finds, and a killed
    try's `.part` is cleared;
  - the users record is written;
  - a per-user run never writes into an all-users root;
  - a Mac app moves into a folder made this way.

### The kit's own file list (BT-191, 2026-12-23)

A controller can't use the system's file window, and a computer that starts
straight into EmulationStation may have none. A game that sets
`Game::file_list.on` gets a list of the kit's own there: the same setup window,
its files drawn by the kit (`src/sdl/file_list.h` holds the list, the setup
screen draws it). A game that doesn't has the screen as it was.

**When it opens.** At each PICK A FILE, PICK A FOLDER or CHANGE FOLDER, the first
of these that holds; otherwise the system's window opens, as before.

| Where | How it is told |
|---|---|
| Anywhere, with a controller | the last thing used was a controller (a button, or the left stick pushed). A key or a mouse button goes back to the system's window |
| No desktop (a console, a Pi showing only EmulationStation) | SDL's video driver is none of `windows`, `cocoa`, `x11` and `wayland` (`picker_possible()`, pickers.h) |
| The Steam Deck's gaming mode | `XDG_CURRENT_DESKTOP` is `gamescope` |
| Linux with a desktop but no portal and no zenity; a file window that fails on any system | SDL answers with a null list, which a cancel never is. The list opens at once, says why, and is used from then on |

**What it shows.** First the places: Home, Downloads, then the drives, USB ones
first, and on Linux and the Mac This computer (`/`). `rekit/places.h` names them
from what the system says is there: the drive letters on Windows, the mounted
volumes on the Mac, `/proc/self/mountinfo` under `/media`, `/run/media` and `/mnt`
on Linux. A USB drive nothing has mounted isn't there: a Pi without a desktop needs
its own automount. The places are asked again every two seconds, so a drive plugged
in appears; one taken out while open leads back to the places. In a folder: its
folders, and only the files that could be the game's (the kit's disc images and
archives, the recipe's programs and known files, `file_list.extensions`). When a
folder is picked, the first row is USE THIS FOLDER. Hidden files are left out.

**A pick that can't be used** comes back to the list, on the same row, with the
reason. A file still being copied is waited for: until its size and time have stood
still for three seconds and, on Windows, no program has it open for writing. One not
touched for ten seconds isn't waited for. If it changed while it was looked at, it is
waited for and looked at again.

**Never in the way.** Every folder, and the list of places, is read on a thread
nothing waits for. A drive that doesn't answer leaves the screen alive: after four
seconds the list says so, and going back works. A big folder shows as it is read. A
link that leads back to a folder it is in goes back there. Names are drawn with the
look's font, and with the system's own for letters it lacks (Arabic unjoined).

**The buttons.** A presses and B goes back, by the letter printed on the controller:
`pad_press()` (controls_input.h, docs/controls.md) says it for all our screens, and the
list's hint names what is printed (`pad_print()`). Up and down (or the stick) move and
repeat while held; left, right and the shoulder buttons move a page.

**The Mac's protected folders.** Opening Downloads, Documents, the Desktop or a USB
drive makes macOS ask the player. Naming one doesn't, so the list names them and
reads one only when the player opens it.

**The search on USB drives.** With the list on, the search that runs before anyone
is asked also looks on USB drives on Windows and Linux: the drive's top and one
folder down, by the same names and sizes. A game with a search of its own sets
`SearchHints::scan_usb` for `find_download`. On the Mac it never does: macOS would
ask the player about a drive before they had chosen anything.

**A crowded or slow folder.** The search looks at every name in Downloads and the
other places, and opens only a file that could be the game's, the known ones first.
A place gets five seconds (`SearchHints::place_ms`), then what was read is judged: a
network folder that stopped answering doesn't hold the search.

**A drive that is huge or doesn't answer (BT-279).** A game that came on a disc is also
looked for on the mounted drives (the folders of `/media`, `/run/media` and `/mnt`; on
Windows the disc drives; on the Mac none). It counts when the game's own files are at the
drive's top or in one of its folders, one level down (`find_on_drives`). The files are
asked for by name: no folder is walked, neither here nor when a folder is picked
(`disc_source.cpp`), so a drive of millions of files costs a few listings. Each drive has a
thread and five seconds, a disc twenty (it may have to spin up). The folders a game may be
installed in are asked the same way, one after another (`find_in_places`): one that doesn't
answer is passed over with those beside it. The setup's window doesn't wait for any of
it (BT-281, under The setup screen). A folder on the drive is found one level down, not deeper;
deeper ones are picked by hand.

**Checks.** `REKIT_PLACES=<folder>` stands in for every place and drive, and a test
run (`RE_KIT_TEST`) without it has none. The kit's tests always set it.

## Signed data (2026-11-26)

`rekit/sign.h` checks Ed25519 signatures (RFC 8032) with Monocypher 4.0.2
(`third_party/monocypher`, CC0 or BSD 2-clause, THIRD-PARTY.md). It is the
family's one copy of that code: mw3-re's launcher checks its catalog and
each release's SHA256SUMS with it too.

- **A signed file** is published with a detached `<file>.sig` beside it.
  The `.sig` holds one or more lines of 128 hex digits, each a signature of
  the whole file's bytes by one key. Keys are 64 hex digits.
- **Several lines are for moving keys.** While a new key comes in, the file
  carries the old key's signature and the new one's. Programs that know
  either key take it, and the old line is dropped once every copy knows the
  new key. A game's recipe lists its keys. mw3-re's launcher also learns a
  catalog's `next_keys` (docs/launcher.md there); the kit has no cache to
  remember them in, so a game relies on the lines.
- **The kit never signs.** The private key is kept outside every repo.
  `tools/list/sign.py` signs, with the key's path in an
  environment variable. The checks sign with test keys only
  (`tests/test_keys.h`, seeded from one byte).
- **Fresh copies.** A catalog and its `.sig` are asked with
  `Cache-Control: no-cache` and `Pragma: no-cache` (`fetch_url`'s `fresh`),
  so a proxy between serves no stale copy: a site may mark its static files
  good for years. A game's files are downloaded without them (their SHA-256
  is in the signed catalog).

## The menu inside a game (2026-11-27)

`rekit/sdl/game_menu.h` is the setup menu over a running game
(docs/plan-in-game-menu.md, step 2b). The game makes one `GameMenu` at its
start from a `MenuHooks` it fills in and its `Theme` (theme.h), and calls
it in two places in its loop:

- **`event(e)` for every SDL event, first.** The game's own events reach it
  through `hooks.deliver`, at once and in order. F1 of the keys
  (Shift+Alt+F1, Cmd+Shift+F1 on the Mac) never reaches the game, down or
  up. Shift and Alt (Cmd) do reach it at once, as every key does, because
  a game may bind them alone (sprint, a held fire mode) and a delay would
  show in play. As the menu opens, everything the game holds down (those
  modifiers, a movement key, a mouse or pad button) gets its up sent to
  the game, and the real ups and key repeats that follow are the kit's.
  Whatever goes down in the menu, a setup under way or not, stays the
  kit's after it closes. Sticks and triggers go to rest for the game as
  the menu opens, and it hears where one is held as the menu closes. Held
  keys never stick on either side. Esc closes the menu. While it is open,
  the menu keeps all input; window, device and quit events still reach
  the game.
- **`frame()` after the game's frame, before it is shown.** When the menu
  or the hint shows, `hooks.draw` gets the picture. That is one RGBA image
  (straight alpha) at the window's pixel size, drawn over the whole window.
  Its `serial` changes only when the picture does. The kit draws it on a
  software renderer of its own (`SDL_CreateSoftwareRenderer`), so every
  game draws it the same way, whatever it renders with: SDL_Renderer, SDL
  GPU or GL.
- **The clock.** `hooks.pause` runs when the menu opens and `hooks.resume`
  when it closes. Each game defines its own pause. A game that runs on
  under the menu even so (a network game) says so with `hooks.runs_on`,
  and the header reads THE GAME IS NOT PAUSED while it does.
- **The pages:**
  - GAME FILES: the copy in use, and CHANGE (RESTARTS THE GAME). That asks
    first, then calls `hooks.restart_for_setup`; the game closes and
    `relaunch_for_setup({"--setup"})` starts it again with its windowed
    setup. No picker opens over a running game.
  - DISPLAY, only when the game lists settings in `hooks.display` (none:
    no section, and the column is as it was). Each `DisplaySetting` is a
    label and its choices in the game's words (a screen shape, window or
    fullscreen, a resolution), drawn as a row of buttons with the one in
    use (`current`, asked as the page draws) lit. Picking one calls
    `choose`; the game applies it, or keeps it for when it can, and saves
    it, and what it returns is said at the panel's foot. The kit names no
    setting: MechCommander Gold lists its screen shape and window mode.
  - UPDATES (step 3; see Updates below): the newest version and every
    newer version's notes, a "Check for updates when <game> starts"
    checkbox, CHECK NOW, the backup line and UPDATE NOW, which asks to
    close the game first. The section shows a count of newer versions.
  - REPORT A PROBLEM: the log's folder, with OPEN THE LOG FOLDER and COPY
    THE PATH, and OPEN THE REPORT PAGE. That page is `hooks.report_url`,
    replaced by the catalog's "report" for the game when one is read
    (`catalog_report`, `set_report_url`; https only).
  - CHECK MY FILES (step 4): the program's folder (`hooks.program_dir`)
    and the game files (`hooks.files_in_use`), each against its record,
    `rebuild-files.sha256` at its top (`rekit/manifest.h`, sha256sum's
    format). The kit writes the game files' record when it installs them
    (`install()` in setup_ops.cpp, the last stage "Recording the files"),
    the one install both the setup window (its first start included) and
    `--serve` go through.
    A game's packaging writes the program's with `tools/files_manifest.py`
    on the finished folder: on the Mac before codesign, on the app's
    `Contents/Resources` (the game's `program_dir` points there; codesign
    refuses a plain file at the top of `Contents`, and the signature seals
    `Info.plist` and the Mach-Os itself; the record is inside the signed
    .app, so writing it afterwards breaks the seal; any Mach-O in Resources
    is left out, as codesign rewrites each), on Linux before the AppImage is squashed, and on Windows before
    the zip and the Setup (`tools/files_manifest.ps1` where the package step
    has no Python: the same bytes). A folder-install update swaps the whole
    folder, so the new record comes with it. The check runs on a thread with a
    progress bar and CANCEL, and closing the menu stops it. Files added
    later (mods, saves) are not looked at, and nor are the files the
    recipe leaves out (`hooks.leave_out`). The page lists up to six
    changed or missing files and logs them all. It says when there is
    no record (a development build, an install from before records).
    Game files with no record go to the game's own check instead
    (`hooks.check_game_files`, the problems in its words). When it finds
    none, the kit keeps their record in the user folder, `checked files/`,
    a file for each folder checked (`write_checked_list`, BT-216), so later
    checks use it: the files may be the player's own copy, where nothing is
    written. A record at the files' own top is read first. A program
    folder with no record only says so. Files the game rewrites in its own
    folder (an original's config file, a high-score table) are listed in
    `hooks.rewritten`: in the record, never compared.
    It repairs nothing. It points to GAME FILES' CHANGE for the game
    files and to installing again over the copy for the program.
  - RESET SETTINGS (step 4): asks first, then copies `hooks.settings`
    (files or folders) to `Backups/<date time> settings` in the user
    folder (`rekit/backup.h`, the newest five kept), then calls
    `hooks.reset_settings`. The game resets them, in memory and on disk,
    because only the running game can. A copy that fails resets nothing.
    The page says where the copy is. Without the hook, the page says the
    game resets its settings in its own options.
  - OPEN MY DATA FOLDER: the user folder, with OPEN and COPY THE PATH.
- **The game's own entries** (`hooks.entries`, each a label and a
  callback) come after the sections. Picking one closes the menu and
  resumes the game, then calls the callback. The callback runs after the
  game has resumed, so a game whose page must open over a paused battle
  pauses again itself. An entry's `available` (null: always) is asked as
  the menu draws. While it says false, the entry is dimmed with its
  `unavailable_note` as a sub-line: the keys and the mouse still light it,
  so the note can be read, but a click or Enter does not pick it (the log
  says why). Revenge's UPGRADES opens only at certain points; MechWarrior
  3's is not reachable in a debug mission run.
- **The start splash** (2026-12-14) comes first, at every start, before the
  game's first picture: black over the whole window, the setup keys as one
  button in the middle and a line under it. A band of light crosses the
  button diagonally from 0 to 3 s, a glint blinks once in its far corner at
  3 s, it holds to 5 s and fades out over 0.8 s while the game's start fades
  in under it. The game holds still until the fade (`holds_game()`, and
  `pause` at its first frame, `resume` at the fade). The line is the game's
  (`MenuHooks::splash_line`), else the kit's "To update or configure the
  game.", which names no setting. The same kit colors in every game. Any key,
  click or pad button skips to the fade, and that input, down and up, never
  reaches the game; the keys themselves open the menu over it.
  `splash_seconds` (5) scales all of it, 0 none; `RE_KIT_TEST=1` none;
  `REKIT_SPLASH_SECONDS` stands in for the setting in checks.
- **The hint** is "SETUP Shift + Alt + F1", bottom left, for the first 10
  seconds of every start (from the end of the splash), from the launcher or not (2026-11-29: it showed
  on the first three starts only, and never from the launcher). Nothing is
  counted; an earlier kit's `setup-hint.txt` is removed once.
  `hint_starts` in the settings is its switch: 0 never, any other value
  every start. `RE_KIT_TEST=1` turns off both the hint and the keys, though a
  game's own button (`show()`) still opens the menu. The hint fades in over
  0.4 s and out over the last 0.8 s, by the clock (the game's frame rate
  does not change it); its `serial` changes only while it fades. It has no ×
  (2026-11-28: the one it had could not be clicked in the games): every
  click, on the hint included, is the game's, and it fades away on its own.
- **Sounds** play nothing under `RE_KIT_TEST`, on the setup screen and in
  the menu, so a test run's presses are silent. The kit's test runner asks
  SDL for its dummy audio driver as well (unless one is set), for every
  test and every program a test starts.
- **Keys in the menu:** Up and Down move through a column. Right goes into
  the page's buttons, and Left goes back to the sections. Enter (a pad's A)
  presses. Esc (a pad's Start) closes. A pad's B goes back, then closes.
  A and B are the ones printed so on the controller (docs/controls.md).
  The mouse lights what it is over and clicks it.
- **Checks:** tests/test_game_menu.cpp, in a test host, with
  `REKIT_MENU_SHOTS=<dir>` saving each page's picture.

### Controllers (BT-163, 2026-12-21)

A game without its own button setup lists its buttons in `MenuHooks::controls`. That gives it a CONTROLLERS page
(each button asked in turn on a pad or the keyboard, saved in the game's settings file), a start hook for games that
never assumed a keyboard, and RetroPie's pad hotkey (Hotkey + North opens the menu, Hotkey + Start held 1 s quits).
docs/controls.md has the format and the rules. Empty: off, and nothing changes for the game.

### Settings without the game (BT-133, 2026-12-21)

`run_configure(hooks, theme)` opens the menu in an ordinary window of its own (never fullscreen, its own SDL renderer,
the MenuImage drawn as a texture) with `MenuHooks::settings_only` set: the column holds DISPLAY, CONTROLLERS and RESET
SETTINGS when the game has them, no GAME FILES, UPDATES, REPORT, CHECK, DATA or game entries; it opens on the first of
those; no splash, hint, launcher notice, update check or live reads. The game fills its hooks as for the in-game menu,
less window, draw, deliver and the clock's pause and resume. Checks: `configure_shows_the_settings_alone_in_its_own_window`
(tests/test_game_menu.cpp), its keys played in by `REKIT_CONFIGURE_KEYS` under `RE_KIT_TEST`.

## Updates (2026-11-27)

`rekit/update.h` is the logic, with no network and no SDL;
`rekit/sdl/update.h` fetches, installs and restarts. A game fills in
`hooks.update` (an `UpdateSource`): its recipe (repo, tag prefix, this
program's tag, the release file it updates from), the signed catalog's
addresses and keys, the paths in the user folder that are backed up, and
for a folder install the path that marks the folder as the game's.
Its main also mends a stopped update first, and its folder packages carry
their record (A folder's update, What a game does for it).

- **The check.** The signed catalog's `homes` (as the launcher reads
  them) are asked in order for the repo's releases. A release counts
  when it is not a draft or a prerelease, its tag is the game's, and it
  has the game's file. Every fetch is capped at 20 s. With
  `RE_KIT_TEST=1` nothing goes over the network.
- **Signed only.** An update installs only from a release whose
  SHA256SUMS has a `.sig` that checks against the game's keys, and whose
  file matches its line there. There is no unsigned fallback; without a
  signature, the page offers the release page.
- **The start-up check** (`StartUpdateCheck`, on its own thread) runs at
  most once a day. It does not run when the launcher started the game
  (`RE_LAUNCHER`), when the player unticked the checkbox, or in a test
  run. Offline it says nothing and does not delay the start. With a newer
  release it shows the corner's UPDATE AVAILABLE notice, whose keys open
  the prompt: UPDATE NOW (to the page, asking to close), NOT NOW, and
  DON'T ASK AGAIN (which unticks the checkbox). The choices live in
  `rekit-updates.txt` in the user folder.
- **The launcher's find** (2026-11-29). The launcher checks for every
  game itself. When it starts a game it knows a newer release of, it sets
  `RE_UPDATE_AVAILABLE=<that release's tag>` (`chr-v1.2.0`) beside
  `RE_LAUNCHER`. The kit takes it only under `RE_LAUNCHER`, and only as
  this game's own tag prefix and X.Y.Z, newer than this copy; anything else
  is logged and ignored. Taken, it shows the same corner notice with no
  request of the game's own. Its prompt and the UPDATES page say to update
  the game from the launcher, with LATER alone: nothing downloads. CHECK
  NOW on the page still asks for itself, as any check the player starts.
- **UPDATE NOW**, once the player agrees to close the game: download (a
  dropped connection resumes), check the signed sums, back up into
  `Backups/<date> update` (the newest five kept, `back_up`), leave the
  update note, then put the update in by install kind:
  - Windows Setup, per-user or per-machine: a hidden helper script waits
    for the game to quit, runs the new Setup silently in the same scope
    (`/CURRENTUSER` or `/ALLUSERS`), and starts the game again.
  - A folder: in place, file by file (A folder's update, below); on
    Windows by the same helper.
  - An AppImage, a Mac app (from the release's disk
    image, swapping its Contents): `swap_in` now. A helper starts the
    game again once this process has gone. What the player put in the Mac
    app is kept (The player's files, below).
  - A folder elsewhere whose release has only an AppImage (the copy is
    that AppImage unpacked): the AppImage unpacks itself
    (`extract_appimage`: run with only `--appimage-extract` in a staging
    folder, none of the game's environment, stopped after two minutes),
    kept only when it holds the program the player started, then put in
    as a folder's release.
  - Nothing changes for an unknown or development install, a copy the
    launcher installed (the launcher updates it), or a Mac app run
    translocated (the page says to move it to Applications).
  - What a kit before BT-250 left beside a folder (it renamed the whole
    folder) is still mended at a start and before an update: an entry that
    stays, left in `<folder>.new` or `.old`, goes back (`mend_stay`), and a
    `.old` holding the game's program is removed (`clear_stale_old`);
    anyone else's stays.

  The game then quits through `hooks.quit` (null pushes
  `SDL_EVENT_QUIT`).
- **The count.** The next start takes the update note and, when it is
  the version the update installed, sends the catalog's `counts` address
  with `kind=update`, `launcher=game` and `via=game`, as the launcher
  sends its own. The same start also counts a fresh setup's install and
  an update put in place by hand, once each, behind the player's switch
  (`docs/counts.md`).
- **An update that did not finish.** When the next start is still the
  older version (a declined Windows prompt), nothing is counted, the
  start-up check runs whatever the day and the checkbox say, and the
  prompt says so once: UPDATE NOW, RELEASE PAGE, NOT NOW (only OK when
  offline). The note is taken either way, so the next start says nothing.
- **What a folder must have** (`folder_update_refused`, before anything is
  downloaded): a `rebuild-files.sha256` that names the game's files, not
  the top of a drive, and every folder that record names readable and
  writable. The player's files in it are no reason to refuse (BT-250), nor
  is a folder of theirs that can't be read.
- **The kit's own update log** (2026-11-28). Each step of an update is
  also appended to `update.log` in the user folder (never beside the
  program), one line after the local time: UPDATE NOW (marked `== `),
  the download and its source with the signed sums checked, the swap (or
  the Windows swap after the game closes), the updated words with the
  backup, any failure, and from the next start "finished A to B" or "did
  not finish" with the helper's reason. A game's own log may start anew
  each time, and a restarted Mac app's output goes nowhere; this file is
  kept across the restart. It is rewritten whole through a `.new` file,
  trimmed to the last 5 updates and 200 lines (`append_update_log`,
  `trim_update_log`), and writing it never stops an update.
- **Checks:** tests/test_update.cpp (the logic), test_update_sdl.cpp and
  test_update_menu.cpp against `file:///` stand-ins signed with test keys
  (tests/update_world.h), with `REKIT_MENU_SHOTS=<dir>` saving the prompt
  and the page.

## Where a game lives: the family folder (2026-11-28)

The one reference all six games (MechWarrior 3, Pirate's Moon, the MW1 Remake,
MW1 Rebuild, Inception, Revenge) and the launcher build from.

**The rule** (decided 2026-11-22 and 2026-11-28). The player picks where a game
installs, and the pick is followed. The default is where the other games already
are. Each game has one folder, L, holding its program and the original game's
files (`L/install`). Saves, settings and mods stay in the game's user folder
(`SDL_GetPrefPath("BattleTech", "<Game>")`). Every game's folder sits in one
family folder, with the launcher at its root.

### A family of games (BT-84, 2026-12-18)

Everything below names the BattleTech family. The kit takes those names from one
`rekit::Family` value (`rekit/family.h`), so another family of games (retro-re,
BT-83) gets folders of its own from the same code:

| Field | BattleTech | Used for |
|---|---|---|
| `folder` | `BattleTech` | `<user data>/<folder>/<Game>`, the settings root, the default roots' last folder, a run's parent `may_record_run` accepts |
| `old_folder` | `MicroProse` | the earlier user folder a player's saves move from once; `nullptr` for none |
| `root_record` | `battletech-root.txt` | the root record's name in the settings root |
| `launcher` | `BattleTech launcher` | "for the BattleTech launcher" in the program record |
| `example_root` | `C:/Games/BattleTech` | the setup screen's made-up example rows |
| `saves` | `saves and pilots` | the menu's RESET SETTINGS: "Your saves and pilots stay as they are"; `nullptr` for "saves" |
| `report_name` | unset | `f=` at the start of the counts its games send themselves (docs/counts.md); `nullptr` for none |

`rekit::family()` is the process's family: `kBattleTechFamily` unless the game
calls `rekit::use_family(f)` at the start, before any folder lookup, with a
constant `f`. One process serves one family. Each place and line the BattleTech
value gives is the same, byte for byte, as before families existed
(`family_battletech_names_every_place_as_before`), and a second family never
reads or writes the first's folders, record or user data
(`family_a_second_family_keeps_off_the_first`). A moved data folder's two marks
(`data_folder.h`) are `mw3-data-folder.txt` and `mw3-data-copying.txt` in
BattleTech and `rebuild-data-folder.txt` and `rebuild-data-copying.txt` in any
other; the old names are read in every family. `kFamilyOrg`, `kOldOrg` and
`kFamilyRootRecord` stay as the BattleTech value's fields, for the games that
name them until they read `family()` (BT-86). The words a game passes in itself
(a menu's "change them in the BattleTech launcher") are the game's.

### The family folder and each game's folder

| Platform | Family root (the default) | A game's folder L |
|---|---|---|
| Windows, per-user (the default) | `%LOCALAPPDATA%\Programs\BattleTech` | `<root>\MechWarrior 3\` |
| Windows, all users (an option) | `%ProgramFiles%\BattleTech` | the same under it |
| Mac | `/Applications/BattleTech`; if that can't be written, `~/Applications/BattleTech` (logged) | `<root>/MechWarrior 3/`, holding the .app |
| Linux | `~/BattleTech` | `<root>/MechWarrior 3/` |

Game folder names, the same everywhere (the launcher's `game_folder_in` names):
"MechWarrior 3", "Pirate's Moon", "MechWarrior 1 Remake", "MechWarrior 1
Rebuild", "Inception Rebuild", "Inception Remake", "Revenge Rebuild". "Pirate's Moon" has an
apostrophe: every Setup `[Code]` string, batch script and shell command quotes
it, and each piece that builds these paths has a test with that name.

**Tests never touch the real Mac folders (2026-11-29).** The Mac default probes
the folder it picks (a file made and removed), which changed a player's real
`/Applications/BattleTech` during a kit test run. A test program links the
`rekit_test_build` target (`src/test_build.cpp`, compiled with
`REKIT_TEST_BUILD`; `rekit/test_build.h`), and in it `REKIT_APPLICATIONS`
stands in for `/Applications`, with or without `RE_KIT_TEST`. A shipped program
never links it, so no variable moves its `/Applications`. A program run under
`RE_KIT_TEST` without the test build (a game's test that starts the shipped
program, or a test target that hasn't linked `rekit_test_build` yet) gets
`/var/empty/rekit-test-applications`, which no one can write: it fails, never
touching the real folder. Every game's test target that reaches the kit's Mac
paths links `rekit_test_build`. Kit, setup and `--setup` test runs on the Mac go
through `tools/macos/test_sandbox.sh <command>`: a write under `/Applications`
or the account's real `~/Applications` kills the run (exit 137), so a test that
reaches a real install dies instead of changing it.

- The program sits directly in L, beside `install/`, for every kind, including
  a copy the launcher installs. So a copy installed either way is the same copy.
- L carries the game's mark, `rebuild-game-folder.txt` (`game=<key>`). The
  Setup writes it from `[Code]`, a game writes it on its first run, and the
  launcher writes it when it installs a game. No release ships it.
- `/Applications/BattleTech` (or any root) already holding other games'
  folders is simply the family root: a game folder inside it is made and marked
  beside them. Only a game folder by this game's name that holds something and
  is not marked is refused.
- A game never loads code from `install/`. In an all-users install, `install/`
  can be written by every user: it is made with `[Dirs] Name:
  "{app}\install"; Permissions: users-modify`.
- Only those folders (`install/`, and a game's `video/` and `music/`) can be
  written there: `{app}` itself is the administrators'. So nothing is put
  together beside them. A new copy of a folder that is there is staged inside
  it (`stage_folder`: `<out>/.rekit-stage`) and put in place there
  (`put_in_folder`): the old entries are moved aside into `.rekit-old`, the new
  ones moved up, and `.rekit-filling.txt` holds the phase. The folder itself
  is never renamed or removed, so its rights stay. A stop while staging leaves
  the old copy whole, and the stale stage is cleared. A stop after the mark is
  finished forward (`finish_fill`). The swap beside (`<out>.new`) stays for a
  folder that isn't there yet (2026-11-29).

### `rekit::game_location(program, key, name, kind)`

Every game asks this for L and uses `L/install` as its setup's `default_out`.
Checked in order:
1. **The folder holding the program carries this game's mark:** that folder is
   L. On a Mac, the folder holding the .app.
2. **By kind:**
   - **A Setup copy:** its folder (`{app}`).
   - **A zip, tarball or unpacked AppImage:** its own folder, only when that
     folder is marked (step 1) or holds nothing but the package's own files
     (those its `rebuild-files.sha256` names) plus the `stay` entries and the
     kit's files. Never by its name alone: the original game's own folder is
     often called exactly "MechWarrior 3". Otherwise (unpacked flat onto the
     Desktop, or dropped into the original's folder) it goes to step 3, logged.
   - **An AppImage, wherever it is:** `<family root>/<Game>`. A moved or
     replaced AppImage keeps its files.
   - **A Mac app, or its game folder, directly in /Applications or
     ~/Applications:** the first-run move below.
   - **Any other Mac app:** the folder holding it, only when marked (step 1)
     or holding nothing but the app plus the `stay` entries and the kit's
     files: the dmg's `<Game>` folder wherever the player put it. An app
     dragged loose into Downloads or the Desktop goes to step 3. Either way
     the app is never moved: it is the player's pick.
3. **When L can't be written:** the user folder's `install/`, as before,
   logged. A game never fails to set up because of where it was put.

### The family record: `battletech-root.txt`

It lives in the family's settings root, the parent of every game's user folder:
- Windows: `%APPDATA%\BattleTech\battletech-root.txt`
- Mac: `~/Library/Application Support/BattleTech/battletech-root.txt`
- Linux: `${XDG_DATA_HOME:-~/.local/share}/BattleTech/battletech-root.txt`

The format is UTF-8 `key=value` lines, read as plain lines (Inno Pascal:
`LoadStringsFromFile`, then split at the first `=`). Unknown keys are ignored. It
is written atomically (a temp file, then a rename):

    root=C:\Users\x\AppData\Local\Programs\BattleTech
    scope=user
    by=mw3
    at=2026-11-28

- `root` (required): the family root last used.
- `scope`: `user` or `all`.
- `by`: who wrote it: `launcher`, `mw3`, `pm`, `mw1`, ...
- `at`: an ISO date.

**Read** for every default: the Setups' `DefaultDirName` (`[Code]`), the
launcher's install question, `game_location`, and the finds of an existing copy
(the launcher's link and the mark rule look in the recorded root as well as the
platform default). With no record, the platform default.

**Written** only by a placement:
- a Setup, after it installs;
- the launcher;
- an explicit pick in a game's own setup or files screen;
- a Mac first-run move into `<root>/<Game>`.

An install to the default writes it too, so the first install pins it, and the
last explicit pick wins. A zip, tarball, AppImage or Mac app that is simply run
writes it only when its game folder's parent is already the recorded root, the
platform default root, or a folder named BattleTech. A zip run from Downloads
never makes Downloads the family default. A copy run from a read-only or
translocated place (the dmg, a quarantined app) never writes it.

**A pick** follows `game_folder_in(pick, key, name)`: the pick itself when it is
missing, empty or already this game's; else `<pick>/<Game>`. The root recorded
is the parent of the resulting game folder. Picking `D:\Games` gives
`D:\Games\MechWarrior 3` and `root=D:\Games`, so the next game defaults to
`D:\Games\<its name>`.

**Edge cases:**
- A recorded root that is gone or can't be written: the platform default,
  logged, never a failed install. A missing root that can be made again is made.
- Scope: a per-user install skips an `all` root it can't write. An all-users
  root never becomes a per-user default for a user who can't write there.
- Uninstalling the last game leaves the record. That is fine: it falls back as
  above.

### Updates keep L's files

`UpdateSource::stay` defaults to `{"install", "music", "video", "rebuild-game-folder.txt"}` (`music/` and `video/` are what `media_dir` puts in a marked L). A
game that keeps more in L adds its own names (Revenge's `REVENGE.CFG`). A folder
update moves them into the new copy before the old one goes aside (the Updates
section).

**A folder update touches only the game's files** (A folder's update, below).
`game_location` still never treats a flat-unpacked folder as L. A
launcher-installed copy is updated by the launcher as it swaps its own, or by
the game when the launcher asks (`"update": 2`).

**One copy, one updater**, decided by the copy's kind:
- **A Setup copy** (an Inno uninstaller beside the program) is only ever
  updated by its Setup. When the launcher finds one, it updates it through the
  game (`--update`, the kit then runs the Setup), so Add/Remove stays right. The
  launcher never writes over a Setup copy's files.
- **A launcher-installed copy** (no uninstaller) is updated by the launcher.

### Existing installs (moved over correctly)

A player's own pick is never moved. Only a copy in an **old default place**
moves into the family folder. The old defaults:

| Game | Old Setup default |
|---|---|
| MechWarrior 3 (combined, and alone through 1.8.2) | `{autopf}\MechWarrior 3 Rebuild` |
| Pirate's Moon | `{autopf}\Pirate's Moon Rebuild` |
| MechWarrior 1 Remake | `{autopf}\MechWarrior 1 Remake` |
| MW1 Rebuild, Inception, Revenge | `{autopf}\MechWarrior 1 Rebuild`, `{autopf}\Inception Rebuild`, `{autopf}\Revenge Rebuild` (all users by default; per-user under `%LOCALAPPDATA%\Programs`) |
| A game the launcher installed (all six) | `%LOCALAPPDATA%\BattleTech\games\<key>` (mw3, pm, mw1, mw1r, chi, chr); the launcher moves these itself |
| The original's files so far (every game) | the user folder's `install/`: `%APPDATA%\BattleTech\<Game>\install`, Mac `~/Library/Application Support/BattleTech/<Game>/install`, Linux `~/.local/share/BattleTech/<Game>/install` (the one-time move below) |
| Mac, every game | an app loose in /Applications |

- **The scope stays the previous install's.** Every Setup published
  before this defaulted to all users (an HKLM record in Program Files). A
  new Setup, run by hand or by an update, finds a previous install of the
  same AppId in either scope and keeps that scope: Inno's
  `UsePreviousPrivileges=yes` (the default) with
  `PrivilegesRequiredOverridesAllowed=dialog commandline` skips the
  scope question and elevates for an all-users install. There is never a
  second install or a second Add/Remove entry. Per-user is the default
  only for a first install. An all-users copy in an old default moves to
  `%ProgramFiles%\BattleTech\<Game>` by the rules below, and its record
  stays HKLM. Moving an all-users copy to per-user isn't offered: that
  would need the HKLM copy's uninstaller run elevated, for no gain.
  Tested on a real all-users install when built (the in-game update
  already passes `/ALLUSERS` for one).
- **An interactive Setup over an older one:** `UsePreviousAppDir=no`, and
  `DefaultDir` returns the previous InstallLocation when it is not an old
  default (the player can still change it on the folder page). An old-default
  copy is moved:
  1. It installs into the family folder, with one registration following.
  2. The old copy's program files are removed from the old folder. Only the
     files in the old install's own record are removed: its uninstaller, or its
     file list. The folder goes only if it is then empty, since a player may
     have put things there.
  3. Shortcuts are made again, and a pin is moved only on an exact target.
- **A silent Setup run by an older kit's in-game update:** installs in place.
  That kit restarts the old path, so a move would leave a "Windows cannot find"
  box. The `[Code]` `DefaultDir` returns the previous InstallLocation when
  `WizardSilent` and no `/DIR` was given (`GetPreviousData`, or the registry).
  - Proof: an old kit runs the new Setup silently. One record, the old path
    runs the new version, and the next update moves it.
- **This kit's Setup update** passes `/DIR=<family path>` only for an
  old-default copy, and otherwise passes the registered InstallLocation. It
  restarts from the registered InstallLocation, not the old path. So an
  old-default copy moves at its next update.
- **The Mac dmg** never contains a "BattleTech" folder. Dragging one onto
  /Applications where one exists makes Finder offer Replace, which would delete
  the other games. It ships the `<Game>` folder (the .app and nothing else) and
  an Applications link, so a drag gives `/Applications/<Game>/`.
- **A Mac game folder or app directly in /Applications or ~/Applications**
  (every Mac install so far, and a fresh drag from the dmg): the first run of
  this kit's game, or its in-game update, moves it into `<root>/<Game>/`, once,
  and records the root. Not from a read-only or translocated path (run from the
  dmg, or quarantined). Anywhere else is the player's pick and stays.
  1. It makes and marks the folder, refusing one by that name that holds
     anything and is not marked.
  2. It swaps the update in.
  3. It renames the app into the folder (same disk).
  4. It restarts from there.

  A failure leaves it updated where it was. Whether the Dock's icon follows is
  checked on a real Dock before the notes say anything.
- **Zip and tarball copies** stay where they are: their folder is their L.
- **The original's files in the user folder's `install/`** (every copy so far):
  read there through the fallback, then moved once into `L/install` on the
  first start of the new version.
  - It moves only when the game owns that folder (its manifest or mark): never
    a player's own copy, and never a re-download.
  - On the same disk it is a rename. Across disks, free space is checked first:
    if it is short, the files are read where they are and that is logged.
    Otherwise a copy, a check, then a removal; never half moved.
  - The move also repoints what names the folder: the game's own record (MW3
    `mw3.cfg` `install=`, a kit game's setup record) and the launcher's. The
    launcher re-reads the game's `--status` `where` at its next look and saves
    that. It never keeps pointing at the old folder.
  - The kit's `move_user_install(from, to, owned, remembered)`
    (`rekit/game_location.h`) does the move. The game says what it owns
    (`owned`) and which copy its record names (`remembered`: a player who
    chose another copy since keeps theirs, nothing moved), then repoints its
    record and marks L. Only another disk turns a refused rename into a copy;
    a file held open or no rights moves nothing. Every copied file is checked
    against its source (size and SHA-256) before the old copy is removed:
    copy, verify, then remove. The copy's files are made
    writable (a CD's are read-only), and removals clear read-only first. A
    stopped copy leaves `<to>.part` holding `rekit-move-part.txt`, which the
    next start clears; a `to` still holding it is a finished copy, completed
    then. Anything else by that name is left alone and the files are read
    where they are.
  - An `L/install` that already exists (an all-users Setup makes it, with
    rights for every user) is never renamed over, on any disk: a renamed
    folder keeps the user folder's rights, and Windows renames onto no
    folder. It is filled by copy, the files taking its rights:
    `rekit-move-fill.txt` is written first, turned into
    `rekit-move-part.txt` when the copy checks, and the old copy is removed
    after that. A fill stopped part way is cleared on the next start (only
    the files the old copy holds, by name), then made again; anything else
    found in that folder is left alone and nothing moves (2026-11-29).
  - On Windows, a folder renamed to another volume is refused as "access
    denied", not as "another disk": a refused rename whose two volumes
    differ is copied too.

### A player's own copy is read where it is

A found installed copy is used where it is, at once, on a first start; CHANGE
stays in the menu. Only a disc, an image or a download is copied, into
`L/install`.

**Read in place means never written.** A game never writes into a player's own
copy that it reads in place: no saves, no settings, no temp files. An original
that saved into its own folder is redirected to the user folder. If the copy
becomes read-only or goes away, the files screen opens. Each game's port is
checked against this rule.

The launcher contract: `--setup --look <pick>` answers `in_place: true` with
`where` set to the player's folder for an installed copy. The launcher sets it
up at once, with no INSTALL step. A disc, image or download answers `ok` with
`into: <L>/install`.

**One rule, the game's** (2026-11-28): `Game::in_place(found)` returns the
folder (or file) a find is read from where it is, or "" when it is copied.
`--look`'s `in_place` and `where`, the confirm screen's words ("Played from"
for a copy read in place, "Into" for one copied) and the install
(`detail::install`, used by the screen's GO and by `--install`) all ask the
same `detail::in_place_dir`. It is never asked for a download's find (a
temporary folder) or when the player picked a folder to copy into. The game's
own copy (`default_out`) is always used where it is, as before. A copy read in
place is not claimed and gets no record (`rebuild-files.sha256`) from the kit:
nothing is written into it.

#### A single file read where it is (BT-197)

A game that is one file (a console dump, a disc image) can ask for the same: `Game::file_in_place`. Off, a file is copied
as ever. On, a picked file is remembered, `install_dir` and `where` are the file's own path, and nothing is copied.

- **What counts:** one plain file on disk, found as a disc (`Found::kDisc`, `on_disk`), or one in a picked folder.
  `Game::in_place`, when set, is asked too and can say no. Copied instead: a file inside an archive (it is unpacked, and
  the words say so), a `.cue` (its tracks are other files), a disc in a drive, a download, and a file where the kit or
  the launcher deletes: a download's folder, the install, the user folder, the program's folder.
- **What the game must give:** `SetupOptions::program_dir` and `user_folder`. A file in the program's folder would be
  lost at an update, and only `program_dir` tells the kit where that is. With either empty the flag does nothing: every
  file is copied, and the setup screen's log says why.
- **What is remembered** (`rekit/own_file.h`): `setup-kit-own-file.txt` in the user folder, with the path, size, time,
  the SHA-256 of about 190 KB of samples, and the drive's name with the path on it. Written when the setup ends with a
  file, or by `--look` (the launcher asks nothing after it); removed when files are copied in instead.
- **At each start** the game asks `own_file(user_folder)` and opens the `path` it gives. In `--status` it asks with
  `OwnFileLook::kStatus` (a file with the same size and time is not opened, nothing is written) and passes the answer to
  `own_file_status`. Not ready: it opens the setup, which says why on GAME FILES and takes nothing by itself.
- **Moved, renamed, deleted or replaced:** said, with where it was, and asked for again. The record stays, so a file put
  back is ready again. A change outside the samples that keeps the size is not noticed.
- **On a drive that is away:** said, naming the drive. Back in, it is ready at the next start or SEARCH AGAIN. The drive
  letter or mount name may change: the same path is tried on each drive there, and only a file with the same size and
  samples is taken. The other drives are looked at only when the file isn't at its path. Moved to another folder of the
  drive, it is asked for.
- **Never deleted or moved:** a second setup leaves the earlier file alone. An uninstall that would remove a folder
  holding it is refused, naming the file. No words say it may be deleted; COPY IT INSTEAD, on the confirm screen, copies it.
- **On a Mac,** Downloads, the Desktop, Documents and other drives are guarded. Apple's documentation (Information
  Property List, `NSDownloadsFolderUsageDescription` and `NSRemovableVolumesUsageDescription`): a file picked in the
  system's file window may be read "right away and any time in the future"; without that, macOS asks once for the
  folder and remembers the answer. The pick counts for the program that showed the window. So a file picked in the
  launcher, in the kit's own list or found by the search can bring that one question when the game first reads it.
  Remembering needs a stable signature: an unsigned or ad hoc signed build is asked again after each update. Refused,
  the game says so, and picking the file again in its own window settles it. A game that reads files there should
  give those two keys its reason.

### The mark (2026-11-28)

`rebuild-game-folder.txt` says which game's folder L is. It is written by
`claim_game_folder` (a new or empty folder), by `mark_game_folder` (a folder
that already holds the game's program, which it judges itself: with a
`rebuild-files.sha256`, only the files that record names, the `stay` entries
and the kit's own files; without one, only the `stay` entries and the kit's
own files; never a drive's top, a home folder or its Desktop, Documents or
Downloads, nor a folder carrying another game's mark), by a Setup's `[Code]`
and by the launcher.

### A folder's update (BT-250, 2026-12-24)

`rekit/folder_update.h`. The game's folder is never renamed, and only what
its record (`rebuild-files.sha256`) or the new release names is touched. It
may be Downloads, with hundreds of files of the player's: none of those is
moved or opened.

1. **Prepared**, the game still running. `.rebuild-update` in the folder
   (so on its disk): `new/` is the release unpacked, checked against its own
   record; each file that is the same already is left out. Every folder to
   be written to is tried first. Then `journal.txt`: each step in order,
   with the new file's sum, written and flushed. Nothing of the copy has
   changed.
2. **Swapped.** Each old file gets a second name in `old/` (a hard link, or
   a copy where the disk has none), then the new file is renamed over it in
   one step. A folder of the player's where a file must go, or a file where
   a folder must, goes to `aside/`. The order: data and the record, the
   libraries, the program last. On Windows the helper script does this once
   the game has quit. It first opens each library and the program to write,
   so one in use stops it before anything is changed, and it waits out a
   file a scanner holds.
3. **Finished** (`mend_folder_update`), at once where the game swaps by
   itself, else at the next start: the launcher's `rebuild-game.txt` (the
   script has done it already when nothing stopped it), the files only the
   old version had, then `old/` and `aside/`. A file there that the old
   record names with the same sum is the game's and is deleted. Anything
   else is the player's, one of the game's they changed included, judged
   only now as the game may write until it quits: it goes to `kept files`,
   and the update log says so.

**A stop.** The next start looks at the journal. The new program still in
`new/`: each swapped file is put back from `old/`, an added one deleted (by
its sum), what went aside returned: the old version, whole. The program
swapped: step 3 goes on. Both can stop and be repeated anywhere. No journal:
only the preparation goes.

**What a game does for it**, from its first release with this kit on:
- It calls `sdl::mend_update_at_start(<its user folder>)` first thing in its
  main, before it opens its data or answers any verb, `--status` included.
  Without a stopped update there it does nothing. `StartUpdateCheck`,
  `--update` and `--uninstall` do it too, but later: a stopped update could
  have left the wrong data beside the program until then.
- Every package has the record `rebuild-files.sha256`, written when CHECK MY
  FILES says (`tools/files_manifest.py`); in a plain folder (the Windows
  zip, a Linux folder) at its top. A release without it is refused as an
  update of a folder, and an installed copy without it can't be updated in
  place: its files can't be told from the player's.

**What is left.** A stop in the moment between the first library and the
program leaves the old program with new libraries. Newer libraries usually
serve an older program, and its start then puts all back. If it won't start:
unpack the release again over the folder. The next start sees the new
program and finishes from there.

**One at a time.** `.rebuild-update.lock`, an open handle or `flock` the
system frees with its process (`FolderLock`). The game holds it from the
preparation on, on Windows until it quits; then the script takes it. A
second start waits up to 10 seconds, an UPDATE 5 and then says another is at
it, the script waits 30 seconds and then leaves the old version. A start that gets
in between the two puts the prepared update away, and the script says so.

**The launcher** passes over both names, as every name beginning with
`.rebuild-`, at an update and an uninstall. This one mends the update first
(`mend_folder`). One released before (2.6) leaves `.rebuild-update` as it is:
an update puts its new copy in and the next start sees another version's
program there and keeps it; an uninstall leaves the folder with
`.rebuild-update` in it, which may be deleted by hand.

**A copy from a kit before this** is a plain folder with a record, all this
needs. The other way round, a release whose kit is before this one: on Windows
nothing finishes the update, so `.rebuild-update` stays until a newer copy
starts there. `tests/test_folder_update.cpp` kills the program at every change on
the disk, and the script after every step.

### The player's files (2026-12-23)

A player may keep files of their own in any folder of a game's: a note, a
mod's files over the original's. The rule, for the kit and the launcher
(`rekit/player_files.h`): only what a list names as the game's is deleted.
Everything else goes back where it was, or into a folder named `kept files`
when it can't. Every change on disk goes through `disk_step`, so a check can
stop or fail each one (`tests/test_player_files.cpp`).

- **A Mac app's own update** (`swap_in`'s `kept`, `drop_app`). The app's seal
  (`_CodeSignature/CodeResources`) names its files. The rest of the old app
  goes to `kept files/<App> app/...`, never into the new app, whose
  signature it would break: beside the app when it is in its game's own
  folder, else in the user folder. Told by name only: a file of the app's
  that the player changed is replaced. The new copy's program and seal are
  written first and an old copy's go last, so a copy left by a stop is told
  apart and cleared by the next update. The launcher's own update does the
  same, clicked or put in place at a start: its settings folder's
  `kept files` takes them.
- **A Mac copy the launcher installed, asked to uninstall itself**
  (`uninstall_copy`): the app goes the same way, its player's files to
  `kept files` in the game's folder. The launcher's record goes only once the
  app is gone, so one that stopped can be asked again.
- **The original files set up again** (`put_in_folder`, `swap_in_folder`:
  `drop_old_install`). `install`'s `rebuild-files.sha256` names the game's
  files. A file it doesn't name goes back to its own place in the new copy.
  One the new copy also has, and a game file that was changed (its SHA-256
  differs: classic mods write over the original's), go to
  `install/kept files`. The names put back are listed in
  `rekit-player-files.txt` first, and `write_manifest` leaves those and
  `kept files` out, so the new list never takes them for the game's. With no
  list (a setup before 2026-11-29) only what is the same in the new copy is
  deleted.
- **`install` removed at the player's word** (`remove_install`, the
  launcher's UNINSTALL AND REMOVE GAME FILES). Renamed to
  `.install.removing`, then its game files go and the rest goes to
  `kept files/install` beside it. A later start finishes one that stopped
  (`finish_install_removals`). With no list it is refused.
- **A list made later.** Until BT-216, CHECK MY FILES wrote the first list
  of files that had none into their own folder, a player's own copy
  included, from whatever was there, a mod included. Those lists are still
  read for checking and never deleted for that, and count as no list for all
  of the above. `rekit-list-made-later.txt` beside one says so. Lists made before there was that file are told by
  their time: over an hour after the setup's own marker file's
  (`list_made_later`). Where that can't tell (an `install` copied since, whose
  files all have the copy's time, or one checked within the hour) the list is
  taken for the setup's, and a mod that was there when it was made still
  counts as the game's.

**A mark never licenses a delete.** It decides where a game's files go and
which folder `game_location` names, nothing more. Removal code deletes only
what it installed: an install's own marker file inside a folder it made
(`swap_in_folder`, `clear_stale_old`'s `.old`), the program's own file and the
manifest's names for a folder update (`folder_update.h`), or a Setup's own file
record. Checked 2026-11-28: no `remove_all` or delete in the kit is gated on the
game-folder mark.

### How it is built (2026-11-28)

- `rekit/family_root.h`: the record (`read_family_root`, `write_family_root`),
  `default_family_root`, `family_root` (the record with its fallbacks) and
  `may_record_run` (the BattleTech-parent rule).
- `rekit/game_location.h`: `game_location` (returns L, or "" with `why` for the
  user folder, and `move_mac_app` for a loose app), `move_mac_app_into`.
- `rekit/sdl/update.h`:
  - `move_loose_mac_app_at_start`, which a game calls first thing; true means
    it was moved and started again from its new place, and this run quits.
    An in-game update restarts the app where it was, so the move happens at
    that restart: one path for both.
  - `setup_move_dir` with `UpdateSource::game_name` and `old_defaults`: the
    Setup update's `/DIR` for an old-default copy, restarting the program from
    that folder.
- A game sets `UpdateRecipe::kind` to its kind so the catalog's name for that
  kind is used.
- `rekit/game_folder.h`: `mark_game_folder` for a package's own folder once the
  original's files are set up in its `install/` (The mark, above), so no game
  writes the mark's words itself.
- `rekit/sdl/setup_screen.h`: `Game::in_place`, the game's read-in-place rule
  (A player's own copy is read where it is).

### Release file names from the signed catalog

Released kits ask for one exact name: the game's built-in `UpdateRecipe::file`,
with `{tag}` replaced by the whole tag. From this kit on, the game's entry in the
signed catalog (keyed by `recipe.key`) may give the names, which win over the
built-in ones, in a key of their own:

    "files": {"windows": "Mech3-v{version}-win64.zip", "windows_setup": "Mech3-Setup-v{version}.exe",
              "mac": "Mech3-v{version}-mac.dmg", "linux": "Mech3-v{version}-x86_64.AppImage"}

- The order: `files`, then `assets`, then the built-in name. `assets` stays as
  it is: launchers up to 2.2.0 read it, require `{tag}` in each name, and drop
  an entry that breaks that, so `{version}` names never go there.

- `{version}` is `X.Y.Z` without the tag's prefix (tag `pm-v1.4.3` gives
  `1.4.3`); `{tag}` stays the whole tag.
- The launcher reads `files` too from 2.3.0, with `assets` as its fallback.
- A later rename then needs only the catalog. Releases also carry copies under
  every name a released kit still asks for, until the download counts show
  those copies are no longer fetched.

Names from 2026-11-28: `<Name>-v<version>-<platform>` and
`<Name>-Setup-v<version>.exe`, with no tag prefix repeated: Mech3, Mech3-PM,
Mech1-Remake, Mech1, Inception, Inception-Remake, Revenge, BattleTech-Launcher.

A Mac disk image (2026-11-28) holds the game's folder `<Game>/` with the app inside, the Applications link and
`Read me.txt`, so the folder dragged to Applications is the game's (Where a game lives). A released kit's update
takes only an .app at the image's root, so the old-name copies stay flat (the app at the root): a separate image of
the same signed app, never a byte copy of the new one. The update (`disk_image_app`) takes the root .app, else the one
.app in the one folder; files, other links and dot names are not counted; an .app that is a link, two apps or two
folders are refused, the detail in the update log. The image is attached with `-noverify` (BT-98,
`disk_image_attach_args`): on a file it has not seen, hdiutil first checks the image's own checksums, 2 to 4 s for a
62 MB image, and the update's file has already matched its line in the signed `SHA256SUMS`.

## Settings (2026-11-28)

The kit's tunable values live in data, not in the code (`rekit/settings.h`, `assets/setup-kit-settings.json`):
the start splash's time, the hint's starts, time and fades, CHECK MY FILES' list length, the menu's volumes, REPORT A PROBLEM's page, where
the signed catalog is asked, how often the update check and the live values run, and the network time limits.

Layers, each over the one before:

1. the kit's defaults (equal to its behavior before the file, so a missing file changes nothing);
2. the shipped file, `setup-kit-settings.json` beside the game's program (`program_dir`: Contents/Resources on the
   Mac). Each game ships its own copy, with its own `report_url` and `catalogs`, and lists it in its record;
3. the live values from the signed catalog: its top-level `setup_kit` (every game), then the game's entry's
   `report` and `setup_kit`. The menu asks the catalog on its own thread at most every `live_every_hours` and keeps
   what it read in `<user_folder>/setup-kit-live.json`, so a change reaches players without a release, offline too;
4. the player's own copy of the file in the data folder.

Each value is clamped to its range; a wrong type, or an address that is not https://, keeps the value before, and
the log says which. Never in the file: the signing keys, https-only, checksum and signature checks. The catalog's
values are trusted only because its signature checks against the keys the game was built with.

When the kit contacts the network on its own: the start-up update check (at most every `update_check_hours`, only
when the player left "Check for updates when <game> starts" ticked, never under the launcher), and the live values
above (at most every `live_every_hours`, under the same two conditions, or when the player opens the menu). Nothing
in a test run (RE_KIT_TEST). Everything else (CHECK NOW, UPDATE NOW, the original files' download) is the player's
press.

The update source's `keep_now` (2026-11-28) is asked at backup time, for saves made after the start.

## Names on Windows (2026-11-29)

SDL gives every path as UTF-8 (the user folder, the program's folder, a
picked file), and the kit and the games hand those bytes to
`std::filesystem` and the C file calls, which read them in the process's
ANSI code page. Each game's program carries a manifest naming UTF-8 as that
code page (`<activeCodePage>UTF-8</activeCodePage>`), so the two are the
same, and every game's package build refuses a program without it. Windows
before 10 version 1903 ignores that setting; a name outside the system's
code page (a user name like "José" on some systems) is then read wrong.
Nothing is changed for that case. The menu inside a game logs one line at
its start when the code page is not UTF-8 (`rekit/code_page.h`), so a
player's report on such a system explains itself; a program without the
menu (the launcher) calls `code_page_note()` itself.

## Where the code comes from (mw3-re, 2026-11-21)

| Kit piece | From | Notes |
|---|---|---|
| archives, cooked sectors | `src/mech3/source_archive` | already game-free |
| cue sheets, CD audio | `src/platform/cue_audio` | already game-free |
| InstallShield 5 | `src/mech3/patch_import` (`read_installshield`, the in-place reader) | split from the 1.2 patch's recipe |
| ZIP, deflate | `src/gamez/zutil/zutl_zip` | game-free |
| staging, safe paths, space | `src/mech3/source_install` | split from MW3's layout |
| walking sources | `src/mech3/source_map` | the game test moves to recipes |
| disc reading | `src/mech3/disc_install` (`Disc`) | MW3's install steps become its recipe |
| install search | `src/frontend/sdl/sdl_install` | registry keys become recipe hints |
| pickers | `src/frontend/sdl/system_pickers` | game-free |
| helper programs | `src/frontend/sdl/sdl_child` | game-free |
| the user folder elsewhere | `src/mech3/data_folder` (2026-11-25: `rekit/data_folder.h`) | the game's name and settings files given |
| the program's record | `src/frontend/sdl/sdl_games` `record_self` (`rekit/program_record.h`) | the same file and lines |
| movie import runner | `src/frontend/sdl/movie_import`, `first_run_import` | a first-run step type |
| MW1's finder | `src/frontend/sdl/mw1_files`, mw1's `mw1_start` | becomes MW1's recipes |
| setup screen | the launcher's FIND THE GAME and GAME FILES | redrawn without the engine |

Recipes that stay in their game: MechWarrior 3's (data versions, the 1.2
patch, the disc's file groups, `Found::Game`), Pirate's Moon's, the MW1
remake's (three installs, the first-run conversions, the arctic worlds),
MechWarrior 1's (BTECH.EXE and its revisions).

## Order

1. This design; the repo; CMake target `rekit` (core) and `rekit_sdl`.
2. The game-free leaves, moved with their tests: archives, cue, ZIP,
   InstallShield, safe paths and staging, pickers, helper programs.
   mw3-re uses the kit as a git submodule (`extern/re-setup-kit`, `extern/re-kit` since the 2026-12-18 rename) on a
   branch, merged after its 1.2.2 release; behaviour unchanged, every
   existing setup test passing.
3. The recipe interface; MechWarrior 3's and Pirate's Moon's recipes in
   mech3-re / mech3-pm-re; `source_map` and the search split.
   Done so far: the walk (`rekit/sources.h`: `find_source` over a recipe's
   `Clue`s, each judged into an `Identity`) and the disc reader
   (`rekit/disc.h`); mw3-re's `map_source` is now MechWarrior 3's and Pirate's
   Moon's clues (zbd/reader.zbd, DATA1.HDR) over it; the install search
   (`rekit/search.h`) takes each game's registry keys and folder names as
   `SearchHints`. Step 3 is done.
4. `--status` and `--setup` in mw3 and mw3pm; the launcher switched to them.
5. The setup screen in the kit; each game opens it on its own, with its
   own theme (mech3-re's launcher art and font for MechWarrior 3 and
   Pirate's Moon; MW1's and Inception's their own). The screen's words are
   the kit's with the game's name filled in; nothing game-specific stays in
   the kit.
   Done so far (branch `setup-screen`): `rekit/sdl/setup_screen.h`,
   `run_setup(Game, Theme, SetupOptions)` returning the contract's
   `SetupExit`: FIND THE GAME (the search, then the picker), "Use these game
   files?" (INSTALL, CHANGE FOLDER, BACK, the find's plate to pick others)
   and the working screen (progress, CANCEL), on a worker thread; mouse,
   keys and gamepads. Drawn with SDL's renderer at 854x480, letterboxed; the
   text through stb_truetype at the window's pixels (sharp on HiDPI); a
   theme's PNG art (badge, background, bands, a nine-sliced plate) through
   stb_image; flat plates in the theme's colours without art. The game
   folder and its mark (`rekit/game_folder.h`: `game_folder_in`,
   `claim_game_folder`, `media_dir`) are mw3-re's, with the same files and
   `game=<key>` line. The log keeps mw3-re's lines (`screen <name>: ...`,
   `header <title>`, `work: <TITLE>`, `Nothing was copied: ...`); the
   checks drive it through `REKIT_SETUP_*` (the header lists them) and
   never open a picker or show a window.
   Since 2026-11-27 (step 2a of docs/plan-in-game-menu.md): the first
   start's small window (600x270) and the setup window (960x540,
   resizable, GAME FILES), the launcher's look as the default theme, two
   fonts (bold and body), and `REKIT_SETUP_PREVIEW` for review pictures.
   FIND THE GAME's old way stays behind `REKIT_SETUP_FIND`.
6. MW1 remake's and MechWarrior 1's recipes; then Inception's.

Each step ships with its tests and leaves every game working.
