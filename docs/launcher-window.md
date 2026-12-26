# The launcher's web-page window (BT-186)

The launcher's screens as web pages: a window with Chromium in it (CEF, one version for all systems), which
shows the launcher's own pages, or a newer package of them, and nothing else. What a page gets and may ask is in
plan-launcher-pages.md; the launcher's side is `launcher/src/window/window.h`. The launcher itself never links Chromium.

## The parts

| Part | Windows, Linux | Mac |
|---|---|---|
| The launcher's side (`rekit_window`) | links no Chromium | the same |
| The window | `launcher-window`, a program of its own in `chromium-<version>/`, with Chromium's files | `launcher-window.dylib`, loaded into the launcher when it opens a window |
| Between them | lines of text through pipes (Windows) or a pair of sockets (Linux) | the same lines, by a call |

Windows needs a program of its own: Chromium's sandbox works only in a process begun by CEF's starter program
(`bootstrap.exe`, here under the window's name). Linux does the same, so the launcher needs none of Chromium's libraries.
On the Mac the Dock icon, the menu and the window have to be one app's, so it is a library there.
Chromium's other processes run from helper apps in the app's `Contents/Frameworks`: "`<program>` Helper", and "(Renderer)" for a
page's process. "(GPU)" is for a graphics process that may draw 3D by the processor (Chromium's `CHILD_GPU`); ours can't, so it
runs from the plain one. Chromium finds them by the program's own name, so `mac/in_app.sh` makes them for
each app, and `browser_subprocess_path` stays empty: with a path there, every process runs from that one helper. A signed app
needs the right one, as only "(Renderer)" may make code (`allow-jit`) and a page's process ends at once without it.
`tools/window/start_mac.py` starts a signed app before it is notarized and stops the build if that is wrong.

The folder is named after Chromium's version, so an update can put a new one beside the old one. On Linux the window finds
its libraries in its own folder and the system's, never in the folder the launcher was started in.

## The launcher's loop

```cpp
Window window(handlers);
window.open(options);
window.state("games", json);  // every part once
window.begin();               // now the page is opened, with all of them in it
for (;;) { window.wait(ms); window.tick(); /* its own work */ }
```

- **Handlers are called inside `tick()` alone**, on the thread that calls it.
- **A crash's handlers stay the launcher's.** On the Mac Chromium is in the launcher's process and would put its own in their
  place; it is told not to (`disable_signal_handlers`).
- **What wakes it:** `wait()` sleeps until the window says something, another thread calls `wake()` (a job that has
  finished, an answer from the network), or the time is over. Nothing looks again and again. A quiet launcher's loop
  turns once in three seconds of `wait(3000)`.
- **On the Mac** Chromium's own work is done inside `wait()`. Chromium says when it has some, and a timer does it, also
  while a menu is open or the window is being sized. It doesn't always say when it stops with work left over, so the
  timer also comes 30 times a second (once a second while the page is away): about 1% of one processor when nothing moves.

## The lines

`<what> <name> <JSON>` and a newline. A newline is never inside one.

| To the window | |
|---|---|
| `hello 1 {...}` | the first: the lines' version, the pages in order, the folder to write in, the title |
| `state <part> <JSON>` | one part of `launcher.state`, whole |
| `picture <name> "<file>"` | served as `launcher://art/<name>` |
| `begin` | every part has been given: open the page |
| `answer <id> <JSON>`, `event <name> <JSON>` | to the page |
| `ask <n> <question>`, `unask <n>` | a question over the page; taken back |
| `input <name> <again>` | the controller: `up`, `down`, `left`, `right`, `press`, `back`, `tab_left`, `tab_right`, `more`, `extra`, `scroll_up`, `scroll_down`; `again`: it is held |
| `keys <true or false>` | the keyboard is being set up: its keys go to the launcher, not to the page |
| `rest <true or false>` | a game runs |
| `front`, `close` | |
| `let <process>` | a program the launcher started may come to the front over the window (Windows) |

