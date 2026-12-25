# What a launcher's page can read and ask for (plan, BT-184, 2026-12-23, second draft)

The launcher's screens may become web pages: each launcher (BattleTech, retro-re, later others) brings its own HTML,
CSS and JavaScript, on one shared C++ base. This file says what today's launcher shows and does (section 1), and the
one fixed list of data, actions and events a page works with (section 2, "the interface"). How the C++ comes apart to
offer it, the steps and the open questions are in plan-launcher-core.md. An example page is in examples/launcher-page/, a whole
launcher to copy and change in ../starter/.

The interface doesn't depend on Chromium. The screens drawn by RmlUi today, a web page and a terminal command can all
stand on it, so it is worth having whatever is decided about web pages.

Written from the kit's main at 9657aaa, with BT-174 (uninstalls and mending never delete the player's files), BT-175
(UPDATE ALL with a background update, input fixes) and BT-176 (smaller fixes) in it. Code is named by function, because
its lines are moving. The second draft has the owner's decisions and what retro-re needs.

## 1. Today's launcher

One class, `Launcher` in launcher.cpp, holds everything. `layout()` makes the buttons, `model()` the words, `activate()`
does what a button says. Each screen shows one status line; a new message replaces the last.

### 1.1 The main screen (`kMain`, "main")

**Shows**
- The family's title, the status line, the settings gear, the updates button, QUIT, and the launcher's version.
- A banner for the picked game: wide picture, tag (NEW RELEASE for a featured game with an end date, else FEATURED),
  series, name, one-sentence description, one button. The picked game is the cover last pressed, else the catalog's
  featured one, else the first. It isn't remembered between starts.
- Every game's cover: picture, name, series, tag. Featured games first, then the catalog's order.
- While a game's original files download by themselves, the banner's description is "Getting its game files · N%".

**The banner's button**

| Word | When | Does |
|---|---|---|
| PLAY | Ready to play | Starts it, after its notes or the no-music question if there are any |
| RUNNING (dim) | It runs | |
| DOWNLOAD | Not installed, a release is known | Asks for the needed games, then where |
| SET UP | Something is missing; the hover text lists what | Opens the game's page at the first missing row |
| COMING SOON, COMING LATER (dim) | No release yet | |
| CANCEL | Its files are being fetched | Stops that |

Beside it: UPDATE TO x.y.z when there is one, and the gear to the game's page. A double click on a cover presses the
banner's button.

**The updates button:** CHECK FOR UPDATES, CHECKING..., or UPDATE ALL (N), which pulses and opens the box in 1.2.

**What a player can be told here**
- "Checking for updates...", then "Ready to update: ...", "Everything is up to date." or "Couldn't check X. Check your
  connection and try again."
- "X is running." "X closed." "Starting X..." "X updates when it closes." "X is updating in the background." "X is
  updated to V." "Checking X..."
- "X did not start: why." "X stopped at its start: the last line of its log." (its files screen opens) "X <how it
  ended>: see its log." "X has not shown a picture yet: still waiting." "X started itself again: it runs on, but its
  panel can't follow it."
- "X did not answer the launcher." "X was not started: its status could not be read." "This X is older than the
  launcher: update it to set up its game files."
- "X was removed outside the launcher: it is not installed now." "X's copy at P is gone: the other copy here is used
  now."
- "X is installed. Its original game files could not be fetched: why."
- Offline with nothing installed, over the whole screen: "Can't connect to the internet, and no game is installed yet.
  Check your connection or firewall, then press CHECK FOR UPDATES to try again." Offline otherwise: only installed
  games and those coming are listed.

**Hidden games:** one the catalog removed and the player doesn't have; one coming soon whose entry says not to show it.

**The settings panel** (drops from the gear): three switches, each with a line under it and saved at once: update the
launcher automatically, update games automatically, send anonymous usage counts. A click outside, Escape or B closes it.

### 1.2 UPDATE ALL's box (over the main screen)

| State | Shows | Can do |
|---|---|---|
| Asking (`kAskBox`) | A row per update: name, from and to, a tick. A running game can't be ticked ("running: close it to update"). The launcher's row: "last: it restarts" | Tick, UPDATE ALL, CANCEL |
| At work (`kRunBox`) | Each row: waiting, starting, downloading N%, checking and installing, setting up, updating in the background, done, "skipped: why", "failed: why", canceled. One bar | CANCEL: stops the one at work, the rest are canceled |
| Ended (`kEndBox`) | The same rows. If one failed, the launcher waits: "One didn't update, so the launcher waits for you: it restarts." | UPDATE LAUNCHER, CLOSE |

One failure doesn't stop the others. The launcher's own update goes last. A game already updating in the background is
waited for (BT-175): CANCEL then only ends the waiting. If that update is held until its game closes, the row says
"skipped: it updates once it's closed". If it failed, the box does the update itself.

### 1.3 A game's page (`kGamePage`, "game")

