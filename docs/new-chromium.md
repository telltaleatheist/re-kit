# Taking a new Chromium

The launcher's window has Chromium in it, as CEF builds it (launcher-window.md). Every few weeks there is a newer one with
security fixes. This says when to take it and how. `tools/window/new_chromium.py` does the parts that are easy to get wrong.
Who only builds a launcher needs none of this: `new_chromium.py get <folder>` gets the one the kit has (make-a-launcher.md, 2).

## When

**Which line.** Chromium has a new version ("line") every two weeks: 156, 157, 158. CEF builds the even ones and keeps most of
them for two weeks. Every fourth one, 156 and then 160, gets security fixes for about eight weeks, as Google's own "extended
stable" Chrome does. The launcher stays on those. CEF's table of its lines:
https://chromiumembedded.github.io/cef/branches_and_building

**How to learn of one.** `new_chromium.py look` asks CEF's list of builds. It needs no account and changes nothing. Exit 3:
there is a newer build on our line, or a line to move to. Run it once a week, and before every launcher release. Google
says what each fix is for, and whether the flaw is already used against people, at https://chromereleases.googleblog.com. CEF's
build of a fix comes some days after Google's, a week in December 2026.

**How soon.**

| What | When |
|---|---|
| A flaw that is used against people, or an easy one, in something the launcher's pages use: pictures, fonts, text, layout, their scripts, the sandbox | A launcher release of its own, within a week of CEF's build |
| Any other fix | With the next launcher release, whatever that release is for |
| The line ends | The next line within two weeks of CEF's first stable build of it, with a release of its own if none is due |

Most flaws in a browser can't be reached here. The window shows the launcher's own pages, which are signed, and nothing from
the web: no address is looked up, and a page can't go anywhere (launcher-window.md, What a page can't do). An attacker would
first need our signing key, or a way into the text and pictures the pages show. So a fix for video calls, extensions or
WebGPU can wait. If in doubt about where a flaw is, treat it as the first row.

## 1. Take it

Python 3.12 or newer, and 4 GB free in a folder that is kept: the packages are built from it.

    python3 -I tools/window/new_chromium.py look
    python3 -I tools/window/new_chromium.py take <version as look prints it> <folder>

`take` gets CEF's four builds, checks each against the sum CEF publishes, and writes the two places that name the version:

- `launcher/src/window/CMakeLists.txt`: `CEF_WANTED`, and `REKIT_WINDOW_CHROMIUM`, the name of Chromium's folder in a package.
  A build with any other CEF stops there.
- `tools/window/chromium-files.txt`: the four builds' SHA-1, and the SHA-256 of each file that ships.

Nothing else names a version, and nothing else should. `take` run for the version the kit has already changes nothing.

**Read what it prints:**

- `NEW` (the Mac, where all of the framework ships): a file of Chromium's we never had. It ships from now on.
- `NOT SHIPPED, and new to us` (Windows, Linux, where `CEF` in `chromium.py` and `FILES` in `CMakeLists.txt` pick the files): find
  out what it is for. Add it to both, or to `LEFT` in `new_chromium.py`.
- `GONE`, or a refusal that a file isn't there: the same two lists.
- `NAME GONE`: a switch, a feature or a setting that `cef/app.cc` turns off has another name now, or is gone. Chromium passes
  over a name it doesn't know and says nothing, so the thing would be on again. Find its new name in Chromium's source.
  A name that is still there proves little: only the tests show that it still does the same.

## 2. Read what changed

For a build on the same line there is nothing to read. For a new line:

- CEF's changes to what we call: the build stops at most of them. Those in behavior are in CEF's commit list for the branch.
- What systems it needs. `next_offer.py` of the launcher reads the oldest macOS and glibc from the finished files. Windows'
  is written there by hand (`WINDOWS`), so look it up: https://support.google.com/chrome/a/answer/7100626
- Its licenses come along by themselves (`CREDITS.html`).