| To the launcher | |
|---|---|
| `hello 1 <words>` | it runs |
| `action <id> <name> <JSON>` | the page asks |
| `error <words>` | the page's mistake, or what it was refused |
| `answered <n> <choice>` | the question's answer; no choice: it couldn't be shown |
| `dropped <JSON>`, `front <true or false>`, `close` | the player |
| `using <keys or mouse>` | what was touched last, when it changes |
| `key <code> <down or up>` | while the keyboard is being set up: `KeyboardEvent.code`; every down has its up |
| `handle <number>` | the system's own handle of the window, for a file window to be over |
| `drawn` | the page has drawn for the first time, and the window shows it |
| `up <n>` | `Options.pages`' n-th came up |
| `passed <n> <code> <words>` | it didn't, and the next is tried |
| `failed <code> <words>` | it can't go on |
| `checked <words>` | only with `Options.check`: the question can be read (no words), or what is wrong with it |
| `log <words>` | |

A test build has `test` both ways (`cef/test_tool.h`). A package must be built with `REKIT_WINDOW_TEST=OFF`, which leaves it out.

**Limits:**

| What | Limit | Past it |
|---|---|---|
| A line to the window | 8 MB | the window ends |
| A line to the launcher | 160 KB | `failed protocol` |
| Lines waiting to be taken | 2000 a side | `failed stuck` or `failed protocol`; the launcher never waits for the window |
| Lines in one `tick()` | 2000 | the rest at the next |
| Half a line | waits for its rest | nothing, when the link ends there |
| What a page sends with an action | 128 KB | answered `bad_input` |
| Actions without an answer | 64 | answered `too_many` |
| Actions a second | 200 | answered `too_many` |
| A page's errors, and what it writes to the console | 100 of each in 5 seconds | counted, and the log says how many more |
| The window's first answer | 20 seconds | `failed no_answer` |

- A part of the state that is still waiting is replaced by a newer one: 20,000 changes in a row arrive as the last one.
- What an action changed reaches the page before its answer.
- **Every action gets one answer.** `Handlers.action` gets an `Answer` with it, and the first `give()` counts. When the last
  copy goes without one, the page is told `failed`: an action that was forgotten can't leave it waiting. It may be given or
  dropped on any thread, and goes out in `tick()`. It belongs to its window: once that is closed nothing is sent, also when
  another has been opened. A handler that returns false has no such action, and the page gets `unknown_action`. An answer
  the page's script can't read is `failed` too.
- Each piece of the state is numbered. A page that misses one asks for everything again.
- An answer to a page that is gone (loaded again meanwhile) is dropped, and the log says so.
- A window that failed is ended at once. One that is well gets 3 seconds to close.

