# The launcher's web-page window (BT-186)

The launcher's screens as web pages: a window with Chromium in it (CEF 156.0.35, one version for all systems), which
shows the pages in the launcher's own folder and nothing else. What a page gets and may ask is in
plan-launcher-pages.md; the launcher's side is `launcher/src/window/window.h`. The launcher itself never links Chromium.

## The parts

| Part | Windows, Linux | Mac |
|---|---|---|
| The launcher's side (`rekit_window`) | links no Chromium | the same |
| The window | `launcher-window`, a program of its own in `chromium-156.0.35/`, with Chromium's files | `launcher-window.dylib`, loaded into the launcher when it opens a window |
| Between them | lines of text through pipes (Windows) or a pair of sockets (Linux) | the same lines, by a call |

Windows needs a program of its own: Chromium's sandbox works only in a process begun by CEF's starter program
(`bootstrap.exe`, here under the window's name). Linux does the same, so the launcher needs none of Chromium's libraries.
On the Mac the Dock icon, the menu and the window have to be one app's, so it is a library there.

The folder is named after Chromium's version, so an update can put a new one beside the old one.

## The launcher's loop

```cpp
Window window(handlers);
window.open(options);
window.state("games", json);  // every part once
window.begin();               // now the page is opened, with all of them in it
for (;;) { window.wait(ms); window.tick(); /* its own work */ }
```

- **Handlers are called inside `tick()` alone**, on the thread that calls it.
- **What wakes it:** `wait()` sleeps until the window says something, another thread calls `wake()` (a job that has
  finished, an answer from the network), or the time is over. Nothing looks again and again. A quiet launcher's loop
  turns once in three seconds of `wait(3000)`.
- **On the Mac** Chromium's own work is done inside `wait()`. Chromium says when it has some, and a timer does it, also
  while a menu is open or the window is being sized. It doesn't always say when it stops with work left over, so the
  timer also comes 30 times a second: about 1% of one processor when nothing moves.

## The lines

`<what> <name> <JSON>` and a newline. A newline is never inside one.

| To the window | |
|---|---|
| `hello 1 {...}` | the first: the lines' version, the folders, the title |
| `state <part> <JSON>` | one part of `launcher.state`, whole |
| `picture <name> "<file>"` | served as `launcher://art/<name>` |
| `begin` | every part has been given: open the page |
| `answer <id> <JSON>`, `event <name> <JSON>` | to the page |
| `ask <n> <question>`, `unask <n>` | a question over the page; taken back |
| `front`, `close` | |

| To the launcher | |
|---|---|
| `hello 1 <words>` | it runs |
| `action <id> <name> <JSON>` | the page asks |
| `error <words>` | the page's mistake, or what it was refused |
| `answered <n> <choice>` | the question's answer; no choice: it couldn't be shown |
| `dropped <JSON>`, `front <true or false>`, `close` | the player |
| `failed <code> <words>` | it can't go on |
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
- Each piece of the state is numbered. A page that misses one asks for everything again.
- An answer to a page that is gone (loaded again meanwhile) is dropped, and the log says so.
- A window that failed is ended at once. One that is well gets 3 seconds to close.

`failed` is one of: `missing` (a file of it isn't there), `version`, `no_answer`, `ended`, `sandbox`, `start`, `pages`
(no `page.json`, one that can't be read, or for another interface), `protocol`, `stuck`.

## What a page can't do

- **Load anything** but the files in its folder (links in it followed: the real file has to be inside) and the pictures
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
- **Every question gets one answer.** The choice named by `back` is given too when the box can't be shown, its process ends,
  it isn't there within 5 seconds, or the window ends. `unask()` takes a question back: then there is no answer.
- **One at a time:** `ask()` is false while another is open.
- **`change_folder`** is the answer of the button beside a question's folder. Pick one, then ask again.
- **The first 0.4 seconds don't count**, nor does a key held since before. If `start_on` names a choice that can't be undone,
  the one named by `back` is picked first instead.
- **The style is tried out before anything is shown**, and looked at again each second and at every new size. Each word has to
  be visible, big enough, inside the box and the window, and on top: the test asks what is at its place, so a box's own
  border, picture or background is no cover. Otherwise the default style is used, and the log says why.
- **What a style can break without being caught:** words in the color of what is behind them.

A question's stylesheet can use only fonts and pictures of its launcher's own folder.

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

## When the launcher is gone

The window ends when its link does, whatever ended the launcher. On Windows a job object ends it as well, with all of
Chromium's processes. Started by hand, the window program says what it is and ends.

## Open

- **A graphics process that can't run, on the Mac:** Chromium then ends the program it is in, which is the launcher. No
  release before that has an answer.
- **Memory given back while a game runs:** to be measured both ways, the page closed with its last picture kept, and the
  window only hidden.
- **Never seen yet:** the visible window on the Mac and on Windows, with a question over the page (does the page show
  through, are the keys the question's) and a file dropped on it; and the Ubuntu command on a real Ubuntu.

## Tests

`rekit_window_tests` (built with `-DREKIT_WINDOW=ON -DCEF_ROOT=<CEF>`; on the Mac also the target `rekit_window_tests_app`).
Hidden and silent, without the graphics card, each test in a process of its own. `REKIT_TEST=a,b` picks some.
`REKIT_WINDOW_PICTURES=<folder>` saves pictures of the questions.
`window_shown` opens the real window, with a question over it and files dragged from another program, and only on a screen given to it: `REKIT_WINDOW_TEST_SCREEN=:97`, an Xvfb's.
