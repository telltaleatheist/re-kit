# The launcher's C++ without its screens (plan, BT-184, 2026-12-23, second draft)

How launcher.cpp comes apart into a core that knows no screen, no window and no family, in steps that each leave a
launcher fit to release. The core offers the data, actions and events of plan-launcher-pages.md (called "the interface"
here). Three things stand on it: today's RmlUi screens, web pages if they come, and the terminal commands (BT-192).

Written from the kit's main at 9657aaa, with BT-174, BT-175 and BT-176 in it. Code is named by function.

## 1. The shape

```
              core  (rekit_launcher_core: no SDL window, no RmlUi, no Chromium)
   state + actions + events + questions,  tick()
      |                    |                        |
  RmlUi screens        web pages                 terminal
  (today's look,       (a window of its own,     (commands, BT-192)
   later removed)       started when needed)
```

**The program itself must not link Chromium.** The commands have to run on a bare Linux without the libraries Chromium
wants, and the launcher has to be able to update itself when Chromium won't start. So the window is a program of its own
on Windows and Linux, started when a window is needed, and on the Mac a library loaded then (launcher-window.md: on
Windows Chromium's sandbox only works that way, and on the Mac the Dock icon and the window have to be one app's). The
core also never starts SDL's video. SDL's processes, files and threads are fine without a display, so they stay.

**One thread owns the core.** It is the program's main thread. Everything in the state, every action and every rule
runs there, so there are no locks in the logic.

### 1.1 The parts

| Part | State it owns | From today's code |
|---|---|---|
| **State** | The numbered snapshot, who listens | new; takes over what `model()` works out |
| **Games** | For each game: where its copy is, its record, what its program said, linked or ours, what blocks it | `resolve_games`, `find_link`, `gone`, `kit_refresh`, `ask_later`, `asks_collect`, `blocked`, `need_where`; `installed_`, `linked_`, `source_`, `kit_status_`, `later_`, `games_place_`, `files_place_` |
| **Catalog** | The catalog in use, a fetched one that waits, newest versions, online or not | `start_catalog_fetch`, `take_catalog`, `start_games_check`, `take_games_check`, `recheck`, sdl_catalog; `checks_`, `self_check_`, `offline_` |
| **Jobs** | The two lines, groups, progress, results | `core/jobs.h`, `core/group.h`; still in the launcher: `job::Job`, `upd_rows_` (the box's rows and words), `auto_original` |
| **Installs** | What each action was asked with, until its job ends; the updates that wait for their game to close | `core/installs.h`; still in the launcher: `get_original`, `needs_go`, `game_installed` |
| **Finder** | One search for the player's own copy: whose, its words, the copies found, what is offered, why a pick was no good | `core/finder.h`; still in the launcher: `known_copy` (what it knows of the older games' files), `served_installed`, `disc_added` |
| **Questions** | The one open question and what it was asked about | `confirm_go_`, `ask_needs`, `ask_place`, `notes_once`, `Launcher::moved`'s ask |
| **Runs** | A game each: its process, first frame, own words, log, how it ended; the day it was last played | `core/runs.h`, `core/played.h`; still in the launcher: what must be true before a start (`run_kit`, `play`, `start_pm`), and its files offered after a failed one (`game_ended`) |
| **Own update** | The launcher's newer version, a staged one | `core/own_update.h`; the asking, the download and putting it in place: sdl_update, called through `OwnUpdateWork` |
| **Kept** | Settings, notes seen, a page's store, mw3.cfg's keys, the data folder and its move | launcher_settings, `seen`, `keep_notes`, `core/data_move.h`, own:: |
| **Controllers** | One device being set up | `core/controllers.h`; still in the launcher: SDL's side, which controllers it has and their events as names |
| **Counts** | What is still to send | `count_update`, `report_start_try`, `report_play` |

### 1.2 What the core asks of the outside

A small set of functions given to it at the start, so tests and the terminal can stand in for each:

| Asks | A window gives | The terminal gives | A test gives |
|---|---|---|---|
| Write or remove a game's files | `file_work.cpp`: sdl_games' and game_setup's functions, unchanged | The same | Stand-ins that say what they were asked for |
| Put this question | RmlUi's confirm screen, or the base's dialog box | Printed, answer typed | The next answer from a list |
| Pick a file or folder | The system's window | Not asked; the command names it | A path, or "canceled" |
| Open this folder or link | The system | Printed | Noted |
| Come to the front | The window | nothing | Noted |
| The time | The clock | The clock | A clock the test moves |

Running programs and fetching stay direct calls. Today's tests already swap those with stand-in programs and `file://`
addresses, which tests more of the real code than a fake would.

**All of it together since step 14 (BT-215):** `launcher/src/app`, library `rekit_launcher_app`, class `App`. It is the
launcher without a screen: the core's parts, what holds them together, the state, and every action by name
(`actions.cpp`). It links SDL for processes, files and time, and nothing that draws: no RmlUi, no window, not rekit_sdl.
Today's screens are a class over it (`Launcher` in launcher.cpp), and so will the pages' window and the commands be. What
a screen does for it are hooks named for what they mean: the file and folder windows, opening a folder or a link, full
screen, coming to the front.

**An action by name** goes in with `act(name, input, give)`, and `give` is called once with the answer, soon or when
the player has answered. One that can ask something has the place alone: while a question or the file window is open,
another is refused as `busy`; one that only waits for a program's answer gives way to the next and gets `canceled`. The
same one asked for twice gets the one answer. `answer(question, choice)` takes what the player chose; its choice
`change_folder` opens the folder window over a question with a folder. Nothing by name waits on the thread for a program,
but for the status of a game just installed, or just picked, when nothing else may go on.

**The data folder comes with each call,** as do the catalog's addresses and the switches: a part never keeps them from
the start. The player can move the folder while the launcher is open, and a kept path would go on writing to the old one.

**Where a part lives:** `launcher/src/core`. Its library links the kit alone, no SDL, and so does its test program, so a
call to a window, a drawing or a family's name fails the link. In it since step 3 (BT-210): Clock, Counts, Notes, the
settings with their rows, and Store. Since steps 4 and 5 (BT-211): Games (`core/games.h`), the asks (`core/asks.h`), the
games list (`core/catalog.h`) and the newest versions (`core/newest.h`). Since step 6 (BT-212): the questions
(`core/questions.h`) and the interface's types (`launcher_state.h`).

**The questions since step 6 (BT-212):** each is a type that holds what it was asked about, and `question_of` gives any of
them as the interface's `Question`: words, folder, choices, the one picked first, the one Escape gives. `Launcher::asked_`
is the one open on the confirm screen; `before_play`, `uninstall` and `quit` are asked in places of their own. The
screens draw a question from that data, and one table (`kChoices` in launcher.cpp) says which button each choice is. A new
question needs its type, its words and its rows there. Vulkan's help is drawn the same way, though a page gets it as the
error `graphics`. When `where` is answered, the answer goes with the action it starts, until that ends (step 8).

**The games that run since step 11 (BT-214):** `core::Runs` follows each from its start to its end: the first frame, the
game's own words before it, a slow one, and what is said when it closes, fails or starts itself again. Three kinds: one
that signals its first frame, one that runs from its start, and a game's settings window, which is no play. Starting a
program, asking after it and letting it to the front are a table of functions (`Programs`), so the core links no SDL.

**`last_played`** (`core::Played`) is the player's own day, kept in `last-played.txt` in the data folder as a play
starts. It stays on the computer: no report or count reads it. A missing, damaged or future day is "never played".