## 3. The tests

Chromium is under every line of the window, so here all of `rekit_window_tests` runs, once, on each system, as
launcher-window.md (Tests) says: on Linux with `REKIT_WINDOW_TEST_SCREEN` too. On the Mac with a home of its own.

These are there for the day Chromium changes underneath us. Each stands for something we do to it that it doesn't offer:

| Test | System | It fails when |
|---|---|---|
| `window_leaves_chrome_alone` | Mac, Windows | Chromium gets at Google Chrome's own list by another way than the one we close |
| `window_asks_for_no_camera` | Mac | it asks macOS about the camera or the microphone again |
| `window_opens_beside_busy_threads` | Mac | the start can crash again beside other busy threads |
| `window_closes_past_a_stuck_process` | Mac | a stuck process of Chromium's holds up QUIT |
| `window_leaves_the_crash_handlers` | Mac, Linux | it puts its own crash handlers over the launcher's |
| `window_sandbox`, `window_sandbox_missing_is_an_error` | all; Mac | a page's process runs without the sandbox |
| `window_without_graphics` | all | it counts failed graphics processes differently, and ends the program |
| `window_pages_stay_inside`, `window_pages_of_a_package_stay_inside` | all | a page can reach something it must not |
| `window_text_stays_text` | all | there is a new way to make markup from a text |
| `window_taskbar_pins_the_launcher` | Windows | what we tell the taskbar about the window is lost or written over |
| `window_libraries` | Linux | `libcef.so` needs a library that a package doesn't bring |
| `window_rests`, `window_shown` | all; Linux | the window works on while it is away, or looks wrong |

**A new web feature** is on as soon as Chromium has it. For a new line, look through what the lines since ours added
(https://chromestatus.com/roadmap) for anything that asks the player, watches a device or keeps something, and add it to
`kNotAllowed` in `cef/pages.cc` or to `cef/app.cc`, with a line in `window_pages_stay_inside`.

Then in the launcher's own repo, with the new kit: `tests/launcher_pages` (pictures, presses, `run.py`, `new_pages.py`), and each
page package that is offered now with the new launcher's `--check-pages`: released pages have to work in it as well.

## 4. The packages

1. Build them as always, each from `<folder>/<system>`. The build checks every file of Chromium's against `chromium-files.txt`, and
   the finished package again.
2. **The Mac's signed framework is made anew.** The first signing for a version and kind of Mac puts a copy under a name of its own
   (`chromium-<version>-mac-arm64`, `-mac-intel`) into the folder it is always kept in. Every later package takes that copy.
   Back the two up at once. Keep the old ones until the new release has proved good.
3. `tools/window/start_mac.py` starts the signed app before it is notarized. That is the only check of the framework as players get
   it: hardened, and with each process in its own helper app.
4. On Windows, an update by the Setup over the release before: the old Chromium's folder goes, once the new launcher is in
   place. `libcef.dll` and `launcher-window.exe` are new to every virus scanner, so have them scanned as at any release.
5. On the oldest system of each kind, or a virtual one, start it once.

Steps 1 and 3 were tried with CEF 158.0.7 in December 2026, which we don't ship. `take`: one new file for each kind of Mac
(`webui_code_cache.<cpu>.pak`), no name gone. On Linux it built with no change of ours and the window's 36 tests there passed, but
`window_shown`, which needs a screen and wasn't given one. Windows and the Mac weren't built with it.

## What players download

A new Chromium is a whole package for everybody, about 110 to 170 MB. An update without one is about 10 MB. That is why a
fix that can wait goes with a release that is due anyway. Pages and games are not touched, and pages can still be updated
without a launcher release.

## If it goes wrong

Before the release: put `CMakeLists.txt` and `chromium-files.txt` back as they were. Nothing else changed.
After it: the launcher's catalog stops offering the release. Players who have it need a release with a higher number and the
old Chromium, whose signed framework is still kept.