`failed` is one of: `missing` (a file of it isn't there), `libraries` (Linux: the system lacks the ones in its words, by
name), `version`, `no_answer`, `ended`, `sandbox`, `start`, `pages`
(no `page.json`, one that can't be read, or for another interface), `graphics`, `last_time` (both below), `protocol`, `stuck`.

## Which pages

`Options.pages` is a list, best first: packages (a zip and the sum of its bytes) and, last, the launcher's own folder. Which
ones may be used is the launcher's to say (plan-launcher-pages.md, 3.3); the window knows no key.

- **A package is read once,** its sum taken of those very bytes, and its files are served from memory. The file can be
  removed or changed while the window is open. What a page can't do is the same for both.
- **Pages have come up** (`up`) when they have drawn, no script or stylesheet was missing or ended in an error until then,
  and something visible can be pressed. The window shows itself only then, so nobody sees pages that don't.
- **If not, they are passed over** (`passed`) and the next are opened in another browser of the same window:

| Code | |
|---|---|
| `damaged` | the file can't be read, or isn't the one with that sum |
| `pages` | `page.json` or what is in the package isn't right, or it is for another interface |
| `error`, `missing` | a script's error, or one written in the page itself, which is never run; a script or stylesheet that isn't there |
| `nothing` | drawn for 3 seconds, and nothing to press |
| `late` | not there after 20 seconds |
| `ended` | its process ended before it came up, or more than three times in a minute later |

- **The last ones are never passed over.** They are shown as soon as they have drawn, and their errors are only said. With
  nothing to press after the whole 20 seconds, or not there by then: `failed pages`.

## What a page can't do

- **Load anything** but its own files (in a folder links are followed: the real file has to be inside) and the pictures
  the launcher named. Refused by the rules sent with each page, again by the window, and below both no name is looked up.
- **Go anywhere**, open a window, save a file, open a file window, show a browser's box, print, use a camera, a controller,
  the clipboard. Each try is an `error` line. A web link is opened by its name with the action `open_link`: the launcher
  looks up the address.
- **Turn words into markup.** Words go in with `textContent`. `innerHTML` and its relatives throw an error in every page.
  Three layers: the rules (trusted types, no policy allowed), Chromium's `setHTML` and `parseHTML` switched off, and
  every other function that makes markup from a text removed before a page's scripts run, by what it is called.
  The test goes through all that this Chromium has, so a new one in a later version shows up there.
- **Keep anything**, but in the launcher's store. Cookies and storage are in memory only.

An action's name and what it takes are checked twice: by the window, and by the launcher (`check_action`), which trusts nothing the window says.

## Questions, over the page

`window.ask(question)` shows one of `launcher_state.h`'s questions, and `Handlers.answered(id, choice)` brings the answer.
What a player and a launcher's stylesheet can expect is in plan-launcher-pages.md, 2.4. How it is kept:

- **It is another browser**, see-through, over the whole window (`cef/over.cc`), in a process of its own, with its own
  pages (`base/ask.html`, `ask.css`, `ask.js`) at an address the launcher's pages can't go to or load from. The page under
  it gets no mouse and no keys, and can't take the keyboard back.
- **The page behind it is a picture** (`Over::take`): in a window Chromium draws nothing through a view over another, only
  in a hidden run. The picture is taken as the question comes and again when the window has a new size, so what the page
  changes meanwhile isn't seen behind it. Until the question has drawn, the same picture lies over it (`View::grow`), so
  that nothing dark flashes. The box for dragged files is there at once, with a plain ground until its picture has come.
- **Every question gets one answer.** The choice named by `back` is given too when the box can't be shown, its process ends,
  it isn't there within 5 seconds, or the window ends. `unask()` takes a question back: then there is no answer.
- **One at a time:** `ask()` is false while another is open.
- **`change_folder`** is the answer of the button beside a question's folder. Pick one, then ask again.
- **The first 0.4 seconds don't count**, nor does a key held since before. If `start_on` names a choice that can't be undone,
  the one named by `back` is picked first instead.
- **The style is tried out before anything is shown**, and looked at again each second and at every new size. Each word has to
  be visible, big enough, inside the box and the window, and on top: the test asks what is at its place, so a box's own
  border, picture or background is no cover. Otherwise the default style is used, and the log says why.
- **Words must also be readable:** at least 3 to 1 against what is behind them, whatever way the colors are written; not turned
  or mirrored; letters and lines not run together. `filter` and `mix-blend-mode` can't be set at all.
- **What a style can break without being caught:** a picture behind the words, or a font that has no letters in it. Of a
  gradient's colors the best one counts.

A question's stylesheet comes with the pages, and can use only their fonts and pictures.

## Mouse, keys and controller

What a page is told is in plan-launcher-pages.md, 2.5 and 2.7. Keys are the page's, read by `base/page.js`. A controller is
read by the launcher: `sdlfe::PadInput` (`launcher/src/frontend/sdl/pad_input.h`) turns SDL's events into `Window::input`'s
words, A and B by the kit's `pad_press()`, with the repeat the launcher always had. An open question gets them, and the page
doesn't. `listen(false)` while a game starts, a file window is open or the window isn't in front.

`window.keys(true)` while a game's keyboard is set up: each key goes to `Handlers.key` by its place on the keyboard
(`KeyboardEvent.code`), without repeats, and the page hears of none. `base/page.js` takes them before any script of the page
could. Alt+F4, and Cmd with a key on the Mac, stay the system's. A key held while the window leaves the front, a question
opens, the page ends or `keys(false)` comes goes up by itself.
Print Screen (Windows says only that it went up) and the Mac's Caps Lock are down and up at once, and on the Mac every key goes
up when Cmd does, as the system says no more of them. A key that was down before `keys(true)` isn't one of these. While a
page loads again it has its keys for a moment.

## While a game runs

`window.rest(true)`: the page is closed and its last picture stays in the window. It comes back, with all that changed
meanwhile, when the window comes to the front, is pressed, or gets a controller's press (which does nothing else) or a
question. That takes 0.1 to 0.2 seconds. After a look it goes again 5 seconds after the player has left the window, and
under a question only when that is answered and the window left. `rest(false)` when the game has ended.

Measured with a page that never keeps still, all of Chromium's processes together, on the Mac with the launcher's own:

| | Shown | Window only hidden | Page closed, picture kept |
|---|---|---|---|
| Mac (no visible window) | 173 MB, 24% of one processor | 166 MB, 1% | 117 MB, 1% |
| Windows (no visible window) | 94 MB, 37% | 94 MB, 1% | 65 MB, 2% |
| Linux (a real window) | 379 MB, 29% | 376 MB, 0% | 329 MB, 0% |

The systems count memory differently, so compare along a row: the Mac's footprint, Windows' private bytes, Linux' share of
all that is mapped. Below 3% the processor time is the measuring's own noise. All were drawn without a graphics card: that
costs more processor time than with one, and the memory a card's driver takes isn't in it.

The whole launcher beside the one that draws its own screens (`frontend/sdl/launcher.cpp`), each in a real window with the
graphics card, all processes together, on busy machines:

| | Up after the start | Main screen | A game runs |
|---|---|---|---|
| Mac, own screens | 0.2 to 0.6 s | 100 MB | 100 MB |
| Mac, pages | 1.5 to 5.4 s | 237 MB | 201 MB |
| Windows, own screens | 0.2 to 0.9 s | 18 MB | 18 MB |
| Windows, pages | 1.4 to 1.8 s | 112 MB | 99 MB |

While a game runs both use about 2% of one processor or less. The memory a graphics card's driver takes isn't in it. On
the Mac the graphics process holds up to 70 MB more for some seconds after the page has come back.

What stays is Chromium itself. Only ending the window's program gives that back; on the Mac there is none to end.

A page behind another program's window is slowed down by Chromium on Windows and the Mac, as in a browser. Slice 3 had
switched that off for the questions' sake (`disable-backgrounding-occluded-windows`). It is on again: Chromium stops
drawing a page that is covered whole, so the box over it leaves one line of pixels at the bottom free.

## When the graphics process can't run

Chromium starts it again when it fails, first with the graphics card, then without. After the last try it ends the program
it is in: on the Mac that is the launcher. So the window counts the tries (`GraphicsTries` in lines.h) and gives up before
the last: `failed graphics`. On the Mac Chromium is then left as it is, its work stopped, and the launcher goes on. A new
window needs a new start of the launcher.

Should the launcher end with its window all the same, a file says so: `window-opening` in `Options.data`, there from
`open()` until the page has drawn. Found at the next start, `open()` is refused once with `failed last_time`. Not when a
package was being opened: then the file says so, and the launcher passes that package over itself.

For both, and any other `failed`, `sdlfe::window_failed` and `ask_plainly` (`launcher/src/frontend/sdl/plain_box.h`) ask in
the system's own box: UPDATE, TRY AGAIN or QUIT. It needs no Chromium, so an update can put it right.

In the launcher (`page_launcher.cpp`, `without_window`), the rest of it goes on meanwhile: what is being installed, a game that
runs. UPDATE asks for the newest version and puts it in as the button on the page does, with a small window of SDL's own that
says how far it is; what goes wrong is said in the box, which comes again. TRY AGAIN opens the window anew; on the Mac, where
Chromium starts once in a process, the launcher starts anew. While Windows shuts down there is no box: it ends Chromium first.
A question of the launcher's own (a quit that would stop an install) is asked in the box too.

A page that hangs is ended after Chromium's 15 seconds with a key or click unanswered, and loaded again.

## Dropped files

With `Options.drop_words` set, a file dragged over the window brings up a box with those words and the files' names. Let go
there, `Handlers.dropped` has the paths. The page is told nothing at any time. Taken away, or gone before the box was
there, the box closes. While a question is open nothing can be dropped.

## Chromium's sandbox

- **Windows and Mac:** always on. Where it can't start, the window doesn't open: `failed sandbox`.
- **Linux:** the window first tries for itself whether the system allows what the sandbox needs (`cef/sandbox_linux.cc`).
  If so it is on. If not, Chromium runs without it, and the log has the reason. The player isn't asked. The check is made
  at every start, so a system that is changed later gets the sandbox by itself.

Ubuntu 23.10 and later refuse it to programs they don't know. For the guide:

> **Optional, on Ubuntu:** the launcher works without this. Chromium, which draws its window, can put each page in a
> sandbox, but Ubuntu only allows that for programs it has been told about. To allow it, run this once and start the
> launcher again:
>
> ```
> sudo tee /etc/apparmor.d/launcher-window >/dev/null <<'END'
> abi <abi/4.0>,
> include <tunables/global>
> profile launcher-window /**/chromium-*/launcher-window flags=(unconfined) {
>   userns,
> }
> END
> sudo apparmor_parser -r /etc/apparmor.d/launcher-window
> ```

The profile's form was tried on Ubuntu 24.04 with the prototype, also inside an AppImage. With this path it still has to be.

## A package's Chromium

A launcher's package has the files the target `rekit_window_files` lays out, built with `REKIT_WINDOW_TEST=OFF`, and CEF's
`LICENSE.txt` and `CREDITS.html`. `tools/window/chromium-files.txt` names each of Chromium's own files with its SHA-256,
for each system. `tools/window/chromium.py` is the one place that says a file is Chromium's.

Chromium's library has web addresses in it that look like a folder of a build computer (`/home/...`), so a package's check
for local paths has to let it through. **It does so by the file's sum, never by its name or its folder:**

| Sum | Checked against | When | Where |
|---|---|---|---|
| Each file as CEF built it | `chromium-files.txt` | before anything is built, and again as it is packed | `chromium.py cef`, `packed` |
| `launcher-window.exe` | the same file's `bootstrap.exe`: CEF's starter under the window's name | as it is packed | `packed` |
| Linux's `libcef.so`, which the build strips | CEF's own, checked, stripped again there and then | as it is packed | `packed` |
| The Mac's framework, which we sign | before it is signed as every other file; after, the sums taken as it was signed | `packed`, then `sign` | `chromium.py` |
| The kept signed framework | its `SHA256SUMS`, its `FROM` (the sums it was made from) and its signature | each time it is taken | `sign` |

`packed` and `sign` write the sums that passed into a list. The launcher's own check for local paths is given that list,
and searches those files only for the builder's name. `launcher-window` and its library are ours: they are never in the
list, and are checked in full. A file with no sum in `chromium-files.txt` stops the package. **A new
Chromium's sums are written by `new_chromium.py take`** (new-chromium.md): don't widen the check.

**One signed framework for each Chromium (Mac).** Each signing gives other bytes, because the time is in it. A small update
is only possible when the next version has the same framework, so the first one signed is kept, by Chromium's version and
kind of Mac (`sign --kept <folder>`), and every later package takes that copy. The folder must outlive any checkout. When it
is lost, the package is still right, but its update is a whole download for every player on a Mac. When a copy isn't what was signed, the
package is refused: put it back from a backup.

## A small update

Chromium is about nine tenths of a launcher's package and changes rarely. So a release has a small package beside each whole
one: all of it but Chromium's own files. A launcher that has the same Chromium downloads that, and makes the whole one with
its own copy of Chromium. The player sees one download, with its real size. `tools/window/small_update.py` makes the small
packages and `launcher/src/frontend/sdl/small_update.h` takes them.

The signed catalog names the small file in the whole file's entry:
`"small": {"name", "keeps", "whole"}`. A launcher that doesn't know the field takes the whole file.

`chromium-files.txt` in every package lists Chromium's files with their sums (`<sha256>  <path>` lines; for an AppImage one
line with the length instead of the path). It is written from `chromium.py`'s list, so only files that passed there are in it.