**SETTINGS tab**
- The rebuild's row: "Version V, up to date." / "Update V is ready." / "Linked" / "part of this package." / "Not
  installed. Version V is on GitHub." / "Not installed. Checking GitHub for the newest version..." / "Not installed.
  GitHub can't be reached right now." / "Not installed. No download for this computer yet." Its folder is under it.
  When a needed game's files are missing: "Locate X and Y below first."
  - LOCATE: pick a copy already on this computer. A release's own file is installed (asked where first); anything
    else is linked.
  - DOWNLOAD, UNINSTALL (the launcher's own copy), UNLINK (a linked one).
- A row per set of original files, the game's own and each needed game's. "Linked: folder", "Linked: downloaded from
  X", "Missing. Locate your own copy.", "Missing. Not downloaded yet.", "Missing. The download failed: locate your own
  copy.", "Missing. X isn't installed yet.", "Missing. PLAY finds them.", "Missing. Locate your own copy after it
  installs.", "Downloaded with the game.", "Checking its game files...", "Its program did not answer: PLAY asks again",
  "Update it to set up its game files". Buttons LOCATE and DOWNLOAD.
- CONFIGURE (the game's own settings window), CONTROLLERS, BACK. Everything but BACK is dim while the game runs or the
  launcher works.
- After linking: "Linked V: PLAY starts it." "... The launcher's own copy is newer, so PLAY starts that one." "That
  isn't the rebuilt X..." "That is a copy the launcher installed: there is nothing to link." "Unlinked. Nothing was
  deleted."

**WHAT'S NEW tab:** the credit line, then each version's notes. Opens by itself once after an update. "Notes need a
connection." "No release notes yet." "No notes for version X."

**UNINSTALL's question** (in place of the rows): what goes ("Removes folder", "Runs its own uninstaller", "Moves app to
the trash"), what happens to the game files, and "Your pilots, saves, settings and mods stay." UNINSTALL, UNINSTALL AND
REMOVE GAME FILES (only where the launcher copied them itself), KEEP IT. Then "X was uninstalled. Your pilots, saves,
settings and mods are kept." or "Nothing was removed: why." Since BT-174 it first stops that game's background update,
and files not on the copy's own list are put back, or kept in a "kept files" folder. Since BT-175 it refuses while the
game runs, started from the launcher or not.

### 1.4 Finding the player's own copy

**Find screen (`kSetupScreen`, "find"):** what the game needs, in the game's own words, and "In use: ..." when it has
one. DOWNLOAD THE GAME FILES or RETRY THE DOWNLOAD (when the catalog lists a source), FIND THE GAME (looks in the usual
places, then opens the file window), PICK A FILE, PICK A FOLDER, MY DATA FOLDER (MechWarrior 3 and Pirate's Moon only),
ADD FROM MY DISC (when music, movies or sounds are missing), BACK. "Not found on this computer. Pick it: ..." "Pick the
copy to use: ..." or why the pick was refused, in the game's words. A file dropped on the window counts as a pick.

**Copies screen (`kCopies`, "copies"):** up to four copies found: folder, "IN USE", version, "nothing missing" or
"missing: music, movies". Pick one, PICK A FILE, PICK A FOLDER, BACK.

**USE THESE GAME FILES? (`use_files`, "found"):** what was found, "Your own files are only read, and may be deleted
afterwards.", the folder they go into. CHANGE FOLDER, INSTALL, BACK, or a click on the find to pick others. "Nothing was
copied: why."

### 1.5 The other questions (`kConfirm`; core/questions.h)

| Name | Question | Answers |
|---|---|---|
| `move_data` | Move your data to X? N files, S GB, F GB free there. The old copy stays until you choose. | MOVE, BACK |
| `remove_old_data` | Your data is now in X. The old copy is still in Y. Remove it? | REMOVE THE OLD COPY, KEEP IT (Escape too) |
| `graphics` | Vulkan is missing (Linux): which packages to install | TRY AGAIN, BACK |
| `unchecked_file` | This file has nothing to check it against. Install it anyway? Only install a file from someone you trust. | ADD ANYWAY, BACK |
| `where` | DOWNLOAD X V? / INSTALL X FROM FILE? / DOWNLOAD its files? Into this folder. | CHANGE FOLDER, DOWNLOAD or INSTALL, BACK |
| `no_music` | No music: play without it, or add it from the disc | PLAY WITHOUT MUSIC, PICK A FILE, PICK A FOLDER, BACK |
| `needs` | X needs A and B. Install all three? Up to 1.4 GB. Also when one of them can't be downloaded now | INSTALL ALL, INSTALL, INSTALL ANYWAY, CANCEL |

BT-196 adds one to today's launcher, `quit`: closing it while an install or update the player started is
running. KEEP GOING (picked first) or QUIT AND STOP. The work goes on behind it, and shutting down isn't held up.

### 1.6 Work, data, notes, update, controllers

- **Work (`kWorking`, "work"):** what is being done, one bar for the whole press, "MechWarrior 3: 287 of 668 MB · 4.1
  MB/s · about 2 min left", the part under way, CANCEL. It covers everything else until it ends. Installing, updating,
  uninstalling, checking a file, getting original files, looking at a pick, copying it in, adding from a disc,
  converting movies, moving data, removing the old copy, the launcher's own download.
- **What can go wrong in work,** always one sentence: no connection, the server didn't answer in time, the file arrived
  damaged, the release can't be checked, no room on the disk, the folder can't be written, an administrator is needed,
  the game is running, the game's program did not answer, macOS made a read-only copy of the app, "The update did not
  finish."
- **Data (`kDataScreen`, "data"):** where settings, pilots, saves and movies are. MOVE IT TO ANOTHER FOLDER, MOVE IT
  BACK TO THE USUAL FOLDER, BACK. "Stopped. Nothing was changed." "The old copy stays in X." "N files of the old copy
  could not be removed, in X."
- **BEFORE YOU PLAY (`kNotes`, "notes"):** a game's notes, shown again only when they change. ADD FROM MY DISC, OK.
- **Launcher update (`kUpdateScreen`, "update"):** notes, UPDATE, BACK. Only tests open it now; UPDATE ALL replaced it.
- **Controllers (`kControls`, "controls"):** a row for the keyboard and each controller: set up, ready with the game's
  own buttons, not set up (unknown controller), or "Close the game first". While one is set up: "PRESS FIRE", step 3 of
  12, hold to skip, CANCEL. "X is set up." "This controller could not be set up." "Could not save F." "No controller is
  connected." "This game's controller setup could not be read."
- **System windows:** the file and folder windows; a box when a game crashed that runs from the launcher's own Linux
  package; the launcher's own crash box; a box at the start when the data folder's drive isn't connected.

### 1.7 What happens without a press

The catalog is fetched at the start, every four hours and after an install. Newest versions are checked. Games and the
launcher update in the background when their switches are on, one game at a time and only while it is closed. Missing
original files are fetched. Copies installed elsewhere are linked. A stopped install is mended. Counts are sent.

### 1.8 Keys and controller

Arrows, the d-pad and the left stick move to the nearest button and repeat when held. Tab goes in order. Enter, Space, A
and Start press. Escape, B and Back go back; on the main screen they quit. LB and RB change tabs. The controller is
ignored while the window isn't in front, and everything is ignored while a game starts or a file window is open. Since
BT-175 a press counts only when it goes down and up on the same button, and Escape or B cancels work.

### 1.9 The check list: every button and screen, and where it went

Every value of `enum Id` in launcher.cpp. The right column is section 2's action, or why it has none.

| Button id | In the interface |
|---|---|
| `kMw3`, `kPm`, `kMw1`, `kKitPlay` | `play` |
| `kQuit` | `quit` |
| `kGameInstall` | `install` |
| `kGameUpdate` | `update` |
| `kInstallFile` | `install_file` (no button today; LOCATE does it) |
| `kInstallFileGo` | question `unchecked_file` |
| `kPlaceGo`, `kInstallTo` | question `where` and its CHANGE FOLDER |
| `kNeedsGo` | question `needs` |
| `kFixGet`, `kFixSetUp` | `install` or `files_open` (the banner's SET UP; `next` says which) |
| `kFixFiles`, `kGetOriginal` | `files_download` |
| `kPageFiles` | `files_open` |
| `kPageOpen`, `kGear`, `kCover`, `kPageTabGame`, `kPageTabNotes` | the page's own (which screen is open is not the C++'s business) |
| `kFind` | `files_search` |
| `kPoint`, `kPickFile`, `kPickFolder`, `kCopyPick`, `kPickOther` | `files_pick` |
| `kCopy` | `files_use` |
| `kGo` | question `use_files` |
| `kAddDisc` | `files_add` |
| `kPlayNoMusic` | question `no_music` |
| `kNotesOk` | question `before_play` |
| `kGameLocate`, `kGameLink` | `locate` (`kGameLink` has no button; since BT-176 a dropped file goes the way of LOCATE while that is offered) |
| `kGameUnlink` | `unlink` |
| `kGameUninstall`, `kUninstallGo`, `kUninstallAll`, `kUninstallBack` | `uninstall`, question `uninstall` |
| `kGameRemove` | dropped: uninstalling a linked copy; its code is there, no button since GAME FILES' new rows |
| `kGameConfigure` | `configure` |
| `kGameControls`, `kCtlSetUp`, `kCtlCancel` | `controls_open`, `controls_start`, `controls_cancel` |
| `kData` | the page's own |
| `kDataPick`, `kDataUsual` | `data_move` |
| `kMoveGo`, `kRemoveOld`, `kKeepOld` | questions `move_data`, `remove_old_data` |
| `kUpdates` | `check_updates`, or the page's own box, then `update_all` |
| `kUpdateTick`, `kUpdateClose` | the page's own |
| `kUpdateAll`, `kUpdateLauncher`, `kUpdateCancel` | `update_all`, `update_launcher`, `cancel` |
| `kSelfUpdate`, `kUpdateGo`, `kUpdateNotNow` | gone with the update screen (BT-214); `update_launcher` |
| `kSettings` | the page's own |
| `kSettingsRow` | `setting_set` |
| `kVulkanAgain` | `play` again (error `graphics`) |
| `kCancel` | `cancel` |
| `kBack` | the event `back`; the page decides |
| `kGameBack`, `kPatch` | dropped: nothing uses them |

| Screen (log name) | In the interface |
|---|---|
| main | `games`, `launcher`, `banner`, `messages` |
| UPDATE ALL's box | `games[].update`, `launcher.update`, then the jobs of one group |
| settings panel | `settings` |
| game, both tabs | `games[]`, `notes_get` |
| find, copies | `finder` |
| the confirm screen's, notes | a question the base draws (2.4) |
| work | `jobs[]` |
| data | `launcher.data_folders`, `data_move` |
| update | dropped |
| controls | `controls` |
| the file window | `picking` is true meanwhile |
| the crash and drive boxes | stay the C++'s own system boxes: they show when there may be no page |

### 1.10 Odd things, and whether to keep them

| Today | Keep? |
|---|---|
| The launcher as a game's own setup (`setup_only`, `pm`, `choose_again`): about 20 places in launcher.cpp, and nothing sets them any more | No. Delete it in the first step |
| Update screen, `kPatch`, `kGameBack`, `kGameRemove`, question 5, `movies_to_convert` (always 0), the disc drives' look (always empty) | No |
| Work covers the whole launcher: nothing else can be looked at during a 600 MB download | No. The page shows jobs where it likes |
| One status line, so a second message hides the first | No. The last five are kept, and a game's failure stays with the game |
| A failed search opens the file window by itself | No on a page: it says "Not found on this computer" beside the pick buttons. It surprises on a controller |
| Four copies listed at most | No limit |
| The picked game forgotten at the next start | No. The page stores it (2.8) |
| Some asks stop the picture for up to 60 s (a game's `--describe`, `--copies`, `--search`; `--controls`) | No. They become jobs |
| Escape or B on the main screen quits | The page's choice; the event is only `back` |
| "MechWarrior 3 isn't installed yet: press INSTALL on its card." There is no INSTALL and no card | No. Use the error's `next` |
| The launcher's update waits for a press when a game's update failed | Yes |
| A picked release file is installed, anything else is linked | Yes, it saves a question; the page must say so by the button |
| Quitting stops the work and undoes it | Yes, after the question `quit` (BT-196) |
| A and B go by their place on the controller, so a Nintendo one presses with B | No. By the printed letter (2.7) |

## 2. The interface, version 1

### 2.1 How a page talks to the launcher

The base puts one object in the page before its scripts run:

```js
launcher.interface            // 1
launcher.state                // everything there is to read (2.2), always whole
launcher.on("change", fn)     // fn(names): launcher.state is new; names of the parts that changed
launcher.on("back", fn)       // and the other events (2.5)
launcher.ask("install", {game: "mw3"})   // a promise of the answer (2.3)
```

- **State, not a stream of changes.** The page draws `launcher.state`. It never adds up events, so it can't get out of
  step. Under it, the C++ sends whole parts ("the game mw3", "the jobs") with a rising number. The base's script puts
  them in place, and asks for everything again if a number is missing.
- **A page opened late, reloaded or crashed loses nothing:** all work lives in the C++. A new page reads the state and
  finds the download at 43%. A question open at that moment stays open too.
- **Order:** the state an action changed always arrives before the action's answer.
- **How often:** progress at most ten times a second, everything else at once.
- **Names a page doesn't know are ignored.** So are values: an unknown `status` is shown as "not available now".

### 2.2 What a page reads

A `?` after a name means it can be null. All words are finished sentences or names in plain text, never HTML.

The launcher already fills this for its checks (BT-195, `launcher_state.h`), and a test draws each of today's screens
again from it alone. That showed what was missing here; the changes are listed at the end of this section.

```js
launcher.state = {
  launcher: {
    name: "BattleTech launcher", title: "BATTLETECH", version: "2.7.0",
    platform: "windows",            // windows | mac | linux: the computer it runs on
    online: true,                   // null: not known yet
    checking: false,                // newest versions being asked for
    update?: {version: "2.7.1", status: "available"},  // available | downloading | restart (in place at the next start)
    pages: {number: 13, waiting: null, offered: null, coming: false, passed: []},   // these pages (3.4); null in a launcher without them
    data_folders: [{game: null, folder: "C:/Users/...", movable: true, elsewhere: false}],   // for showing only
                                    // game: null is the launcher's own; elsewhere: not in its usual place
    front: true,                    // the window is in front
    quiet: false                    // true: stop moving pictures (a game runs or starts, or the window is hidden)
  },
  input: {using: "pad",             // mouse | keys | pad
    hints: {press: "A", back: "B", more: "X", extra: "Y", tab_left: "LB", tab_right: "RB"}},   // 2.7
  picking: false,                   // the system's file window is open: the page waits
  picking_what?: "file",            // file | folder
  asking: false,                    // the base is showing a question over the page (2.4)
  games: [Game], jobs: [Job], groups: [Group], finder?: Finder, controls?: Controls,
  settings: [Setting], banner: {hidden: false, items: [BannerItem]},
  messages: [Message], store: {}    // store: 2.8
}
```

**Game.** In the order to show them. A page's list shows those with `listed: true`. The others come after them, and are
there only because a listed game needs one, or its page is open.

```js
{
  key: "mw3", name: "MechWarrior 3", description: "Lead a lance of BattleMechs ...",
  title: "MECHWARRIOR 3", heading: "MECHWARRIOR 3",   // on a cover or banner; at the top of the game's own screens
  listed: true,
  system?: {key: "windows", name: "Windows"}, year?: 1999, series: "MECHWARRIOR",   // what it was made for, and when
  featured?: "new",                 // new | featured
  art: {cover: "launcher://art/mw3/cover", scene: "launcher://art/mw3/scene"},   // small, large; either may be null
  look: {},                         // the family's own data for its pages, from the games list, unread by the C++
  status: "ready",                  // one of the seven below
  running: "",                      // "" | "starting" | "running"
  installed?: {version: "1.13.0", from: "launcher", folder: "..."},
                                    // from: launcher | linked | package (came with the launcher)
  delisted: false,                  // no longer in the games list: it plays, and nothing newer comes
  linked_too: false,                // another copy is linked beside the launcher's own
  newest?: {version: "1.13.0", download_bytes: 43000000},
  update?: {version: "1.13.0", held: false,    // held: downloaded, waits for the game to close
            alone: false,                      // true: for all users, so UPDATE ALL can't have it: its own UPDATE asks Windows
            download_bytes: 43000000},         // the launcher's own: its small package's when this copy takes that
  last_played?: "2026-12-23",       // a date, kept on this computer only and never sent
  next: {action: "play", input: {}, can: true, missing: []},   // the one thing to offer first; can: as below
  can: {play: true, update: false, uninstall: "Close the game first."},
  files: [FileSet], problem?: Error,
  unseen_notes: false               // updated since the player last read WHAT'S NEW
}
```

| `status` | Means | The list in the story |
|---|---|---|
| `coming` | The list marks it as coming and no release of it was found; the same with no connection | Coming later |
| `available` | Not installed, can be | Can be installed |
| `unavailable` | Not installed and can't be now; `problem.code` says why: `offline`, `no_release` (none is out yet), `no_build` (there is one, for other systems only), `not_listed` (no longer in the games list) | |
| `checking` | Its own program is being asked, or where it is published | |
| `needs_files` | Installed, the original files are missing | Needs the player's own copy |
| `needs_games` | Installed, another game or its files are missing | |
| `ready` | PLAY starts it. With the problem `no_answer` or `too_old`, its program said nothing of its files, and PLAY asks it again | Installed, ready |

*Update available*, *running* and *failed* are `update`, `running` and `problem`, beside the status: a game can be ready,
running and have an update at once.

- **`next`** is today's banner button, worked out in the C++ so that every launcher agrees: `play`, `install`,
  `files_open`, `files_download`, `cancel` or `none`, `input` for what to pass (another game, when that one comes first).
  `next.can` says whether to dim it, as in `can`: the action may be another game's, so this game's `can` doesn't tell.
  `missing` is the hover text's list.
- **`can`** has a value for each of a game's actions: `true`, `false` (doesn't apply; hide it) or a sentence (show it
  dim, with this as the reason).
- **`system.key`** is what a page branches on, `system.name` what it shows. **`series`** is words to show or sort by (a
  cover's line).
- **`system`, `year` and `look`** are optional fields of a game in the family's games list, by the same names (BT-277). A list
  without them leaves them null, null and `{}`. `system` needs its `key` and its `name`, `year` is four digits. A wrong one is
  left out alone, and the log says why.
- **`look`** is passed on unread: at most 4 KB for a game, else it is left out and the log says so. Only a
  page of the same family knows what is in it. It is data: a page never puts it in as HTML or code.
- **Pictures** arrive exactly as the catalog has them. Scaling is the page's: whole steps for pixel art, say. A page may
  draw on a canvas. WebGL is allowed, but the page must work without it, as there may be no graphics card.

```js
FileSet = {game: "mw3", name: "MECHWARRIOR 3", own: true,   // own: this game's; else a needed game's
  status: "missing",                // linked | missing | downloaded | unknown | with_game (comes with the install)
  words: "Missing. Locate your own copy.", folder?: "...", from?: "the Internet Archive",
  version: "1.2", lacks: ["music"], // plays without these
  download?: {bytes: 625000000, from: "the Internet Archive"}}

Job = {id: "j7", kind: "install", game?: "mw3", group?: "g2",
  status: "working",                // waiting | working | done | skipped | failed | canceled
  from?: "1.12.0", to?: "1.13.0",   // the versions of an install or an update
  title: "Installing MechWarrior 3", words: "287 of 668 MB · 4.1 MB/s · about 2 min left",
  part: "the original game files", fraction?: 0.43,   // null: not known
  code: "background",               // for a page's own words (2.9); often ""
  background: false, can_cancel: true, error?: Error}
// kind: install update uninstall files_download files_look files_install files_add file_check
//       movies_convert data_move data_remove_old launcher_update

Group = {id: "g2", words: "MechWarrior 3: 287 of 668 MB · 4.1 MB/s · about 2 min left",
  part: "the original game files from the Internet Archive (625 MB)", fraction?: 0.36,
  bytes_done?: 287000000, bytes_all?: 668000000, bytes_a_second?: 4100000, seconds_left?: 93, can_cancel: true}
// all that one press started: its jobs name it, and it has the one line and the one bar. The numbers are that line's:
// bytes_* null while a size isn't known; bytes_all can change on the way (files the player has already, or a small update
// that turns out to need the whole package); bytes_a_second and seconds_left null too before the speed is known, while the
// server says nothing, and past the download

Finder = {game: "mw3", words: "MechWarrior 3 needs your own copy of the game. Show us your disc, ...",
  pick_words: "a disc image, a download, or Mech3.exe",
  copies_words: "Pick the copy to use: ...", file_words: "An image, a .zip, or Mech3.exe",   // over the copies found,
  folder_words: "An installed copy's, or the disc's",                                       // and under its two buttons (these three are empty
                                    // for a game that finds its own copy: its words are in pick_words)
  in_use?: "Using MechWarrior 3 1.2 at C:/MW3. No music.",
  keeps_data: true,                 // its saves are in a data folder of the launcher's (data_folders)
  searching: false, searched: true,
  found: [{id: "c1", name: "Mech3", words: "MechWarrior 3 1.2", version: "1.2", folder: "D:/", in_use: true,
           lacks: ["music"]}],      // name: the file's or folder's own
  refused?: Error,                  // why the last pick was no good
  can_add: ["music"], can_download: true, takes_folder: true,  // takes_folder false: PICK A FILE alone
  can_search: true}                 // false: one is under way, or other work is

Controls = {game: "chr", devices: [{id: "d0", name: "Keyboard", status: "usual", words: "The game's keys"}],  // set_up | usual | unknown
  setting_up?: {device: "d1", words: "PRESS FIRE", step: 3, steps: 12, can_skip: true,
    hold?: 0.4,                     // how far a held button is to skipping this one; null: none held
    layout: false,                  // true: an unknown controller's own buttons are asked first
    stop: "Esc on the keyboard stops it."}}   // or the button that does, as printed on the controller

Setting = {key: "update_games", name: "Update games automatically", words: "Downloaded in the background, ...",
  brief: "...",                     // the same in a few words, for a narrow row
  kind: "switch", value: true, default: true}   // switch is the only one yet; a page leaves out a kind it doesn't know

BannerItem = {id: "mcg-out", title: "MechCommander Gold is out", words: "One line.",
  art: {wide: "launcher://art/banner/..."},                  // by the list's own names for them; one that isn't here, or isn't the list's, is left out
  link?: "web", hidden: false}                               // link: for open_link; null: it has none. One past its last day isn't here

Message = {id: 41, kind: "good", code: "", words: "MechWarrior 3 closed."}   // good | info | bad; the last five

Error = {code: "damaged", values: {}, words: "The download arrived damaged, so nothing was installed. Try again.",
  next: ["install"]}                // actions worth offering, may be empty
```

A job leaves the list when it ends, and a message says how it went. Only the rows of UPDATE ALL stay, until its box is
closed, and an update that came by itself (below).

**Updates by themselves** (BT-266). With the two switches on there is no UPDATE button, unless the player is needed. Then
`jobs` has at most one job with `background: true` for each game (`b.mw3`) and one for the launcher (`b.launcher`, no
`game`), with `from` and `to`:

| `status` | `code` | Means |
|---|---|---|
| none, but `update` is there | | known, its turn comes |
| `working` | `background` | it downloads or goes in; `fraction` for a game's download |
| `waiting` | `held` | it goes in when the game closes |
| `waiting` | `busy_elsewhere` | another launcher is at this game |
| `waiting` | `needs_permission` | installed for all users: Windows asks, so only the player's UPDATE does it |
| `waiting` | `needs_player` | the player's UPDATE does it: the game's own Setup has to run, its files must move first, a linked copy, a launcher that can't replace itself where it is. When macOS forbids it (App Management), the words say so in one line, and `update_launcher` answers `not_allowed` with what to do, before any download |
| `waiting` | `kept_version` | the player put an older version in from a file, so it is left there (below); not a warning |
| `failed` | | `error.words` says why, and `error.next` what to press. It isn't tried again by itself until the next start |
| `done` | | it came in since the player last looked |

- While the player's own update of that game runs, only that one is there. A failed one comes back when it fails too.
- A page may still send `update` at any time. While one is under way by itself, the answer names that job, and no second one
  starts. While it waits for the game to close, the answer is `held`.
- `done` is kept over a restart, in `updated.txt` in the data folder, until a window in front has shown it; then until that
  launcher closes. Two in a row are said as one, from the first version to the last. The launcher's own is there from the
  start that runs the new version. No message says it a second time.
- `job_close` takes a `failed` or `done` one away.

**A version the player went back to** (BT-261). An older version of a game installed from a file stays: it isn't updated by
itself until the player presses UPDATE, or a version after the newest one known then comes out. It is the same for a first
install from an older file. The way back is `update` for that game, or `update_all`, both offered as for any other.

- `words` say it: "It stays at this version until you press UPDATE or a version after 2.0.0 comes out." With updates by
  themselves on, the install's own message ends with the same sentence. With them off there is no such job.
- It is kept in the settings file as `kept_<key>=<its version> <that newest one>`, so it outlives a restart and goes along
  when the data folder moves. It goes with an uninstall, an update, and the newest version put in again. An update that was
  canceled or failed leaves it.
- `<its version>` is `unknown` for a game whose program's file holds no version. It is held back the same way.
- A line that makes no sense, or is about another version than the one installed, counts as none.
- With no newer version known when it is installed (offline), nothing is held back.

**No room on the disk** (BT-260). Before an install or an update asks for a byte, the launcher adds up what it needs: the
download, and the new copy, unpacked beside the old one until the end. With too little free, nothing is downloaded. The code
is `disk_full`, and the words give what is needed and what is there: "There isn't enough free space for Kite 2.0.0. It needs
230 MB on your disk, which has 120 MB free." It is on the message, on the job in UPDATE ALL's list (`error`), and on a
background update that `failed`.

- What another download has yet to write (the background's beside the player's) counts as taken, and the words say so.
- The catalog says how big a game is unpacked (`unpacked`). Without it the least it can be is used: the download's own size.
  Without a size, or when the disk doesn't say what is free, nothing is kept out.
- A disk that fills up all the same, in the download or while it is unpacked, gives the same code: "There is no room for it on
  the disk. Nothing was installed."
- A game's original files are looked at the same way, with the smallest source. The game is installed by then, so the message
  says that first.

**The banner's items** (BT-247) come from the signed list's `launcher.banner`, beside `latest` and `pages`: `key`, `title`,
and if wanted `words`, `link` (https), `until` (the last day, YYYY-MM-DD) and `pictures` (each `name`, `file` and `sha256`; a PNG
in `art/` beside the list, as the games' art). At most eight, in the list's order. A bad item is left out alone and the log
says why. The list built into a launcher has none, as nothing has signed it. The state never has the link's address.
What the player put away with `banner_hide` stays in the state with `hidden: true`, kept in `banner-hidden.txt` in the data
folder by the item's `key`: an item that should be seen again gets another key.

**What writing it out changed (BT-195).** `groups` is new: one press can start several jobs, with one line and one bar for
all. `data_folders` replaces `data_folder` and `data_movable`: Pirate's Moon has its own. New on a game are `title`,
`heading`, `listed`, `linked_too` and `next.can` (for `next.words`, which nothing needed). New elsewhere are a job's
`from`, `to`, `skipped` and `movies_convert`, a setting's `brief`, a controller's three statuses, `setting_up`'s
`layout` and `stop`, and a line under a question's choice (`more`, 2.4).

**What a page may rely on** (BT-277). Everything above is filled, or null when the launcher doesn't know it. A field that
was never filled is not promised: it comes when something real is there, and a page that asks for one must cope without it.
So these were taken out before 3.0.0: a game's `tags`, `links` and `settings` and its size on the disk; `in_place`; a job's
`values`, `warnings` and byte numbers (the last are the group's now); a message's `values` and `game`; a setting's `choices`;
`repair`; the events `game_started`, `game_ended`, `job_ended` and `front`, all of which the state says.

- **An id means nothing.** A job's, a group's, a found copy's, a controller's or a message's is only for naming it in an
  action while it is there. A page reads nothing out of one and doesn't keep it.
- **`code` may be empty,** or one the page doesn't know. It then shows `words`, which are always there where the player needs
  to be told something.
- **A `kind` or `status` the page doesn't know** is left out or shown with its `words`. New ones will come.

### 2.3 What a page can ask for

Every action answers soon, with `{ok: true}`, `{ok: true, job: "j7"}` or `{ok: false, error: Error}`. The answer means
"started", not "finished": how it goes is in `jobs`. "Asks" is the question the C++ puts first. If the player says no,
the answer is the error `declined`, with no words, and nothing has happened. Any other error is also put in `messages`,
so a page that only draws the state still shows it.

| Action | Input | Asks | Fails with |
|---|---|---|---|
| `play` | game | `before_play`, `no_music` when they apply | `running`, `needs_files`, `needs_games`, `graphics`, `no_answer`, `busy` |
| `install` | game, change_folder? | `needs` when others are missing, then `where` (below) | `offline`, `no_release`, `no_build`, `not_listed` |
| `update` | game | | `no_release`. The game runs: no error, done once it closes, `{ok: true, held: true}` |
| `update_all` | games (keys), launcher (yes or no) | | |
| `uninstall` | game | `uninstall`, always | `running`, `no_uninstaller` |
| `cancel` | job, or group | | `too_late` |
| `job_close` | job | | |
| `install_file` | game | the file window, `unchecked_file`, `where` | `not_this_game`, `damaged`, `busy` |
| `locate` | game | the file window; `where` for a release's file | `not_this_game`, `launchers_own` (the pick is the copy the launcher installed: nothing to link), `busy` |
| `unlink` | game | | `busy` |
| `open_folder` | game, or "data" | | `not_installed` |
| `configure` | game | | `running` |
| `files_open`, `files_close` | game | | `too_old`, `no_answer` |
| `files_search` | | | |
| `files_pick` | kind (file or folder) | the file window, then `use_files`, unless the game uses the pick where it is | in `finder.refused` |
| `files_use` | found (its id) | `use_files` | |
| `files_add` | kind | the file window | |
| `files_download` | game | `where` | `offline` |
| `notes_get` | game | | `offline`. Answers `{notes: [{version, installed, lines: [{kind, text}]}], credit, words}` and marks them read. `words`: said when there are none |
| `setting_set`, `setting_reset` | key, value | | `bad_input` |
| `controls_open`, `controls_start`, `controls_cancel`, `controls_close` | game; device | | `controls_open` (also while the game runs, so its controllers can be looked at): `too_old` (its program has no setup to give), `busy` (its update is being put in place), `no_answer`, `failed`. `controls_start`: `running` (the game reads the file as it starts), `busy` (one is being set up), `bad_input` (no such device) |
| `data_move` | to ("pick" or "usual"), game? (Pirate's Moon, which has a data folder of its own; left out: the launcher's, with MechWarrior 3's) | the file window, `move_data`, then `remove_old_data` | `running` (a game that writes there), `disk_full`, `busy`, `busy_elsewhere` (another launcher is open), `bad_input` (the folder can't be used: the words say why) |
| `check_updates` | | | `offline` |
| `update_launcher` | | | `no_release` (nothing newer known, nor newer pages to ask for), `busy` |
| `open_link` | item (a game, a banner item or "launcher"), link (its name: a game's `credit`, a banner item's `web`) | | `no_link`, `no_press` (below) |
| `banner_hide` | hidden, item? (left out: all of it) | | `busy_elsewhere` (as `store_set`), `bad_input` (no such item) |
| `message_close` | id | | |
| `store_set` | key, value | | `store_full`, `busy_elsewhere` (another launcher is saving: ask again) |
| `quit` | | `quit` while a job of the player's runs, as when the window is closed | |

The other error codes: `failed` (anything else), `server`, `damaged`, `unsigned`, `disk_full`, `no_write`, `needs_admin`,
`did_not_start`, `stopped` (a game ended at its start), `crashed`, `not_finished` (an update handed to a helper),
`declined`, `canceled`, `busy` (this game is being changed, in the background too), `busy_elsewhere` (by another launcher or a command),
`bad_input`, `unknown_action`. `locate` and `unlink` have no job of their own, but are refused as `busy` while one
changes that game: looking for its copies then would read a half made one. A background update changes its game from the
moment it is given the game, just before its files go in, until it has ended. While it only downloads, or waits for the
game to close, both work. `no_release`: nothing newer than the copy here, or no release at all.

**A page always gets an answer** (BT-214), so it never has to stop waiting by itself. An action this launcher doesn't have,
though a newer one has it, gives `unknown_action`; one that was started and forgotten gives `failed`.

**A link needs a press** (BT-247). `open_link` works for five seconds after a click, a key or a button of the controller, once
for each. The page's own `click()` is none. It is refused as `no_press` else, and the browser isn't opened. The base's
script counts the presses, so this keeps a page from opening one by mistake; what may be opened at all is the C++'s: https,
and in the signed list under that name.

A page asks twice for the same thing? It gets the job already there. While its question is open, both get that one's answer.

**One thing is asked at a time** (BT-215). While a question or the file window is open, an action that could ask something
itself, or would change what is on the screen, is refused as `busy`. The others are answered as ever: `cancel`,
`job_close`, `notes_get`, the settings, `check_updates`, links, folders, messages, the store and `quit`.
One that only waits for a program to say something gives way to the next, and is answered `canceled`.

- `files_search` that finds nothing says so and sets `finder.searched`. It never opens the file window by itself.
- `cancel` with one job of a press stops all of that press's, as CANCEL does today.
- `files_open` doesn't start a search. Pirate's Moon's own data folder moves by `data_move` with
  its name: its files screen has that today, so the pages need it too.
- `update` and `uninstall` of a game that was just put in or linked wait for its program's first answer, and are answered
  then. Nothing asked for by name waits for a program on the launcher's thread.
- `play` of a game without its files is refused as `needs_files`; the page opens them with `files_open`.

**`where` is asked once.** A family's settings file says `ask_where`: `first` or `always`. With `first`, the first install
asks, the answer is kept as the launcher's setting `games_folder`, and later games go beside it without a question.
`change_folder: true` asks again, for a page's CHANGE FOLDER. With `always`, every install asks, as BattleTech's does
today and goes on doing. A game's files that are downloaded go by the same rule.

### 2.4 Questions a page can't skip

**Every question is asked and drawn by the base, over the page. The page can't see it, answer it or cover it.** It only
sees `asking: true`. In the C++ a question is plain data:

```js
{id: "uninstall", title: "UNINSTALL MECHWARRIOR 3?",
 lines: ["Removes C:/Games/BattleTech/MechWarrior 3", "Your pilots, saves, settings and mods stay."],
 folder?: "...",                    // with CHANGE FOLDER beside it
 choices: [{id: "yes", words: "UNINSTALL", more: "Your game files stay", danger: true},   // more: a line under it
           {id: "all", words: "UNINSTALL AND REMOVE GAME FILES", more: "Your pilots, ... still stay", danger: true},
           {id: "no", words: "KEEP IT"}],
 start_on: "no", back: "no"}
```

**They are dialog boxes in the base's default style, and each launcher can restyle them** with a stylesheet of its own
(the owner's decision). A web launcher shows them in a second view over the page. Today's RmlUi confirm screens draw the
same data, and a terminal prints it. `page.json` names the stylesheet: `"questions": "questions.css"`.

*What the base guarantees, whatever the style:*
- The words, the buttons, their order for keys and controller, and what each does. They are the base's own HTML.
- On a question with something to lose, the safe answer is picked first, Escape and B give it, and a press that began
  before the question opened doesn't count.
- Text and spacing grow with the window. Afterwards the focus is back on the button it came from.
- Every word and button can be seen. Once drawn, and again when the window changes size, the base measures them: each
  has a size, lies inside the box and the window (a long text scrolls), and isn't covered.
- **If the stylesheet is missing, doesn't read, takes over a second or fails that check, the default style is used**
  and the log says why. If the box can't be drawn at all, the answer is no.
- A question that no longer applies closes and nothing is done: the install finished while `quit` was open, say. The
  launcher then stays open.

*What a style can do:* fonts, sizes, colors, borders and corners, pictures as backgrounds, where the box and its buttons
sit, how it opens. The quick way is the default style's variables (`--ask-font`, `--ask-back`, `--ask-text`,
`--ask-accent`, `--ask-danger`, `--ask-border`, `--ask-corner`). The full way is rules of its own, for these names,
which are part of the interface:

```html
<div class="ask" data-question="uninstall">
  <h1 class="ask-title"></h1>  <p class="ask-line"></p>  <p class="ask-folder"></p>  <!-- a button.ask-change in it -->
  <div class="ask-choices"> <button class="ask-choice" data-choice="no"></button>   <!-- more: a span.ask-more in it -->
                            <button class="ask-choice" data-choice="all" data-danger></button> </div>
</div>
```

*What a style can't do:* change, add or hide words; hide, disable or cover a button; run a script; load anything but its
launcher's own fonts and pictures. The base's own rules for these come in a cascade layer that a later stylesheet can't
override. Not caught: a style that is only ugly or has too little contrast. The starter template (BT-188) should show
every question once, to look at.

Not the system's message box: a controller can't work it, and it looks foreign in full screen. Not the page: one bug
there, or catalog text let in as HTML, would be enough to delete a game. Harmless questions go this way too, so there is
one way to ask, and every launcher has them all from the start.

The questions: `needs`, `where`, `unchecked_file`, `use_files`, `no_music`, `before_play`, `uninstall`,
`move_data`, `remove_old_data`, `quit`. Vulkan's help (question 4) becomes the error `graphics`: its words name the
packages, and pressing PLAY again is the TRY AGAIN.

### 2.5 What a page is told

`change` is the only one a page must have. The others are moments, which state can't show:

| Event | Carries |
|---|---|
| `change` | The names of the parts that changed |
| `back` | Escape, B or Back. The page closes what is open, or asks to `quit` |
| `tab` | -1 or 1: LB, RB, Ctrl+Page Up, Ctrl+Page Down |
| `more`, `extra` | X or Y on the controller, F1 or F2 on the keys. For a page's own use: a game's details, a filter |
| `move`, `press` | Before the base moves the focus (`up`, `down`, `left`, `right`) or presses. A handler that returns true has done it itself, and the base leaves it (2.7) |

### 2.6 Several things at once

- **One line of jobs for the player, one behind it for the background.** In each, one job runs and the rest wait in
  order. A player's press never waits for a background download, as today.
- **Never two jobs on one game.** A press on a game the background is updating takes that job over: it moves into the
  player's line. Canceling it then puts it back in the background rather than stopping it (BT-175's rule). *Not there
  yet:* today such an UPDATE is refused as `busy`, "<Game> is updating in the background." The takeover comes with the
  pages, as a story of its own. An uninstall or a picked file does stop the background's job, and begins once that has
  ended: a job that is putting its files in finishes first, also when the player cancels or quits meanwhile.
- **UPDATE ALL and an install with needed games** are several jobs with one `group`. A failure doesn't stop the rest of
  an UPDATE ALL; it does stop the games that needed the failed one. The launcher's own job comes last, and only starts
  by itself if nothing in the group failed.
- **How each job of a group stands** is its `status`. Pages rely on these names, so they stay:

  | `status` | Means | Its words |
  |---|---|---|
  | `waiting` | its turn hasn't come; after a failure, the launcher's own update, which waits for a press | |
  | `working` | at work, or the background is at it and the group waits for that | the step |
  | `done` | in place, and it stays whatever comes after | |
  | `failed` | it changed nothing | `error.words`, why |
  | `canceled` | by the player: the one at work undone, or one that had not begun | |
  | `skipped` | left out: "it's running", "it's up to date already", "it updates once it's closed", or a game it needs could not be installed | why |

  A game the player unticked in UPDATE ALL is no job of the group.
- **Games running** are not jobs. A game that runs can't be changed. Its update waits (`held`).
- **Cancel** works until the new files are being put in place, while a game is unpacked too (BT-255). Then `can_cancel` is
  false for that second or two on the job and its press, and `cancel` answers `too_late`. With other jobs of the press still
  waiting it stays true: canceling a group stops the job at work, or lets it finish when it is too late for it, and cancels
  those that wait. What is done stays. A canceled job is no error: its message is `good`,
  "Canceled. Nothing was installed.", and the copy that was there is as it was.
- **Quitting** stops jobs and undoes what was half done; games go on.

### 2.7 Mouse, keys and controller

The base's script gives a page all three, so a page only needs ordinary `<button>`s:

- Arrows, the d-pad and the left stick move the focus to the nearest thing that can have it (today's rule and repeat).
  Enter, Space, A and Start click it. Tab goes in order. The right stick scrolls. Plain Page Up and Page Down are free for
  the page.
- What can't have the focus is passed over: disabled, hidden or `inert`, and anything with `tabindex="-1"`, which a page's
  own script may still focus.
- **While a modal dialog is open** (`showModal()`), arrows and presses stay in it. Of several the last opened counts.
- The page hears `move`, `press`, `back`, `tab`, `more` and `extra` the same way from keys and controller. It takes over a
  `move` or `press` by returning true (a carousel, say). In a text field the keys stay the field's.
- `press` comes before the click, and only from a key or the controller: the mouse just clicks. So what a button does
  belongs in its `click`, and `press` is for what comes instead.
- After a question (2.4) the focus is where it was before it.
- **A and B go by the letter printed on them.** Today `pad_event`, `run()` and BT-175's work screen go by place: SDL's
  south button presses, east goes back. On a Nintendo controller the south one is printed B. SDL knows the print
  (`SDL_GetGamepadButtonLabel`), from the controller's type and its mapping, so: A or Cross presses, B or Circle goes
  back, X or Square is `more`, Y or Triangle is `extra`. Unknown: by place, as now. The hints use the same call.
  - *For players:* nothing changes on Xbox and PlayStation controllers. On a Switch Pro or Joy-Cons, A and B trade, so
    they work as on the console, and as the hints say. On a GameCube one, B goes back, not X.
  - The kit's setup screen and in-game menu go by place too (setup_screen.cpp, game_menu.cpp). They have to change in the
    same release, or the launcher and the games would disagree.
  - It can't be right for a Nintendo-style controller switched to its Xbox mode: it says it is an Xbox one.
- `input.using` changes with the last thing touched, and `input.hints` has the names on the player's own controller.
- The C++ reads the controller and passes it on only while the window is in front, no game is starting and no file window
  is open. While a question is open it gets the presses, not the page. The browser's own gamepad access is off, so there
  is one path.
- While a controller is being set up (`controls.setting_up`), its presses go to the C++ alone.
- **Reduced motion:** the system's setting reaches a page the web's own way, CSS's `prefers-reduced-motion`. The
  questions' default style follows it too. `launcher.quiet` is something else: a page stops for that whatever is set.

### 2.8 A page's own store

`store_set` keeps a value under a name; `launcher.state.store` has them all. Text, numbers, lists and objects, 64 KB in
all, in one file in the launcher's data folder. Setting null removes one. The game picked last goes here. Nothing the
C++ reads is in it, so a broken store can cost a page's choices, never a game. The browser's own storage is off.

### 2.9 Who writes the words

| The C++ (one place, also for the terminal) | The page |
|---|---|
| Errors and reasons, progress, questions, messages, what a game needs, a file set's state | Labels on buttons, headings, tabs, empty states, layout |
| From the signed catalog: names, descriptions, notes, banner items | How any of it is cut, colored or left out |

A page branches on `code` and `status`, never on words. **An `Error` has its code and its values beside its
sentence**: `{code: "disk_full", values: {needed: 668000000, folder: "D:/"}}`; a `Job` and a `Message` a code alone, often empty (2.2). In the C++ the
sentences sit in one table, by code, with places for the values, and nothing builds a sentence elsewhere. English only
for now; another language would be a second table. One gap: what a game's own program says (why a pick was refused, what
it needs) comes as a finished sentence, code `game_says`. The contract would have to send codes for that.

### 2.10 What a page never gets

- **Files.** A page never sends a path. It asks for a pick; the C++ opens the system's window and keeps the answer. The
  folders in the state are for showing. A file dropped on the window goes to the C++ as a pick and the page isn't told
  its path. The browser's own file fields are off.
- **Commands or programs.** Only the actions above.
- **Addresses.** `open_link` names an item and one of its links in the signed catalog, and the player's own browser
  opens it. The page can't fetch: only `launcher://` loads, which serves the launcher's own files and the catalog's
  checked pictures. New windows, downloads and leaving the page are blocked.
- **Trust.** Keys, signatures, catalog and download addresses, sums and tokens aren't in the state at all.
- **Code from data.** The base sets a content policy: no inline script, no eval. Catalog and notes text comes as plain
  text and lines, never HTML. Words go in with `textContent`: `innerHTML` and its relatives throw an error in every page
  (launcher-window.md).
- **Other frames.** Only the top page of `launcher://` can talk to the C++.

### 2.11 Versions

- `launcher.interface` is a whole number, 1. **Adding** a field, action, event, status or error code doesn't raise it.
  **Changing or removing** one does.
- A family's pages say what they were written for in `page.json`: `{"interface": 1, "start": "index.html",
  "questions": "questions.css"}`. The base keeps answering the version before its own, in one small translating
  layer.
- Pages for a newer interface than the base has are not opened.
- When the family's page doesn't load or keeps crashing, pages it had before are shown (3.4). When there are none, a
  system box says so (launcher-window.md) and the launcher's own update still runs, so a bad page can always be replaced.
- Pages and base ship in one package, so at a release they match. Between releases pages can be updated on their own
  (section 3, BT-258).
- **What a page may rely on,** from the first release on, as long as the number stays the same: an action's name, its
  input and what it does; the names and meaning of fields, statuses, questions and their choices, events and error codes;
  and the order in 2.1. Since step 8 `install`, `update`, `uninstall`, `install_file`, `locate` and `unlink` have these
  names in the C++ too (`core/installs.h`).
- **What it may not rely on:** any words, how long something takes, which job runs first beyond 2.6, or the lists being
  complete. A page shows a code it doesn't know as `failed`, with the words that came with it, and passes over a status,
  event or field it doesn't know.
- **Adding doesn't raise the number,** so a newer page can meet an older base that lacks an action or field it uses. It gets
  `unknown_action`, or nothing. So pages also name the oldest launcher they work with (3.1).

### 2.12 The same actions from a terminal

The same program, asked with a word instead of a window (BT-192). It opens no window and loads no Chromium; only a game
needs a display. This is the plan; the building waits until 3.0.0 is out.

| Command | Action |
|---|---|
| `list` | reads `games`: key, name, version, status, update |
| `install mw3 [--folder DIR]` | `install` |
| `setup mw3 [FILE or FOLDER]` | `files_open`, then `files_search`, or the pick given. Several found: a numbered list |
| `play mw3` | `play`; ends when the game does and says how it went |
| `update [mw3 ...]` | `update_all`; without a name, all games, then the launcher |
| `uninstall mw3 [--game-files]` | `uninstall` |
| `help`, `--version` | |

- **Questions** are App's own (2.4), printed with their choices, and the answer is typed. `--yes` gives the ordinary answer
  to all of them. It never picks a dangerous one: `uninstall --yes` keeps the game files, which go only with
  `--game-files`. Without a terminal to type in and without `--yes`, the question goes to the error output, nothing is
  changed, and the command ends with 4.
- **Progress** is one line rewritten in place, or a line every few seconds when the output goes to a file.
- **Errors** are the same sentences, on the error output.
- **Ctrl+C** is `cancel`: it undoes, then ends. Once a game's files go in they go in to the end, and the command says so.
  With `play` it ends the command, and the game goes on.
- **`--json`** prints the interface's own shapes, one object a line: the state's `games` for `list`; else the job each time
  it changes, then the action's answer.
- **Exit codes:** 0 done, 1 failed, 2 not a command it knows, 3 canceled or declined, 4 a question nobody could answer,
  5 the game is being changed by something else.
- `--status`, `--setup` and `--ready-file` stay as they are: the launcher in MechWarrior 3's own Linux package passes
  those on to the game beside it. Only a bare word as the first argument is a command, so they don't collide.
- **`setup`** passes the pick, the answers and `cancel` on to the game, whose recipe it is (`--setup --search`, `--look`,
  `--install`; DESIGN.md). A game too old to serve its setup is refused as `too_old`.

**How it runs without a screen**
- A third class on App, `TerminalLauncher`, beside today's screens and the pages. `setup mw3 FILE` answers App's own "pick
  a file" with that file.
- App already runs without SDL's video. What needs a screen is `launcher_main`: `SDL_Init`, the boxes about a data folder
  that can't be used or is being moved, and the crash box. A command skips the first and prints the others.
- A command starts no quiet updates, doesn't prepare the launcher's own, isn't counted as a start of the launcher, and
  doesn't mark a finished update as seen.
- It has a log file of its own. Every start puts the last log aside and begins a new one, so with the same name a command
  would take the log of an open launcher. The log's lines, which go to standard output today, stay out of the terminal.
- On the Mac and Linux, Ctrl+C reaches every program in the terminal's group: curl, a game's setup, the game. A setup ended
  that way can't undo its copy. So a command starts its programs in a group of their own.

**Windows: a small console program** beside the launcher, with a name of its own from the family's `family.json`
(`battletech`, still to be settled). A window program's prompt comes back before its output, and its exit code is lost
(tried in the command prompt and in PowerShell). The small one starts the launcher with the same words, waits, and gives
its exit code; typed answers, Ctrl+C and output into a variable work through it (tried with one named `.com`). It is not a
`.com` beside an `.exe` of the same name: an old virus trick, which virus scanners look for. Double-clicked, it opens the
launcher. The launcher itself keeps its name.

**Linux without FUSE** (a container, say): the AppImage's own start program ends with 127 before the launcher runs, unless
`APPIMAGE_EXTRACT_AND_RUN=1` is set. It then unpacks everything at each start. The download page gives that line. The time
with Chromium inside is to be measured with the real package. There is no second download for it.

**The commits:** 1. `launcher_main` split, so both ways find the data folder, locks and settings in one place. 2.
`TerminalLauncher`, its log, `list`, `help`, `--json`, the exit codes. 3. `install`, `update`, `uninstall`, with questions,
progress and Ctrl+C. 4. `setup` and `play`. 5. Windows' small program, in the zip, the Setup and the updater's lists. 6. The
launcher's own update from a command, which opens no window. 7. The docs, the page's commands, and the whole way on a Linux
with no desktop and no FUSE, from curl to an updated game.

**One changer at a time** (BT-215, `launcher/src/core/locks.h`). The files are in `<data folder>/locks`, and the system
locks them. A file there means nothing by itself: it stays for good, and nobody ever has to remove one. When a program
ends, killed or not, the system lets go of what it held. The line in a file (a process number and what it does) is only
for the other launcher's words.

| Lock | Who has it | How long |
|---|---|---|
| `game-<key>`, alone | an install, update or uninstall, its original files, a disc's extras, the mending at a start | the whole job, until its records are written. An update in the background: from the moment its files go in |
| `game-<key>`, shared | a launcher this game runs from | until the game ends |
| `game-<key>.download`, alone | whoever downloads that game | until the job ends |
| `launcher`, alone | saving: settings, picked folders, the games list, a page's store, the count below | the moment it takes. The file is read again first |
| `update`, alone | the launcher's own update: its download, and its putting in place at a start or an end | until it is done |
| `open`, shared | every open launcher or command | while it is open. Moving the data folder needs it alone |
| `move`, alone | who tries to get `open` alone | while the data moves |
| `window`, alone | the launcher whose window is open (`Locks::only_window`). A command, a check and an update's helper never ask for it. One started by an update waits a while for the old one's to go | while it is open, also in the folder its data moves to |

The second one is refused, it never waits: `busy_elsewhere`, "MechWarrior 3 is being installed by another launcher. Try
again when it has ended." The game's `can` says so too, PLAY's as well while files go in. Where the game runs from another
launcher, it is `running`. UPDATE ALL passes such a game over and says why; a quiet update tries again half a minute later.

Each job on a game raises the game's count in `locks/changed` when it begins and when it has let go. An open launcher looks
there once a second and reads such a game again, so one installed from the terminal appears by itself. A launcher that was
killed raises nothing, so a game seen to be held is looked at until it is free.

What a killed launcher left half done is put right by the next one that takes the game's lock, before it does anything
else, and by an open launcher as soon as it sees the lock is free. A start passes over a game that another launcher has.

**What the locks can't see,** and what is done about it:

1. **A game that runs on after its launcher closed** holds no lock: the lock was the launcher's. So before an install, an
   update or an uninstall touches an installed copy, the launcher asks the system whether that copy's program runs (its
   path, on Windows, Mac and Linux), once before the download and again just before the files go in. It is given two
   seconds, as another launcher asks a game for its status now and then. Then: "Nothing was changed: MechWarrior 3 is
   running. Close it and try again." This also holds for a game started from its own icon. Until 3.0.0 only the update in
   the background and the uninstall asked.
2. **A game that updates itself** (BT-134) takes a lock of its own in its folder, `.rebuild-update.lock`. The launcher takes
   that one too while it puts files in. When the game has it, or has an update prepared for its next start, nothing is
   changed and the words say why. Without this, the game's next start would put its older update over the new files.
3. **A launcher before 3.0.0** knows no locks. A 2.x that is open beside a 3.0.0 is as safe as two 2.x are today, no more.
4. **A Setup that outlives its launcher** (Windows): the launcher's own Setup is found by its running program at the next
   start, as before.

**A setting is never lost in silence.** When another launcher has `launcher` for more than two seconds (it hangs, or the
computer is all but stopped), the change is in use at once, and kept. The launcher says "Your change is in use, but not
saved yet: another launcher is busy with the settings. It is saved as soon as that one lets go.", tries once a second, and
says when it is saved. One that closes meanwhile waits two seconds more and then writes without the lock, as every launcher
does today. A page's `store_set` isn't kept: it is refused as `busy_elsewhere`, and the page still has the value.

**Moving the data folder.** Going from shared to alone is not one step: the system lets go in between. So a launcher takes
`move` first, and only the one that has it tries. Two that try at once: one is refused at `move`, the other finds the first
one still open. Both are refused, or one wins, never both. One that starts while the data moves waits two seconds, then
says "Another launcher is moving your data folder. Open this one again when that has ended." and closes.

**A started program gets none of it:** the files are opened so that no child has them. A game or a Setup that runs on
after its launcher keeps nothing locked.

**Where the system can't lock** (some network drives, a folder that can't be written to), one line in the log says so, and
everything goes on as it did without locks.

Two launchers with different data folders don't see each other's locks. That is right for portable copies, which have
their own games, and I'd leave the rest.

### 2.13 What retro-re asked for

All of it is in, from both rounds of comments on the story. Where it came out differently:

- *Failed* and *running* sit beside a game's status rather than being one. *Try again* is the same action again; an
  error's `next` names it. The game picked last is in the page's store.
- *A file used where it is* mostly exists: a game's `--look` already answers `in_place`, and the launcher then copies
  nothing and asks nothing. The same word in a game's status, and the kit letting a single file count, are still to come.
- *Reduce motion* needs nothing from the C++ (2.7).
- *Full screen* has one trap: on the Mac a full-screen launcher made macOS turn on Game Mode, and the file window then
  took 7 to 12 seconds, so today's launcher never is, and pages can't ask for it.

The page decides alone: sorting, filters, favorites, hidden games, the picked game, the banner's timing, its buttons'
words, UPDATE ALL's box.

Not promised to pages until they are there (2.2): links (games list), `in_place` in a status (contract), repair, and each
game's own settings as a list.

## 3. Pages updated on their own (plan, BT-258)

The launcher's look changes without a launcher release, from 3.0.0 on (decision 1094). **Nothing here is built yet.**
Written against 6f745f1.

**In short:**
- The pages are one zip, signed with the games list's key. The signed games list says which one is the newest.
- The launcher fetches it in the background, checks it, keeps it, and shows it from its next start.
- The zip is never unpacked to the disk. The window reads it into memory once, checks the sum of those very bytes, and
  serves the pages from there.
- The newest pages win, always. A bad package is taken back by publishing the earlier pages under a new number.
- A package whose page doesn't come up is passed over in the same start: the last good one is tried, then the app's own.
- Games and the launcher itself are updated by the C++, whatever the page does. So a bad page can always be replaced.

### 3.1 The package

`battletech-pages-14.zip`: a plain zip (stored or deflated), `page.json` at its top, beside it the pages' files.

```js
{"interface": 1, "start": "index.html", "questions": "questions.css",   // as today (2.11)
 "pages": "battletech",       // whose: must be this launcher's own name for them, a new field in family.json
 "number": 14,                // rises by one with every package of this launcher, and is never used twice
 "launcher": "3.0.0"}         // the oldest launcher it works with
```

- **The app's own pages have the same `page.json`,** number included, so the two can be compared.
- **The oldest launcher is a version, not an interface number.** Adding an action doesn't raise the interface's number, and
  a page can also need a fix in the base. A version covers both, and the check in 3.7 can run that very launcher. Each
  launcher counts its own versions; its packages are its own too, so BattleTech's and Retro's never mix.
- **What it may hold:** the types the window serves (`mime_type`: html, js, css, json, png, jpg, webp, svg, ttf, otf, woff2,
  ogg, wav) and `.txt` for the fonts' licenses. Anything else refuses the whole package.
- **Limits:** the zip 10 MB, all of it unpacked 20 MB, 300 files, a path 120 characters. Retro's pages are 0.3 MB today.
- **Names:** letters, digits, `-`, `_`, `.` and `/`; no empty part, no part beginning with a dot; no two that differ only in
  case. The names are only keys into memory, so none can point outside. The packing tool and the launcher both check.

**Never unpacked to the disk** means there is no folder to escape from, nothing half unpacked after a power cut, and no
file that can change between the check and the page.

### 3.2 Where it is offered

A line in the signed games list, beside `latest` and `next`:

```js
"launcher": {"latest": {...}, "next": {...},
  "pages": [{"number": 14, "launcher": "3.0.0", "file": "battletech-pages-14.zip", "size": 412345, "sha256": "...",
             "sig": ["..."],                      // the zip's own signature, a line for each key
             "urls": ["https://reverse-engineered.com/launcher/pages/battletech-pages-14.zip",
                      "https://github.com/<owner>/mw3-re/releases/download/launcher-pages/battletech-pages-14.zip",
                      "https://<mirror>/<owner>/mw3-re/releases/download/launcher-pages/battletech-pages-14.zip"]}]}
```

- **Why the list and not a file of its own:** the list is already signed, asked for at the start and every four hours, on
  three addresses, kept for a start with no connection, and never replaced by an older one. A second signed file would
  need all of that again. The cost: a change of pages is also a new revision of the list.
- **Launchers before 3.0.0 ignore the field.** Unknown fields under `launcher` are passed over, as `next` was. To be shown
  before it is published: `check_old_launchers_take.py --field pages`.
- **Up to four entries,** for pages that need a newer launcher: older launchers go on getting theirs. A bad entry is left
  out and the rest of the list kept.
- **Addresses:** up to four, https, asked in order. The sum decides, so an address needs no trust. **First the site, then
  mw3-re on GitHub, then the mirror's copy of mw3-re** (decided by the owner; no repo of its own).
- **In mw3-re, one standing release holds every package as a file:** the fixed tag `launcher-pages`, marked as a prerelease.
  A release for each package would push the step release out of the newest 40, all that launchers up to 2.5.3 see (decision
  1064), and files in the repo would stay in its history for good. What was checked, 2026-12-24:

| | |
|---|---|
| Is it taken for a launcher? | No. Every released launcher that looks for updates (1.1.0 to 2.7.0) passes over prereleases, and takes only tags of `v` and three numbers. Read in the code of each; run in the rehearsal (3.8) |
| Is it in WHAT'S NEW? | No: prereleases are left out there too, in each version that has it (from 2.2.0) |
| Its place in GitHub's list | Set by the date of the commit its tag is on, not by when it was published or got a file. GitHub documents that date (`created_at`), not the order; the order is what public repos show. One there has a standing release from 2019 on a commit from 2017, gets files daily, and is last of 64. **So the tag goes on mw3-re's first commit:** then it is last, and takes none of the 40 places. `publish` refuses when it is on another commit, or the release isn't a prerelease |
| Does the mirror get files added later? | Yes. Its sync compares the files of a kept release at every run. Run with stand-ins: five packages one after another, each arrived and the earlier ones stayed. It keeps the files of the newest two releases of each kind of tag, and this tag is a kind of its own, so the launcher's two aren't touched. It runs every six hours, so a publish starts it at once, as a release does |
| Can files be added to a published release? | Yes, as long as GitHub's "immutable releases" stays off for mw3-re. It is off |
| Is it left out of the download counts? | **No.** The site adds up every file of mw3-re but the `SHA256SUMS`, and takes a `.zip` for a Windows download. Before the first package is published it has to leave out `*-pages-<n>.zip` and its `.sig`, in the totals, by day and by system |

- **Each launcher has its own** by its own list. Retro's needs two things first: a signing key in its `family.json`
  (`keys` is empty, so it takes no fetched list at all today) and its list on the site.

### 3.3 What is checked, and when

| When | What |
|---|---|
| The list arrives | Its signature and revision, as today |
| The package arrives | Size and sum as the list says; the zip's own signature; then its names, types and sizes; `page.json` agrees with the entry |
| Each start | The signature of the kept zip, by the keys good now. So one signed with a key since revoked is not shown |
| The window opens | It reads the file once and checks the sum of what it read before using any of it |

- **Why a signature on the zip as well as the list's:** the last good package is no longer in the list, and has to be
  checked at a start with no connection.
- **Before the signature is good, nothing in the zip is read.** The reader is hardened all the same: today `Zip::read` takes
  the room a file says it needs before anything has checked that number.
- **Not covered:** a program that already runs as the player can change the launcher itself. This is no defense against that.

**Which pages win:** of those that may be used, the highest `launcher`, then the highest `number`. The app's own win a tie.

| May be used | |
|---|---|
| The app's own | always |
| A kept package | signature good, its `launcher` not newer than this one, an interface this launcher has, not given up on (3.4) |

- **An older package never replaces a newer one, without exception.** To take 14 back, 13's pages are published as 15 (3.7).
  Then one rule covers every case, also a launcher that was closed for a month or is offline.
- **After a launcher update** the same rule holds. A package stays only if it names at least the launcher the app's own pages
  name, and has a higher number. **A higher number alone isn't enough:** if 3.1.0's own pages name 3.1.0, a later package
  that names 3.0.0 is never shown on 3.1.0. It would lack what 3.1.0's pages use. So such a change needs a package for each,
  or one that names 3.1.0, and `publish` works out who would see what (3.7).
- An entry taken out of the list changes nothing for those who have the package.
- **A development build** (a version that isn't only numbers, `3.0.0-dev-g1a2b3c4`, or none) is new enough for every package, as
  it is for the games' entries. It keeps its packages and its `pages.json` in a folder of its own, `pages-development`, so in a
  player's data folder it changes nothing of his. A version of numbers alone (`0.1.0`) is taken at its word: it gets only
  packages that name it or an older one.

### 3.4 When new pages come in, and when one doesn't come up

**At the next start, never while the launcher is open.** Fetched and checked in the background, the package waits. A page
closed while a game runs and opened again gets the same pages, as they are in memory. The state has
`launcher.pages: {number: 13, waiting: 15, offered: null, coming: false, passed: [{number: 14, why: "a script's error at main.js:12: ..."}]}`.
A number that isn't there is null. `offered`: newer ones that wait for the player, as the switch is off (3.5). `coming`: being fetched.

**The log, the crash report and the version line say the same:** `3.0.0, pages 13; passed over 14: a script's error at main.js:12: ...`.
The file and line come first, so a long message can't cut them off. So a report from a player says which pages he saw, and which were passed over and why.

**A page has come up when all of this is true.** Today's `drawn` means only that two frames have passed, which an empty page
reaches too.
1. It has drawn: fonts and pictures in, two frames gone by.
2. None of its scripts or stylesheets was missing, and none of its scripts ended in an error until then.
3. There is something visible to press.

The base's script looks, and the window tells the launcher. All three become part of what a page has to do (2.11).

**The window gets the pages in order,** best first: the newest package, the last good one, the app's own. When one doesn't
come up it goes on to the next by itself and says why. The player has seen nothing yet, as the window only shows itself
once a page has drawn. Chromium isn't started again.

| What happens | The package |
|---|---|
| A script's error, a missing script, nothing to press | given up on |
| Its process ended or hangs before it has come up | given up on |
| Not up after 20 seconds, or the launcher ended meanwhile | tried once more at the next start, then given up on |
| It came up, and its process ended more than three times in a minute (today `failed ended`) | given up on; the next pages come in at once, the one time that happens in front of the player |

- **What the launcher refuses isn't an error.** `launcher.ask` always answers and never throws: `{ok: false, error: ...}`. So a page
  that asks at its start without a connection comes up. **The rule for a page's author: look at `ok` before anything else of an
  answer.** A script that takes a refusal for a good answer fails, and the package is given up on, on that computer alone.
  `--check-pages` therefore runs each package twice: every action answered "ok", and every one refused with `offline`.
- **Given up on** lasts until the launcher itself is updated, or a package with a newer number comes.
- **A note, `trying`, is written before a package is opened** and taken away once it is up. It catches the case where the
  launcher ends with its window (Mac). If the note can't be written, the app's own pages are used.
- **The app's own pages are never given up on.** They are shown as soon as they have drawn, their errors are only said, and they
  have the whole 20 seconds to show something to press. If they fail too, today's system box comes (`window_failed`).
- **`last_time`** (window-opening, launcher-window.md) no longer stops the first try when a package was being opened:
  the note already says what to avoid.
- **What can't be noticed:** a page that comes up but where, say, the UPDATE button does nothing. For that there is a newer
  package, which the C++ fetches whatever the page does, and `--own-pages`: an ordinary start with the app's own pages. It
  fetches none, and leaves what is kept and noted exactly as it was: nothing is tried, given up on or cleared by it.
- **The base's own plain page is dropped** (decided). When the app's own pages fail too, the system box comes, and the launcher's
  own update runs from there without a window.

**Questions come with a style from the package** (`questions.css`, 2.4), and no style may hide one or make it impossible to
answer. The words, the buttons and what they do are the base's. What guards the rest:

| A style that | Is stopped by |
|---|---|
| hides, covers, moves out of sight or shrinks a word or button, takes its press away, adds words, hides behind see-through color | today: rules no style can override (`ask.css`), and `ask.js`, which measures every word before the question is shown, each second after, and at each new size. If one fails, the default style is used |
| has words in the color of what is behind them | **new:** the contrast of each word against the colors behind it, at least 3 to 1, in the same measuring |
| turns or mirrors words, or blurs, darkens or blends them | **new:** `filter` and `mix-blend-mode` can't be set, and a turned or mirrored word fails the measuring |
| has a picture behind the words, or a font without letters in it | **new, before publishing only:** `--check-pages` draws every question with and without its words and compares the pictures. A word that makes no difference fails |

**`--check-pages` shows every kind of question once** with the package's style, at a small, a usual and a large window, and
fails when the default style had to be used. The eleven kinds and the box for a dragged file are in the kit
(`docs/examples/questions.json`), with long texts and every button they can have. While running, a bad style costs a player
the look of a question, never the question.

### 3.5 When something is in the way

In the data folder, beside `catalog/`: `pages/` with the zips, a `.sig` beside each, and `pages.json` (the last good number,
the ones given up on, the launcher version that gave up). At most three zips: shown, last good, waiting. In a portable
copy it is where `catalog/` is.

| | |
|---|---|
| No connection, or blocked for good | The kept pages, else the app's own, which every launcher ships with. Nothing waits for the network (below) |
| A full disk | The room is looked at first. A failed write removes its own part, changes nothing else, and is tried again an hour later |
| No address has it now | The next one is asked at once; when none has it, all again an hour later, or as soon as a newer list is in use. An address that sends more than the list says is left as it comes |
| A damaged zip | Removed; the last good or the app's own; fetched again |
| `pages.json` lost or damaged | Every kept package counts as untried |
| The data folder can't be written | Nothing is fetched, and the app's own pages are used, as `trying` can't be written |
| The data folder is moved, or its drive goes away | The open window has its pages in memory. A move first stops a fetch, and the kept zips are copied with the rest |
| Two launchers | Each reads into memory, so neither can take pages from the other. A lock covers fetching and removing: the second does without. `trying` is a folder with the note and a lock, so an open launcher isn't taken for a crash; the second one then takes only what has come up before |
| The launcher closes during a fetch, the data folder is about to move, or the switch is turned off | The fetch stops at once, as every other does, and lets go of the folder |

**With no internet at all,** also when a player has blocked the launcher for good: the window comes up at once with the pages it
has, with no error box and no wait, installed games can be played, and the state says `online: false`. No answer at all takes longer to
notice than a refusal, so the start may not depend on either. Named tests, on the three systems, from a first start on:
`every_address_refused` and `every_address_silent` (3.8; mw3-re, `tests/launcher_pages/new_pages.py`).

**Battle.net's app, to compare** (looked up 2026-12-24; only what is public):
- Its offline mode is chosen by the player at the login, for some games, and needs a login from time to time
  ([Blizzard's support](https://support.blizzard.com/en/article/2862), as a search shows it; the page itself asks for a login).
  Ours has no login, so there is nothing to choose: it just works.
- A player reports UPDATE in place of PLAY while offline, for a game that was up to date
  ([Blizzard's forum](https://us.forums.blizzard.com/en/starcraft/t/no-longer-can-play-starcraft-without-internet-connection/3091)).
  To do better: with no connection an installed game always has PLAY. The two tests look for it.
- How it keeps its pages isn't documented anywhere I found, so nothing here is taken from it.

**The switch "update the launcher by itself"** (decided): when it is off, no pages are fetched either, and no address is asked for them. They are offered with UPDATE
ALL. Pages are code, and a player who said no to updates means that too.

### 3.6 How the window serves them

- `Options.pages` becomes a list: each a zip with its sum, or a folder. Folders stay for the app's own pages and for the
  developer's option.
- `Pages` (cef/pages.cc) gets one function, "this file's bytes", from the folder or from the zip in memory. Everything after
  it is shared: types, rules, `start.js`, and `questions.css` with its fonts and pictures.
- **The limits are the same lines of code for both:** `kRules`, `kAskRules`, no markup from text, only `launcher://`, the
  actions checked twice. A test runs today's test of what a page can't do on a package too.
- The window has no key and makes no decision about trust. The launcher checks the signature and gives it the sum.
- New lines to the launcher: `up <n>` and `passed <n> <why>`. The lines' version stays 1, as no launcher with them is out.
- The kit's `Zip` gets a way to read from memory, with the limits given before anything is inflated.

### 3.7 The tool

`tools/pages/pages.py` in the kit, for every launcher. Python, no private address in it.

| Command | |
|---|---|
| `pack <folder>` | Checks names, types and limits, and that no page has inline script or a web address to load from. Writes the zip; the same files give the same bytes. Refuses a number that is already out |
| `check <zip>` | Runs it on **the oldest and the newest released launcher that would show it**, and keeps the result with the zip's sum, in `<zip>.json`. Once on each system: copy both files along |
| `sign <zip>` | With `sign.py`'s keys. The lead's |
| `publish <zip>` | Refuses without a good check from all three systems. Puts the file and its `.sig` on the site and into mw3-re's standing release, starts the mirror's sync, fetches it back from each address and compares; only then writes the entry into `games.json`. The list goes out as always (`publish_catalog.py`). First it says who sees what (below) |
| `released <version> <page.json>` | After a launcher's release: notes the pages it has in it |
| `take-back <n>` | Makes a new package (from the kept one, or from where it was published), with the next number, from the pages before `<n>`. `launcher` stays `<n>`'s, so it wins wherever `<n>` did. Then `check`, `sign` and `publish` as for any other. When the pages before `<n>` are the ones in a launcher, `--from` gives their folder |

- **Taken back is out of the list for good,** whoever could show it. A launcher that has it already keeps it until it can show
  what takes its place, as no list can take pages away. So `take-back` and `publish` refuse pages for a newer interface than
  one of those launchers has, and name it.
- **`publish` runs again after it broke off:** nothing is in the list until every address has given back the same bytes.
- **The list holds what some released launcher shows,** four packages at most, and no other.
- **No address is in the tool.** `catalog/pages.json` has the public ones, the release and the files' names;
  `PAGES_SITE_DEST` and `PAGES_MIRROR_SYNC` say how the site and the mirror are reached.

**Who sees what.** `catalog/pages.json` in each launcher's repo has every released launcher from 3.0.0 on with its own pages'
`page.json`, and every package. `publish` works out by the launcher's own rule what each launcher would show after this package,
and prints it:

```
3.0.0   pages 21 (this package)
3.1.0   pages 20 (its own: they name launcher 3.1.0, this package 3.0.0)
refused: 3.1.0, the newest launcher, would not show this package. Name launcher 3.1.0 in page.json, or give --not-for-newest
```

**The check with the oldest launcher** needs that launcher's help, so this has to be in 3.0.0 itself:
`<launcher> --check-pages <zip>`. It opens the window hidden, with a made-up state and no core behind it: every action is
answered "ok", and in a second run refused with `offline`, and nothing is done. It needs no signature, as nothing can happen and
nothing is shown. It fails when the page doesn't come up, has an error, or asks for an action this launcher lacks; when a question
needed the default style; and when a word of a question makes no difference to the picture.
- Every kind of question is shown at 640x480, 1280x720 and 2560x1440, and drawn twice, with its words and without. One that
  fails at one size isn't tried at the next.
- It prints the package's number, launcher and sum, a line `wrong: ...` for each thing found, and last `good` or `not good`. It
  ends with 0 for good, 1 for not good, 2 when it couldn't be checked.
- It finds an action only when the page asks for it. So the tool also compares every `launcher.ask("name"` in the scripts
  with the names that launcher has (`--check-pages --names`). A name put together while running escapes both.
- How it looks is for a person: `page-picture`, built from that release's tag and kept, makes the pictures.
- **Where the released launchers are kept:** for good in their own GitHub release, and on the mirror. `check` takes them from one
  folder on each computer (`--launchers`), `<version>/<system>`, and fetches one that is missing from the release, by the signed
  `SHA256SUMS`. What it starts there:

  | System | From the release | Kept as |
  |---|---|---|
  | `windows` | the portable zip | its folder |
  | `mac-arm64`, `mac-intel` | that Mac's disk image | the app, copied out |
  | `linux` | the AppImage | the file |

  An Intel Mac's launcher runs on the Apple one through Rosetta. `page-picture` for the version is beside them. Our own places are
  in the release notes we keep apart, not here.
- A release of the launcher packs its own pages with the same tool, so its `number` is always right.

**A bad package, step by step:** `take-back 14` makes 15; check; the lead signs; publish. A launcher that is open
fetches it within four hours, one that is closed after its next start. Either way 14 can be seen once more, because the
start never waits for the network.

### 3.8 The commits, and what is tested

Everything new is in the kit: `launcher/src/pages/` (a part of its own, no SDL, no Chromium), `src/window` and `tools/pages`.

| No. | Commit | Tests | On |
|---|---|---|---|
| 1 | `Zip` from memory, with limits | Bad sizes, two files of one name, cut short; today's zip tests | Mac, Windows, Linux |
| 2 | The list's `pages` | Good, bad and too many entries; an older launcher's reading (hub) | the three; released launchers: Mac |
| 3 | The package and the keeper: check, keep, choose, `trying`, giving up, locks | Every row of 3.3 to 3.5, with made-up versions, a test key, a revoked key, a full disk, a folder that can't be written, two at once | the three |
| 4 | The window: a list of pages, zips from memory, up or passed over, the questions' new guards | Each way of not coming up; the limits on a package; the file removed or changed while open, then back from a game; a style for each row of the table in 3.4; all pages failing: the system box, and UPDATE from it | the three, hidden |
| 5 | Fetching: a thread of its own, stopped at a quit or a move | Stand-in server: wrong sum, too large, stops halfway, first address down; every address refused, and every one silent: the keeper's pages are there at once, and a quit doesn't wait | the three |
| 6 | `--check-pages`, `--own-pages` | The example page, one that fails only when an action is refused, one with a missing action, one with a script's error, one whose style hides a question | the three |
| 7 | `pages.py` | Each refusal; the same bytes twice, and the launcher's own reader reads them; the standing release's tag on another commit, or no prerelease: refused; `take-back` wins over what it takes back; 3.1.0 with its own pages for 3.1.0, and a later package that names 3.0.0: refused, and taken when told so | Mac; `check` on the three |
| 8 | The calls from the launcher (below) | A whole run: list, fetch, next start, bad package, taken back; `every_address_refused` and `every_address_silent` (3.5) | the three, hidden |

A rehearsal comes last, before 3.0.0 is published: a real package for each launcher, signed with a test key, onto the
finished 3.0.0 on the three systems, then a bad one and its taking back. And two released launchers, 2.7.0 and the oldest that
looks for updates and still runs (from 1.1.0 on), with a made-up GitHub list that has the standing release **first**: neither
may offer it, show it in WHAT'S NEW or miss the real newest launcher. Each new test gets a break that shows it fails.

**The calls from the launcher** (`App`, turned on by `PageLauncher` with `use_pages()`; today's screens keep and fetch nothing):
1. Before the window opens, `page_sets()`: the keeper's pages in order, for `Options.pages`.
2. When a list is put in use, at the start and later, `list_pages()`: its `launcher.pages`, and the keys good now. `merge_lists`
   (core/catalog.cpp) takes them from the newest list alone, so a list without them takes them back.
3. `Handlers.up` and `passed`: `pages_up()` and `pages_passed()`.
4. Quitting, and before the data folder moves: the fetch is stopped. After the move it goes on in the new folder, or in the
   old one when the move failed.
5. `launcher.pages` in the state, and `3.0.0, pages 13; ...` in the log and with a crash (`crash_report_note`).
6. `update_launcher` and UPDATE ALL's `launcher: true` fetch offered pages when there is no newer launcher, and the player is told
   what came of it.

Which pages a launcher takes is `pages` in its family.json, the name its packages have; without it, none. A check run (hidden)
fetches none but with `<PREFIX>PAGES_FETCH`.

Commits 1 to 7 don't wait for it. Commit 4 changes what `Options.pages` is, before anything uses it.

### 3.9 Open

1. **Before the first package:** the site's counts must leave the packages out, live (3.2; a story of its own). The standing
   release is made with the first real package, by the one who publishes it.
2. **Retro's key:** the same as BattleTech's or its own. Keys are per launcher in `family.json`, and a package names its
   launcher, so either works.
3. **To try first:** whether 20 seconds is enough on a slow computer at a first start with a virus scanner. A wrong
   answer costs one start with the earlier pages, or two and that package.
4. **To try first:** a window on the Mac going from one page set to the next before it has shown itself.