**Which games list may be used since step 5 (BT-211):** the types say it, so an unchecked one doesn't compile.
`signed_list` is the one place a list's signature is checked, and the only one that makes a `SignedList`. What is put in
use is a `UsableCatalog`, made of the launcher's own list, signed ones, and the entries of games still on this computer
that later lists dropped (`KeptEntry`). Such an entry comes from the signed list kept for it. When that list's signature
isn't good, the entry comes without its repo and every other thing that could be fetched (BT-230), so the game is shown,
played and uninstalled, and there is nothing to download it from. Test programs alone (`REKIT_TEST_BUILD`) can put any
list in use. There is no fixed number of games.

### 1.3 Threads

| Thread | May touch |
|---|---|
| Main | Everything |
| A job's worker | Its own inputs (copied in), files on disk, its game's lock. It reports by putting a message in the core's inbox |
| Asks (a game's status, versions, the catalog, notes) | The same: copied in, answered through the inbox |
| The file window's answer (another thread on some systems) | The inbox |
| Chromium's own threads | Never the core. Its messages go to the inbox, the state goes back as text |

`tick()` empties the inbox, moves the jobs on and says what changed. The inbox wakes the main loop, so nothing polls:
today about ten "is it done?" flags are read every frame. The calls that stop the picture today (a game's
`--describe`, `--copies`, `--search`, `--controls`) become asks.

**Changing a game since step 8 (BT-213):** `core::Installs` has the actions by the interface's names: `install`, `update`,
`uninstall`, `install_file` (after `check_file`), `locate` (links a copy) and `unlink`.
- **Asked with.** An action copies all it needs at the press: the release, the folders, the picked file, the program's
  arguments. A second press, another game's question or a new games list can't change it half way.
- **The file code** is a table of functions (`FileWork`), so the core links no SDL. The launcher and the hub's tests fill
  it from `games::file_work()`. The core's tests use stand-ins, which prove order, refusals and stops; what is on the
  disk afterwards is proven only in the hub, with the real code.
- **What others do about it** is asked and told through `InstallEvents`, named for what happened ("the files will
  change", "the install ended"). What fetches original files and goes on with a group sits behind them.
- **A function missing from either** is looked for once, at the start: logged, and every action is refused, so it is
  never met half way through one.
- **A refusal** has the interface's own name (plan-launcher-pages.md, 2.3) and today's words, empty where today says
  nothing: `busy`, `no_release`, `no_uninstaller`, `not_this_game`, `launchers_own`, `bad_input`, and `failed` for a
  missing function. An UPDATE that waits for its game is no refusal: it is `held`.
- **An UPDATE of a running game waits,** one a game. It is forgotten when it starts, when the game's program is gone at
  the moment its turn comes, when the game is uninstalled, another copy is linked or its copy is unlinked, and when the
  launcher quits. A program that is gone is taken for nothing more than that: its drive may only be unplugged.

**Finding the player's files since step 10 (BT-214):** `core::Finder` has the search of one game at a time, by the
interface's names: `open`, `close`, `search`, `pick`, `use` (a copy it listed), `install`, `add` and `convert`.
- **Asked on a thread.** `--describe`, `--copies` and an older game's `--search` no longer hold the picture; `frame`
  tells what has answered. The RmlUi screens have no picture of an open question, so they still `wait`. A page need not.
- **Given up** when the page is left, another game is opened or the launcher quits: the program is told to stop, the
  thread ends by itself, and nobody hears the answer. The next search doesn't wait for it. One that is only asked has
  5 s to end, then it is ended; a look keeps its 30 s, as it may be half way through a disc. A quit waits for both.
- **Before a game's files change,** `ends_first` closes its search, and the work waits on its own thread until every
  program given up on that game has ended.
- **An install goes on** when its page is left. Nothing is started after it.
- **The first games' own ways** stay behind one function the launcher gives, `FinderEvents::here`: what it knows of their
  files before their program searches. `make_room` says whether other work of the player's gives way: today's screens
  always let it, a page gets `busy`.

**A game's `--status` since step 4 (BT-211):** always asked on a thread, one ask a game, its answer taken on the main
thread. An ask belongs to the copy it was begun for: an install, an update (in place too), a removal, a link, the data
folder's move or a run of the game lets go of it and asks again, so a late answer never counts for another copy. The
last answer stays on screen meanwhile unless the copy is another one. Before work changes a copy's files that game's ask
is stopped by the handle of the program the launcher started, 6 s at most; if it won't end, the work says so and does
not start, and no ask begins until the work is done.

**The start still waits for the games before its first frame,** 10 s at most, as before: the RmlUi screens are drawn
once with every game's lines. This changes with the web pages (BT-187): they show themselves first and fill in.

**Still asked on the main thread:** the status read before RETRY fetches a game's original files, the one FIND asks
of an older game before its search, the one an UPDATE or UNINSTALL needs of a copy linked or put in moments before, the one
asked of a new copy when an older one is moved into the game's folder at a start, and identifying a linked program whose
file carries no version (steps 8 to 10).

Quitting keeps today's rule: network asks are stopped, not waited for.

### 1.4 Testing without a window

Two test programs in the kit: `rekit_launcher_core_tests` for each part, and since step 14 `rekit_launcher_app_tests`
(`launcher/tests/app`), with a small family of its own, for every action by name. It links the app library alone. The names
come from the interface's own table, so one added there without an answer here fails a test. The launcher's tests all live in the hub now, though its
code is here. Each test gets a scratch folder, stand-in games (small programs that answer `--status` and `--setup`, as
the hub's tests have), `file://` addresses, a clock it moves and a list of answers. It calls an action by name, ticks
until quiet, and compares the state as JSON. The terminal's `--json` prints the same shapes, so the finished program can
be checked the same way.

The hub's tests stay the guard for every step. They drive the real program through its check variables and read its log
lines, so **the log lines are part of what a step must not change.**

### 1.5 What still assumes BattleTech

BT-177 and BT-178 own these. BT-177's are done: gone, from family.json, or only in a family with the older games
(`kMw3At` and the rest are -1 in another). `launcher/tests/one_family` builds and runs a family without them.

| What | Where | Story |
|---|---|---|
| The first three games read by place, with no check they exist | `kMw3At`, `kPmAt`, `kMw1At`, `known_games()`; `open_files`, `can_open_files`, `start_game`, `start_pm`, `run_mw1_remake`, `mw1_needs`, launcher_main's hand-off and its `o.bins[kMw3At]` | BT-177 (1) |
| The kit isn't told the family | `rekit::use_family` never called | BT-177 (2) |
| BattleTech's and MicroProse's folders | sdl_games.cpp, launcher_pick_start.cpp | BT-177 (3) |
| The user folder's names | `own::usual_folder`, `pm_usual`, `record_folder`, "MechWarrior 3 Data" | BT-177 (4) |
| Words: pilots, mw3.log, Vulkan's help, the error box, `kFindWords`, `kFindWordsPm`, `own::game_words`, Mech3.exe, "Downloading MechWarrior 3 Rebuild", what a disc adds, the legal line in launcher.rml | launcher.cpp, launcher_own.cpp, vulkan_check.cpp | BT-177 (5) |
| The counts switch shown with nowhere to send | settings_list.cpp | BT-177 (6) |
| Fixed names left: MW3_LAUNCHER_WATCHES (MechWarrior 3 reads it), MW3_RESTARTED_FROM (MechWarrior 3's own restart sets it), "mw3:" before log lines | several | BT-178; the others are done (BT-177, BT-227) |
| Only games 0 and 1 have files the launcher copied itself, a data folder that moves, and no `--status` when old | `own_files`, `files_pm_`, `older_game` | not listed: add to BT-177's hook |
| "on GitHub" in a game page's words | `layout` | not listed; a family may publish elsewhere. The words go to the page |

## 2. The steps

BT-174, BT-175 and BT-176, which touch the same functions, are in main. **Steps 1 and 2 (BT-194, BT-195) start at
once,** whatever is decided about web pages (the owner). Step 3 and on wait for that decision and for BT-177 (8 points
already on it). BT-178 can come at any time.

Every step moves code behind today's RmlUi screens and is released, or not, like any other change. In all of them:
`layout()`, `model()` and `activate()` shrink; the screens' pictures stay the same byte for byte (tools/launcher/shots.sh
in the hub); log lines stay.

"Guard" names the hub's tests that already cover the part, without their `sdl_program_launcher_` start.

| No. | What moves | Guard | Risk | Points |
|---|---|---|---|---|
| 1 | **Dead code out (BT-194).** `setup_only`, `pm`, `choose_again`, `kPatch`, `kGameBack`, `kGameRemove`, `movies_to_convert`, question 5. The check variables' presses (in `run()` and spread around) go into a file of their own | All pictures; the launcher tests that reach what moved | Low. A check that quietly used one | 3 |
| 2 | **The state, written out (BT-195).** The interface's types, `Launcher` fills them each time something changes, a JSON writer, a check variable that saves it. Nothing reads it yet but tests. The table of sentences starts here; each later step moves its own into it. Codes for sentences not moved yet are left out | New: the state beside what each screen shows, for every picture | Low; finds the interface's mistakes early | 5 |
| 3 | **Small parts (BT-210):** Kept (settings, notes seen, the store) and Counts. The clock | settings_gear_panel, whats_new_*, sends_its_report, counts_updates, `launcher_settings_*` | Low | 3 |
| 4 | **Games.** What is installed and what each game says, with asks through the inbox. No fixed number of games | family_cards, page_lists_its_game_files, never_plays_an_unread_status, sees_a_game_removed_while_open, asks_together, says_an_unknown_status_is_not_older | Medium: many functions read these arrays | 5 |
| 5 | **Catalog and newest versions** | takes_a_fetched_catalog, takes_only_a_signed_catalog, takes_a_catalog_while_open, rechecks_while_open, checks_for_updates | Medium: signed data. The reader and its checks don't change | 3 |
| 6 | **Questions.** `confirm_go_`'s numbers become named questions with choices, `quit` (BT-196) among them; the confirm screen draws any of them. `ask_where` | downloads_go_where_asked, installs_what_a_game_needs, says_what_vulkan_needs, page_after_an_uninstall | Low | 3 |
| 7 | **Jobs (BT-212).** `Work` becomes a job with an id; each branch of `finish_work` becomes that job's own end (2.1). Still one at a time, on the same work screen; the lines come with step 9 | shows_one_bar_for_a_download, `launcher_job_*`, quits_without_waiting_on_the_network | High: everything ends in `finish_work`, and the order it sets things in matters | 5 |
| 8 | **Install, update, uninstall, from a file, link (BT-213)** as actions with jobs; what step 9 moves is reached through named events | installs_*, asks_its_own_copy_to_*, asks_a_linked_copy_to_update, moves_its_copies_into_the_game_folder, `sdl_games_*` | High: the player's files. BT-174's code in sdl_games is called, not changed | 5 |
| 9 | **Needed games, original files, UPDATE ALL and background updates (BT-213)** as groups in the two lines, behind step 8's events | installs_what_a_game_needs, fetches_missing_original_files, updates_all, updates_games_in_the_background, uninstall_stops_a_background_update | High: the most timing. BT-175's rules are the test | 5 |
| 10 | **Finder (BT-214):** search, copies, picks, adding from a disc | launcher_game_files_screens_go_in_their_order, sets_a_kit_game_up, gets_a_games_original_files, says_the_picker_is_opening | Medium | 5 |
| 11 | **Runs (BT-214):** play, configure, watching and how a game ended; `last_played` | starts_mw3_as_its_own_program, stays_when_the_game_fails_or_is_slow, says_why_*, waits_for_the_game_in_an_appimage, tells_a_game_its_update, `launcher_configure_*` | Medium: the Linux package's mount | 3 |
| 12 | **The launcher's own update and the data folder's move (BT-214).** The old update screen went (`kUpdateScreen`, `kSelfUpdate`, `kUpdateNotNow`, `show_update`, the "update" shot): no player reached it; an own update that fails outside UPDATE ALL's box ends on the main screen | `sdl_update_*`, updates_all | Medium: a broken own update strands players. sdl_update isn't changed | 3 |
| 13 | **Controllers,** and A and B by their printed letter, with the kit's setup screen and in-game menu | `launcher_controllers_page_*`, `launcher_pad_*`. New: a virtual controller with a Switch Pro's numbers | Low; players with a Nintendo controller must be told in the release notes | 3 |
| 14 | **The core stands alone (BT-215).** `launcher/src/app`, a library that links no RmlUi, actions by name, the windowless test program with a test for every action; launcher.cpp is only the RmlUi screens. Today's screens still press buttons (`activate()`); one table (`button_of`) says which button each question's choice is, for both | The new tests, all pictures | Medium: whatever still reaches across shows here, as link errors | 5 |
| 15 | **Locks (BT-215),** and an open launcher seeing what another changed: `core/locks.h`; what each is for, and what they can't see, in plan-launcher-pages.md 2.12 | New: `launcher_core_locks_*` with another launcher as a process of its own, killed while it holds a lock; `app_another_launcher`, `app_a_game_outlives_its_launcher`, `app_settings_while_another_launcher_saves` | Medium: on Windows and network folders | 3 |
| | **Together** | | | **59** |

This is more than twice BT-185's 21. That number took the logic for one move. It is a dozen parts that
today reach into each other in one class, and the safe way is one at a time. No single step is big.

**What can start when**
- After 2, the pages can be written against real data (the example page, BT-187's looks).
- After 9, a web main screen can be tried on the real core.
- After 14, BT-186's window and BT-187's pages. After 15, the terminal (BT-192).

**If web pages are dropped,** steps 1 and 4 to 9 are still worth doing: they end the blocking and the "one thing at a
time" screen. With 10, 11, 14 and 15 they give the terminal commands. Step 2's JSON shrinks to what the terminal prints.

**Beside the steps,** each its own small story when wanted: system, year, `look`, links and banner items in
the catalog (5); a player's single file used where it is, `in_place` in a status (2, in the kit; retro-re needs it);
repair (3); a game's settings as a list, a new part of the games' contract (8, needs each game's next release). The
printed letters of step 13 can go into any release before it. Opening a game's folder and removing a page's four-copies
limit come free with 10 and 14.

**The RmlUi screens go** when BattleTech's pages have replaced them, not before.

### 2.1 What follows each job

The list step 7 started from (`finish_work`, one function until then), with where each step is now. In the order they
stood in; "held by" names the test that fails without the step, tried by breaking each (hub names without
`sdl_program_launcher_` or `launcher_`, the made-up family's without `one_family_launcher_`). The ones marked * were
written for this, on the code as it was before step 7, and pass on both sides of it.

**Since step 7** (`core/jobs.h`): `Jobs` holds the job under way, one still. Each is given its end where it starts
(`Job::end`), with all that end needs: the game, the folder picked for it, what is to be counted, the answer it waits
for. So an end reads nothing that another job may have changed. `Jobs::finish` gives the job's game back to be asked,
asks the one it changed (`Job::changed`) and waits for the answer; then 1 to 3, and the job's own end. The run loop calls
it, and QUIT AND STOP when the work ended as it was pressed. CANCEL once a job is done keeps what it did, and its end
starts no game after it (`Ended::alone`).

| No. | Step | Held by |
|---|---|---|
| 1 | The result copied, the thread joined (1 to 3: `Jobs::run_end`) | everything |
| 2 | The press's bar: the work's parts marked done | shows_one_bar_for_a_download |
| 3 | The job gone, the log line. Before all that follows, because each thing that starts work refuses while there is some, and an end may start the next | installs_what_a_game_needs, `launcher_core_jobs_an_end_may_begin_the_next` |
| 4 | Old data removed: the words, back to the games | moves_the_data_folder_and_goes_on_there * |
| 5 | Data moved (`moved`): this run goes on in the new folder. Pirate's Moon: `pm_install=` follows, its data folder. MechWarrior 3: its install, MechWarrior 1's, the data folder and the games' `--write-dir`. Then the status asked again, and KEEP or REMOVE. Failed: said on the data screen, nothing changed | moves_the_data_folder_and_goes_on_there *, a_data_move_stopped_changes_nothing * (the copying itself: the kit's `data_folder_*`) |
| 6 | A kit game's look: in use as it is, or the question; nothing found opens the picker | sets_a_kit_game_up |
| 7 | A kit game's files in (`kit_ready`): back to its page, or on to the game it was for. Failed: said on the find screen | sets_a_kit_game_up, page_lists_its_game_files, sets_its_game_up_and_plays_it |
| 8 | Uninstalled: `install=` or `pm_install=` emptied, only if the game files went too and all went well; then the game looked for again (after the emptying); its page | page_after_an_uninstall; the settings: uninstall_forgets_only_the_files_it_removed * |
| 9 | Original files (`got_original`): the main screen; failed: kept on the card with why, CANCEL ends the waiting downloads; in: where they came from is noted, MechWarrior 3's and Pirate's Moon's put in use; then the next waiting download | gets_a_games_original_files, fetches_missing_original_files, installs_what_a_game_needs. The note and the two games' own way: nothing |
| 10a | Game installed or updated (`Installs::ended`): words, main screen, the catalog asked for again | work_on_a_game_ends_in_its_order |
| 10b | Counted: only when it went well, by what its start noted | counts_updates, updates_all (one that failed isn't) |
| 10c | Failed: the folder picked for it forgotten (its job took it with it, so the next DOWNLOAD asks) | asks_for_the_download_after_a_file_that_failed |
| 10d | The game updated itself: looked for again, the next one, and no more | asks_a_linked_copy_to_update_itself, asks_its_own_copy_to_update_itself |
| 10e | Whether it is a first install, worked out before 10f makes it look installed | gets_a_games_original_files |
| 10f | `game_installed`: the picked folder kept (`games_<key>=`), the record read, an older copy's move told, asked again | downloads_go_where_asked, moves_its_copies_into_the_game_folder. A file installed from the settings forgets the folder kept before: nothing |
| 10g | From a file: counted now, its game and version known only since 10f | counts_updates |
| 10h | First install: its original files next, before the waiting downloads; else the next one (`after_game_work`: UPDATE ALL's row, or the queue, emptied after a failure) | gets_a_games_original_files, installs_what_a_game_needs, updates_all |
| 11 | A file checked (`file_checked`): matches, installed; doesn't, refused; no sums, asked | counts_updates, downloads_go_where_asked, asks_before_a_file_it_cannot_check * |
| 12 | The launcher's update: the note for the new one written before it is started; UPDATE ALL's row or the main screen; the new one started, this one done | takes_a_catalog_while_open, updates_all, its_own_update_canceled *, its_own_update_fails_on_the_main_screen, `sdl_update_*` |
| 13 | Movies converted: on to what waited for them | launcher_game_files_screens_go_in_their_order * |
| 14 | Added from the disc (`disc_added`): words, notes read again, NO MUSIC, the new movies converted, then back | launcher_game_files_screens_go_in_their_order * |
| 15 | MechWarrior 3's or Pirate's Moon's look: in use as it is, or the question | the question: puts_the_players_own_copy_in_use * |
| 16 | Their own files installed (`served_installed`): `install=` or `pm_install=` saved before the copies are looked for, then in use | puts_the_players_own_copy_in_use * |

**Several at once since step 9 (BT-213):**
- **Two lines.** `core::Jobs` runs one job for the player and one in the background (`Job::kBackground`), which neither
  shows on the bar nor hears CANCEL. The launcher's own quiet download has a line to itself since step 12
  (`Job::kOwnDownload`): in the background's it would wait behind a game's update that waits for its game to close.
- **One press, one group.** `core::GroupRun` begins a group's jobs one after another: UPDATE ALL's games and the launcher
  (`kEach`: a failure stops none), or a game's needs and the game (`kNeeded`: a failure leaves out the rest). A new
  game's original files belong to its own turn; if only they fail, the group goes on. The states are
  plan-launcher-pages.md's (2.6). The launcher keeps the words and the box.
- **A background update** (`Installs::update_by_itself`) downloads at once, then asks for its game (`Job::wait_to_put`).
  It gets it (`Jobs::give`) when the game is closed, no PLAY waits for it and the player's job isn't on it. From then to
  its end nothing stops it half way.
- **Taken over** (`Jobs::take`) by an uninstall or a picked file, it is told to stop, and that work waits for it
  (`end_first`). It may have gone in all the same, so its end runs after the other's, however that went: the game is
  looked at again, and counted.

**The folder marks** (`expect_claim`, `keep_claim`, `undo_claim`) are not in the ends but on the job's thread, at
the end of each: leaves_a_stopped_installs_folder_as_it_was (a game's release, a kit game's own copy),
leaves_the_folder_of_stopped_game_files_as_it_was * (9), puts_the_players_own_copy_in_use * (16).

**Still read at an end from outside its job:** the screen it goes back to and what that screen is for (`disc_back_`,
`from_files_`, `original_auto_`, and `files_pm_` in 15). They belong to the one work screen.

**Closing.** Work still going when the run loop ends is told to stop and waited for (`Jobs::close`). If it went well
all the same, its end runs up to where it would show, ask or start something: 5, 8, 9, 10f, 12 and 16 keep what they
write. The count (10b, 10g) is left out: it would hold the quit up for the network, and nothing keeps one for the next
start. Held by closing_keeps_an_install_that_ended_well and `launcher_core_jobs_closing_keeps_only_what_ended_well`. Until this change such an end was skipped: a game installed in a
folder of the player's picking was "Not installed" at the next start, and mw3.cfg didn't name the files just copied in.

## 3. Decided, and open

**Decided by the owner (2026-12-23):**
- Questions are dialog boxes the base draws, in a default style each launcher can change with its own stylesheet
  (plan-launcher-pages.md, 2.4).
- Quitting during an install or update the player started asks first. It goes into today's launcher (BT-196).
- Steps 1 and 2 start before the decision on web pages.

**Open for the owner:** nothing in this design. Web pages themselves are his decision after the prototype (BT-182).

## 4. What I'm not sure of

- **A file dropped on the window, and the second view for questions:** both work (BT-186, launcher-window.md). In a real
  window that is tried on Linux only; Windows and the Mac have it in hidden runs.
- **The check that a stylesheet hides nothing** should catch the real mistakes, but it is a new idea and not tried.
- **Full screen on the Mac** (Game Mode slows the file window) and **`prefers-reduced-motion` on Linux**: to try with the
  prototype or BT-186.
- **Windows and the terminal.** The launcher is a window program, so the command prompt doesn't wait for it and its
  output arrives after the next prompt. A tiny second program beside it may be needed there. BT-192 has to settle it.
- **Locks on network folders** (a data folder on a shared drive) may not hold. No worse than today, which has none: where
  the system says so, the log does too.
- **What still waits for a program on the launcher's thread:** the start, for the games' statuses, before the first frame
  (at most 10 seconds, a second as a rule), and for an older copy's move a stop left half done (at most 26). BT-187 decides
  whether the window opens before that. Today's screens also wait after an install and in GAME FILES (10); by name nothing
  does.
- **Steps 8 and 9** are the ones most likely to grow: the order in 2.1 has to hold with two jobs at once.