| Sum | Checked against | When |
|---|---|---|
| `keeps`: this copy's `chromium-files.txt` | the signed catalog | before a small package is thought of at all |
| Each of this copy's Chromium files | its `chromium-files.txt`; any other file in Chromium's folder also ends it | before the download |
| The small file | the signed catalog, as every download | after the download |
| `whole`: every file of the finished launcher, as a list of sums | the signed catalog | after the two are joined, before anything is put in place |
| An AppImage: the joined file's own sum | the signed catalog's sum of the whole file | the same |
| The Mac's app, besides `whole` | its signature (`codesign --verify --deep --strict`) | the same |
| A Setup: Chromium's files where it installs | the `chromium-files.txt` inside that Setup | as it starts to install |

**The list in a small package is never what a join is measured by:** `keeps` and `whole` come from the signed catalog alone.

- **Anything wrong with any of it:** the whole package follows in the same try, and for the rest of that start. The log says why.
- **A small Setup that refuses what the launcher found right** (it may run as another user, or a file changed since) can't
  come round again: `launcher-update-small.txt` notes the release and the copy it was started for. A launcher still older than
  that release takes the whole Setup from then on, after an update by itself and after UPDATE.
- **Stopped at any moment:** the join is made in the update's temporary folder, and the running copy is only read. What is
  put in place then goes the way a whole download does (staging, its marks and its way back).
- **What each system joins.** Portable copy: Chromium's files stay where they are, untouched, and the others are replaced.
  Setup: the same, by a Setup that refuses, with nothing changed, when Chromium isn't as it should be. Mac: the framework is
  cloned into the new app, which keeps its signature and its ticket. AppImage: Chromium's files are the first run of bytes
  in its squashfs (sorted first, no fragments), cut out of the old file and put into the new one.
- **The same run of bytes** needs the same `mksquashfs` and compression. Another base for the build changes nothing. When
  either changes, that one update is a whole download.
- **A portable copy's earlier Chromium** is removed once a window of the new launcher has come up: only the files its own
  `chromium-files.txt` names, in a `chromium-<numbers and dots>` folder, never through a link. A player's file in it stays.

Checked: `small_update_*` (`rekit_launcher_app_tests`) and `tools/window/test_small_update.py`; every package build joins its
own two and compares them (`small_update.py check`).

## A package's libraries (Linux)

`libcef.so` needs about thirty libraries of the system, with theirs about eighty. `tools/window/libraries.py` puts copies of
them into the package's `chromium-<version>/libraries/<name>/<name>`, each with its license, but for those that belong to the
system: glibc, X11's own, graphics, sound and the system's services (`LEFT` in it).

At every start `find_libraries` (`window/libraries_linux.h`) asks the system's own loader what is missing. Only that is
taken from the package, so nothing of a system's is ever replaced. What neither has stops the start: `failed libraries`,
with the names. `window_failed` then tells the player which.

## When the launcher is gone

The window ends when its link does, whatever ended the launcher. On Windows a job object ends it as well, with all of
Chromium's processes. Started by hand, the window program says what it is and ends. On Windows it starts the launcher
instead, when that is where a package has it, a folder up.

## Pinned to Windows' taskbar

The open window belongs to `launcher-window.exe`, so "Pin to taskbar" would pin that. The window therefore says what to
pin (`Options.launcher`, `cef/taskbar_win.cc`): the launcher's own program, with its name and icon, and `Options.app_id` as
its ID. The shortcuts a Setup makes have the same ID. `window_taskbar_pins_the_launcher` reads it back from the window; it
runs only where nobody can see that window, as over a remote command.

### Chromium's memory on the Mac

As Chromium's library loads it makes its own memory allocator the program's. It takes the system's out of the list of
allocators and puts it back at the end, and a thread that frees something in between ends the whole program
(`allocator_shim_override_apple_default_zone.h`: "no zone found"). The launcher has threads by then: its log's, the
catalog's, SDL's and macOS's own. Google Chrome registers a stand-in before it has any (`EarlyMallocZoneRegistration`), and
Chromium then takes out the stand-in, never the system's. `link_library_mac.mm` does the same before `main`. It goes by the
stand-in's name, so a new Chromium that calls it something else brings the fault back: `window_opens_beside_busy_threads`
fails then (without the stand-in it failed 137 times of 140). Nothing happens the other way round: the library is never
unloaded, and a restart is a new program.

### Closing on the Mac

There Chromium is in the launcher's own process, and it isn't shut down (`CefShutdown`): once the page is gone it gets no
more turns, its processes are ended, and its threads go with the program. Shutting it down waits up to ten seconds for a
process of its own to end, and after ten seconds its watchdog (`shutdown_watchdog_mac.cc`) ends the whole program, whatever
the launcher still had to do, such as putting its update in. Nothing of the player's is in Chromium's folder, and a start
after it is as quick. Nothing its threads still say reaches the launcher.

Chromium's processes also have the launcher's output, the pipe of its log. So the log ends when it is told to, not when the
pipe does (`run_log.cpp`). `window_closes_past_a_stuck_process` and `window_log_ends_past_a_child` show both.

## Checking a package before it is published

`check_pages` (`launcher/src/window/check.h`, the library `rekit_window_check`) is the launcher's `--check-pages`
(plan-launcher-pages.md, 3.7), handled before any folder of the player's is found, made or read. It opens a window hidden with `Options.check` and shows each question of
`docs/examples/questions.json`:

- `Window::check` sends the line `check`: `size W H`; `question JSON`, one question shown, looked at and taken away; `next`, the
  same pages opened once more for the second run.
- `Handlers.checked` gets the answer to each question: nothing when it can be read, or what is wrong.
- Inside the window's process, `ask.js` draws the question with its words and then without (`html.wordless`), and says where they
  were. `cef/over.cc` keeps a picture of each, and `words_seen.h` compares the two inside every word's rectangle.
- Without `Options.check` a page and the window know none of it.

The made-up state and questions (`made_up.h`) are the ones `page-picture` shows.
They are inside the launcher, so no folder in them looks like a real computer's (/Users, /Volumes, /home, C:/Users): a
package's check for local paths would stop there.

## A picture of a page

For whoever writes a launcher's pages: `page-picture` shows a page folder in the launcher's own Chromium and saves a picture
of it. The same command on Windows, the Mac and Linux. No window opens, there is no sound, and the graphics card isn't used.

1. **Build it once:** `cmake -B build -DREKIT_WINDOW=ON -DCEF_ROOT=<CEF>`, then `cmake --build build --target page-picture`.
   `build/page-picture/` can be copied whole to another computer of the same system (Windows: one with the Visual C++ runtime).
2. **Take a picture:** `page-picture docs/examples/launcher-page out.png`. The page gets a made-up state with four games.
3. **Give it your own state:** `page-picture --made-up-state > state.json`, change it (plan-launcher-pages.md, 2.2 has every
   field), then `page-picture my-pages out.png --state state.json --size 1920x1080`. The file may hold only the parts you
   change: `{"messages": [...]}`. A part is replaced whole.

| Also | |
|---|---|
| `--art FOLDER` | pictures: `FOLDER/one/cover.png` is `launcher://art/one/cover` |
| `--press more,down,press` | a controller's presses first, to get to another screen |
| `--question FILE.json` | a question over the page (2.4), in your `questions.css` |
| `--wait 2000` | milliseconds before the picture, for what moves; 500 if left out |

It prints the page's errors, its `console.log`, and what it asked the launcher for. Everything it asks is answered "ok" and
nothing is done, but `store_set` changes the store. It ends with 0, with 2 when there is a picture but the page had errors,
and with 1 when there is none. Each picture is 1:1; there is no setting for a screen of higher density yet. Fonts are the
computer's own, so a page without its own font looks a little different on each system. On Windows, Chromium writes a key
of its own to the registry, `HKCU\Software\Chromium`. Lines beginning with `[` are Chromium's own and can be ignored.

## In the launcher

`frontend/sdl/page_launcher.cpp` is the launcher on this window (built with `-DREKIT_WINDOW=ON`): `App` with a window and
no drawing. One thread has them all. It waits in `wait()`, 16 ms at most while a controller is there and the window is in
front, for SDL's events don't end that wait; else as long as `App::idle_ms()` says.

- **One launcher for each data folder** (`frontend/sdl/one_window.h`). The first holds `locks/window.lock`. A second start
  leaves `locks/come-<process>.txt` with the game it was to play, and ends once the first has taken it: that one comes to
  the front, also while a game runs. While the first still ends (`locks/window.txt` says so, after an update above all) the
  second waits up to a minute and then opens. A first that says nothing for 8 seconds: a box says so, with "Try again".
  Commands, checks and update helpers take no part. An AppImage's launcher that only waits for its game to end has given
  the lock back.
- **A game runs:** the page rests from the moment the game is up until the last one has ended, or until the player comes back.
- **File windows** are the system's, over `handle()`: SDL gets it in the properties of a hidden window of its own.
- **Keys for a game's setup:** the page's key codes as SDL names them (`key_names.h`), so the games' files stay as they were.
- **On the Mac** SDL's application object is there before the window's library: the library teaches it the two methods
  Chromium asks for. `<program>_app` lays out a development build as an app, for Chromium runs from nothing else.

### Chromium's own folder

`window-<number>` in the player's cache folder, the number made from the data folder's path: `%LOCALAPPDATA%\<program>`,
`~/Library/Caches/<program>`, `$XDG_CACHE_HOME/<program>` or `~/.cache/<program>`. A portable launcher has it in its own
folder (`data/window`), one with `--write-dir` in there (`window`). It holds caches alone, nothing of the player's; it is
made again at the next start. Who takes it away:

- **Nobody yet, on Windows:** the uninstaller has to remove every `%LOCALAPPDATA%\<program>\window-*`. It must do so before 3.0.0.
- **A data folder that is moved** gets a new one; the old one stays under its old number.
- **Mac and Linux** have no uninstaller: it stays, as other programs' caches do.

### Google Chrome's own list

CEF is built with a part of Google Chrome's that keeps a small list of how Chrome was promoted (RLZ; CEF needs one function
of it for protected video). It opens the list a few seconds after every start, in Chrome's own place, and no switch,
feature or setting turns it off. `--disable-best-effort-tasks` doesn't either: CEF ends that before its loop begins.

| | Without our change | Now |
|---|---|---|
| Mac | Makes `~/Library/Application Support/Google/RLZ` when it isn't there, and writes `RlzStore.plist` back as it was read | The list is in `chromium/list` of the launcher's data folder, and stays empty. Chrome's brand file (`~/Library/Google`, `/Library/Google`) is said not to be there: with a brand, Chromium would also write what it saw and call Google after 90 seconds |
| Windows | Reads one value under `HKCU\Software\Google\Common\Rlz`, and holds the lock Chrome uses for it. It writes nothing there: only a brand makes it, and it looks for one under Chromium's own key, not Chrome's | It can't have the lock, so it doesn't look |
| Linux | Isn't built with it | |

The Mac's change is in `library_mac.mm`, three calls of the system's that answer differently for exactly those paths. The
one of Windows is in `start_win.cc`, one call of `libcef.dll`'s. `window_leaves_chrome_alone` shows both, so a newer
Chromium that goes another way fails it.

**In tests:** what Chromium keeps on the Mac goes to the player's Library whatever `HOME` says. Only `CFFIXED_USER_HOME`
moves it, and a test build's window doesn't start without it.

### The camera and the microphone (the Mac)

About three seconds after a page is there, Chromium asks macOS whether the program may use the microphone and the camera.
It only counts the answers. macOS can take seconds over them, longest for a program it hasn't seen yet or on a busy Mac.
Shutting Chromium down waits for that thread. No page may use either, so `library_mac.mm` answers no at once and macOS isn't
asked. macOS puts the methods of `AVCaptureDevice` in at the class's first use, over any set before, so it is used once
first. `window_asks_for_no_camera` fails when Chromium asks macOS again.

## Open

- **A real graphics driver that fails** hasn't been seen: the test ends the graphics process again and again instead, and
  the order of tries with a card is from one run on the Mac.
- **Never seen yet:** the front and the keyboard going to a real game and back (a window a script starts stays behind), and
  the Ubuntu command on a real Ubuntu. The visible window itself has come up on Windows and on the Mac.

### To try by hand, a few minutes on Windows and on the Mac

1. Open the launcher. The window comes up with its pages, in front. Size it, make it full screen and back.
2. Press a game's PLAY. The game comes to the front. Quit it: the launcher is back in front, on the page it was on.
3. While a game runs, start the launcher again. No second one opens, the first comes to the front.
4. LOCATE on a game's page. The system's file window opens over the launcher's and stays over it. Pick a file; do it again and cancel.
5. Drag a file over the window. A box says to let go there. Let go on a game's files screen: it is looked at. Drag one away again.
6. CONTROLLERS, set up the keyboard: use Print Screen, Caps Lock and, on the Mac, Cmd for a button each. Each is taken once. Hold a
   key: the bar fills and the button is skipped.
7. The same with a controller. Then move through the pages with it, and play a game: the launcher doesn't move meanwhile.
8. Press QUIT while a game is being installed: the question comes. Quit again with nothing going on: it is gone within a second.
   On the Mac also with Cmd+Q and from the Dock.
9. Windows: pin the open launcher from its taskbar button, quit it, and press the pin. The launcher opens, on that same button.

## Tests

`rekit_window_tests` (built with `-DREKIT_WINDOW=ON -DCEF_ROOT=<CEF>`; on the Mac also the target `rekit_window_tests_app`).
Hidden and silent, without the graphics card, each test in a process of its own. `REKIT_TEST=a,b` picks some.
`REKIT_WINDOW_PICTURES=<folder>` saves pictures of the questions.
`window_shown` opens the real window, with a question over it and files dragged from another program, and only on a screen
given to it: `REKIT_WINDOW_TEST_SCREEN=:97`, an Xvfb's. With one, `window_rests` and `window_without_graphics` use a real window
too, and need it: in slice 3 a question's browser stayed behind after its answer, which no hidden run could show.
The `window_starter_*` tests keep the starter's pages (`starter/`) in step: every button of its screens is pressed, with
everything there is in the state, and the made-up games of its browser version must have the launcher's own fields. A field
or an action added, changed or removed fails there until the starter follows. `tests/starter/run.py` starts the whole starter, built as anyone would; `tests/starter/update.py` lets its package take the next version from its own signed list.
`window_page_picture` tries the tool above, from `build/page-picture`. `window_controller_words` and `window_plain_box` are there when the build has SDL, with virtual controllers alone.
