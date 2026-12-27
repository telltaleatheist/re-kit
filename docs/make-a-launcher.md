# Make a launcher of your own

This kit has a whole game launcher in it: it finds, installs, updates and starts games, and shows its screens as web pages.
What is yours is a small folder: a settings file, a list of games, a few pictures and the pages. This guide goes from an
empty folder to a launcher that runs on your computer, on Windows, macOS or Linux.

The guide makes a launcher called **Meadow Launcher** for a family called **Meadow Games**. Use your own names wherever you
see those. You need no knowledge of C++, but you should be at home in a terminal and know a little HTML, CSS and JavaScript.

| | |
|---|---|
| **1 to 5** | A launcher that runs, about an hour, most of it waiting |
| **6 to 8** | Its look, a page of your own, a page left out |
| **9 to 11** | Your games, your key, your list on the web |
| **12** | What must never change once a player has it |
| **13** | Packages for players, and the next version |
| **14** | When something goes wrong |

## 1. Get the tools

About 6 GB of free disk space, git, CMake 3.21 or newer, Ninja, Python 3.12 or newer, a C++ compiler and four libraries:
SDL3 (3.4 or newer), FreeType, libarchive and, on Linux only, SDL3_ttf.

**macOS** (13 or newer). In Terminal, with [Homebrew](https://brew.sh):

    xcode-select --install
    brew install git cmake ninja python sdl3 freetype libarchive

**Windows** (10 or newer, 64-bit). Install [Git](https://git-scm.com), [Python](https://www.python.org) and Visual Studio 2022 or
newer, or its free Build Tools, with "Desktop development with C++" (CMake and Ninja come with it). Then open **x64 Native Tools
Command Prompt for VS** from the Start menu. Use that window for every command in this guide; an ordinary one doesn't find the compiler.
Get the libraries, once:

    git clone https://github.com/microsoft/vcpkg C:\vcpkg
    C:\vcpkg\bootstrap-vcpkg.bat
    C:\vcpkg\vcpkg install sdl3 freetype libarchive[core,bzip2,lzma] --triplet x64-windows

**Linux.** On Ubuntu 26.04 or newer:

    sudo apt install git cmake ninja-build python3 g++ pkg-config libsdl3-dev libsdl3-ttf-dev libfreetype-dev libarchive-dev libx11-dev libnss3 libgbm1 libasound2t64 libatk-bridge2.0-0t64 libcups2t64 libxkbcommon0 libxcomposite1 libxdamage1 libxrandr2

Other systems have the same packages under similar names. If yours has no SDL3, or an older one (Ubuntu 24.04, Debian 13), leave out its two packages and
build them into a folder of your own, here `~/sdl3`. SDL needs the headers of your screen and sound for it; SDL's
[list for Linux](https://github.com/libsdl-org/SDL/blob/main/docs/README-linux.md) has the packages.

    git clone --depth 1 --branch release-3.4.x https://github.com/libsdl-org/SDL
    cmake -S SDL -B SDL/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$HOME/sdl3
    cmake --build SDL/build --target install
    git clone --depth 1 --branch release-3.2.x https://github.com/libsdl-org/SDL_ttf
    cmake -S SDL_ttf -B SDL_ttf/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$HOME/sdl3 -DCMAKE_INSTALL_PREFIX=$HOME/sdl3 -DSDLTTF_HARFBUZZ=OFF -DSDLTTF_PLUTOSVG=OFF
    cmake --build SDL_ttf/build --target install

Then add `-DCMAKE_PREFIX_PATH=$HOME/sdl3` to the first `cmake` command of step 5.

## 2. Make the folder

On macOS and Linux:

    git init meadow-launcher
    cd meadow-launcher
    git submodule add https://github.com/telltaleatheist/re-kit extern/re-kit
    cp -R extern/re-kit/starter/. .
    python3 extern/re-kit/tools/window/new_chromium.py get cef

On Windows:

    git init meadow-launcher
    cd meadow-launcher
    git submodule add https://github.com/telltaleatheist/re-kit extern/re-kit
    xcopy extern\re-kit\starter . /E /H
    python extern\re-kit\tools\window\new_chromium.py get cef

The last line gets Chromium, the browser that draws the pages: one download of 100 to 300 MB, in the version this kit was tried with.
You have now:

| | |
|---|---|
| `family.json` | Your launcher's names and addresses (step 4) |
| `catalog/games.json` | The list of games built into it (step 9) |
| `assets/launcher/` | `icon.png` and the games' pictures |
| `assets/launcher/pages/` | The screens (steps 6 to 8) |
| `src/` | Two empty lists. Leave it as it is |
| `packaging/` | What only a package for players needs (step 13) |
| `theme.json` | The look of a game's setup screen. The launcher has its pages instead: leave it |
| `CMakeLists.txt` | How it is built. Change the name in `project(...)` if you like |
| `extern/re-kit/` | This kit. Never change anything in it: you would lose it with the next version |
| `cef/`, `build/` | Chromium, and what the build makes. Neither goes into git |

## 3. Look at the pages

Open `assets/launcher/pages/index.html` in your ordinary browser, with a double click. It works on made-up games: press INSTALL,
UPDATE and UNINSTALL, nothing really happens. Arrows, Enter and Escape work too, as they will with a controller.

So you can make your launcher's look and pages without building anything. The made-up games are in `pages/made-up/state.js`; change them
to see a long name, a game without a picture or a computer with no connection. In the real launcher those files do nothing.

## 4. Give it its names

Open `family.json` in a text editor. **Choose with care: some of these can't be changed any more once somebody has your launcher**
(step 12). Every line has to stay there, with something in it, except where the table says otherwise.

| Line | What it is | In the example |
|---|---|---|
| `name` | Your family of games. Also the name of its folder on the player's computer | `Meadow Games` |
| `title` | The heading on the first screen | `MEADOW GAMES` |
| `window_title`, `launcher`, `product`, `app`, `box_title`, `program_words` | The launcher's name, in different places. The same in all six is fine | `Meadow Launcher` |
| `program` | The program's file name, without `.exe`. Lowercase letters, digits and `-` | `meadow-launcher` |
| `temp_stem` | How its temporary folders begin | `Meadow-Launcher-` |
| `user_agent` | How it names itself to the servers it asks | `meadow-launcher` |
| `env_prefix` | How the variables for trying things out begin (step 11). Capitals, with `_` at the end | `MEADOW_` |
| `owner_address` | Your GitHub page: `github.com/` and your user name | `github.com/your_name` |
| `own_folder` | The launcher's own folder, inside the family's | `Launcher` |
| `old_folder` | An earlier `name`, if you ever had one. Leave it empty | |
| `root_record` | A small file that notes where the games are | `meadow-games-root.txt` |
| `settings_file` | A small file with a few of its settings | `meadow-launcher.cfg` |
| `report_name`, `log_word` | A short name for it, in counts and in its log. Lowercase letters, digits and `-` | `meadow` |
| `counts_host` | Your website, without `https://`. Nothing is sent there unless your list says so. No website: leave `example.invalid` | `example.invalid` |
| `saves_words` | What your games keep of a player's: "Your **saves**, settings and mods are kept" | `saves` |
| `setup_app_id` | A number of its own for Windows (below) | |
| `self_repos`, `self_stems` | The GitHub repo its releases will be in, and how their files' names begin | `meadow-launcher`, `Meadow-Launcher-` |
| `sources` | Where a newer list of games comes from, and your key (steps 10 and 11). Leave it for now | |

`setup_app_id` is how Windows knows that a newer Setup belongs to your launcher and not to somebody else's. **Never keep the one
with the zeros.** Make your own, once, and put it there (`python` in place of `python3` on Windows):

    python3 -c "import uuid; print(uuid.uuid4())"

## 5. Build it and start it

On macOS and Linux:

    cmake -S . -B build -G Ninja
    cmake --build build

On Windows:

    cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake
    cmake --build build

The first build takes 5 to 20 minutes, later ones seconds. It warns that `its sources list no signing key`; that is right for now.

Try it in a folder made for it, so that it touches nothing else on your computer. Two variables do that. They begin with your
`env_prefix`:

| | |
|---|---|
| macOS | `MEADOW_PREF_ROOT=/tmp/meadow MEADOW_GAMES_DIR=/tmp/meadow/games build/meadow-launcher.app/Contents/MacOS/meadow-launcher` |
| Linux | `MEADOW_PREF_ROOT=/tmp/meadow MEADOW_GAMES_DIR=/tmp/meadow/games build/meadow-launcher` |
| Windows | `set MEADOW_PREF_ROOT=%TEMP%\meadow`, then `set MEADOW_GAMES_DIR=%TEMP%\meadow\games`, then `build\meadow-launcher.exe` |

Your launcher is there, with Kite, Harbor and Lantern. None can be installed, as they don't exist: that is step 9.
Started without any of them it is the real thing, with its folders where a player has them.

Now is a good time for `git add .` and `git commit`. Look at `git status` first: `build` and `cef` mustn't be in it.

**After a change:** the pages and pictures are read at each start, so just start it again. After a change to `family.json` or
`games.json`, build first.

## 6. Change the look

- **Colors and font:** the first lines of `pages/style.css`. Sizes are in `rem`, which grows with the window, so the pages fit
  a small laptop and a television.
- **The questions** ("Uninstall Kite?") are drawn by the launcher over your page, so no mistake in a page can remove somebody's game.
  Their look is yours: `pages/questions.css`.
- **The icon:** `assets/launcher/icon.png`, square, 256 pixels or more.
- **A font of your own:** put the file beside the pages, name it with `@font-face` in `style.css`, and keep its license beside it.
  Nothing is ever loaded from the web.

To see how it looks in other sizes, make the window of your browser small and large. The launcher can be as small as 640x480.

## 7. Add a page

One file is one screen. This one shows what was played last. Save it as `pages/screens/played.js`:

```js
// The games, the one played last on top.
addScreen("played", {
  menu: () => "PLAYED",
  draw() {
    const played = listed().filter(g => g.last_played).sort((a, b) => b.last_played.localeCompare(a.last_played));
    return [
      h("h2", {textContent: "LAST PLAYED"}),
      !played.length && text("Nothing yet."),
      ...played.map(g => h("div", {key: g.key, className: "setting"},
        h("div", {}, h("h3", {textContent: g.name}), text(g.last_played)),
        next(g)))];
  },
});
```

Then add its line to `pages/index.html`, below the others. Their order is the menu's order, and the first is the first screen:

```html
<script src="screens/played.js" defer></script>
```

Open `index.html` in your browser: PLAYED is in the menu. Start the launcher: there too.

- `h(tag, what it gets, ...what is inside)` is a thing on the page, `text(...)` a line of words, `button(words, what it does)` a
  button, `next(game)` the one thing to do next with a game. They are at the top of `app.js`, with a comment each.
- `draw` is called each time something changed. It reads `launcher.state` and says what is on the screen now. It keeps nothing itself.
- `menu`, `enter`, `leave`, `back`, `more` and `over` are explained in `app.js` above `addScreen`.

**What a page can read and ask for.** Everything is in one object, `launcher`:

```js
launcher.state.games              // every game: its name, its status, what can be done with it
launcher.state.jobs               // what is under way, and how far it is
launcher.ask("install", {game: "kite"})   // asks; the answer is {ok: true} or {ok: false, error: {code, words}}
```

The whole list is in [plan-launcher-pages.md](plan-launcher-pages.md): what a page reads in 2.2, what it can ask for in 2.3, what it is told
in 2.5, keys and controllers in 2.7. The starter doesn't use all of it. Setting up a controller (`controls_open`), for
one, is there for you to add.

**Five rules,** or the launcher won't show the page, or part of it:

1. Look at `ok` before anything else of an answer. With no connection many answers are `ok: false`.
2. Words go in with `textContent`, as `text` and `h` do. `innerHTML` and its relatives throw an error.
3. No script inside the HTML: no `onclick="..."`, no `<script>` with code in it. A file, always.
4. Nothing from the web: no address of a font, picture or script. Everything is beside the page.
5. Show `words` for a status, a code or a setting you don't know, or leave it out. New ones will come.

## 8. Leave a page out

Remove its line from `index.html` and its file from `screens/`. To leave out the updates page, for example: remove the line
`<script src="screens/updates.js" defer></script>` and the file `screens/updates.js`. A game can still be updated, on its own page.

Remove both. A line whose file isn't there keeps the pages from coming up. And think of what goes with it: without `files.js` a
player can't show the launcher their own copy of a game, without `settings.js` they can't switch anything off.

## 9. Put your games in

`catalog/games.json` is the list. Change one entry for each game of yours and remove the rest.

| Line | |
|---|---|
| `key` | A short name that never changes. Lowercase letters and digits |
| `name`, `title`, `heading`, `button`, `description` | The words players see. `title`, `heading` and `button` are the name in capitals |
| `state` | `released`, or `coming_soon`: shown, and not yet to be had |
| `order` | Its place in the list |
| `repo`, `tag_prefix` | The GitHub repo its releases are in, and what comes before the number in their tags: `v` for `v1.2.0` |
| `program` | Its program's file name, without `.exe` |
| `assets` | The release's file for each system. `{tag}` stands for the tag, and each of the three must have it |
| `cover`, `banner` | A square and a wide picture in `assets/launcher/`, PNG. `badge` is a must for older reasons: name the cover |
| `system`, `year` | What it was made for and when, if you like |
| `look` | Anything your own pages want to know of it, 4 KB at most |
| `needs` | The keys of games it can't do without |

Then `homes`, near the top: where releases are looked for. For games on GitHub, with your user name in it:

    "releases": "https://api.github.com/repos/your_name/{repo}/releases?per_page={count}"

And in `family.json`, in `sources`, the same address up to your name. It lets the launcher take a file whose checksums came from
GitHub itself without your signature:

    "unsigned_sums": ["https://api.github.com/repos/your_name/"]

**What a game needs so that the launcher can handle it:**

- A release on GitHub, not a draft and not a prerelease, with the files named in `assets` and a file `SHA256SUMS` with a line for each
  (`shasum -a 256 *` or `sha256sum *` writes them). Without it nothing is installed.
- Its program has to answer the launcher when it is started with `--status`. A game built with this kit does; any other can, as
  [DESIGN.md](../DESIGN.md) says under "The launcher contract".

Raise `revision` by one with every change. Of two lists the launcher takes the one with the higher number.

Build, and start it as in step 5: your game is there with INSTALL.

## 10. Make your key

You will want to add a game later without a new launcher. For that the launcher fetches a newer list from your website. It has to know
that the list is really yours, and not from somebody who got into the site. So you **sign** it, with a key only you have. The launcher
carries the other half of the key, which can only check.

No website yet, and no newer lists? Then skip this step and the next. But the launchers you give out before you have a key never
take a list from you later.

You need OpenSSL 3. Linux has it. On macOS, `brew install openssl@3`, and write `$(brew --prefix openssl@3)/bin/openssl` for `openssl`
below. On Windows, open **Git Bash** for this step and the next.

    openssl genpkey -algorithm ed25519 -out ~/meadow-signing-key.pem
    openssl pkey -in ~/meadow-signing-key.pem -pubout -outform DER | tail -c 32 | od -An -v -tx1 | tr -d ' \n'

The second line prints the public half, 64 letters and digits. Put it into `family.json`, in `sources`:

    "keys": ["<the 64 letters and digits>"]

**The file `meadow-signing-key.pem` is the secret half.**

- **Never put it into the repo,** not even for a minute and not in a private one: git keeps everything. The starter's `.gitignore` passes over
  `*.pem`, but keep the file out of the folder altogether. Don't send it to anyone, and don't upload it to your website either.
- **Keep two copies** in places that don't burn down together: a password manager and a USB stick in a drawer, for example.
- **If you lose it,** the launchers players have will never take a new list from you again. They go on working with the last one. You need a
  new key and a new version of the launcher, and every player has to get that.
- **If somebody else gets it,** they can sign a list that sends your players to files of theirs. Make a new key at once, then sign one more list with
  the old and the new one, with `"next_keys": ["<the new public half>"]` in it. After that put out one signed with the new key alone, with
  `"revoked_keys": ["<the old public half>"]`. And put the new one into `family.json` for the next launcher.
  (Signed with two keys: `games.json.sig` has a line from each. Run step 11's command once with each key, and put one below the other.)

It is wise to make a second key today, keep it apart from the first, and list both public halves in `keys`. Then losing one costs nothing.

## 11. Put your list on the web

Sign it, each time you changed it. This writes `games.json.sig` beside it:

    openssl pkeyutl -sign -rawin -inkey ~/meadow-signing-key.pem -in catalog/games.json | od -An -v -tx1 | tr -d ' \n' > catalog/games.json.sig

Put both files on your website, in the same folder, as `catalog.json` and `catalog.json.sig`, and the address into `family.json`, in `sources`. It has to begin with `https://`:

    "catalog": ["https://meadow.example/launcher/catalog.json"]

A new game's picture goes into a folder `art` beside the list, and its checksum into the list: `"cover_sha256": "..."` beside `"cover"`,
the same for `banner` and `badge`. Without the checksum it isn't fetched.

**Try it before it is on the web.** With this variable the launcher takes the list from your disk. Raise `revision` first: a list no
newer than the built-in one isn't used, so don't build in between.

| | |
|---|---|
| macOS, Linux | `MEADOW_CATALOG_URL=file://$PWD/catalog/games.json` before the two variables of step 5 |
| Windows | `set MEADOW_CATALOG_URL=file:///C:/path/to/meadow-launcher/catalog/games.json` |

Once it is on the web, use `MEADOW_LIVE_CHECK=1` instead: then it asks the address in `family.json`. With step 5's variables and neither of these
it fetches no list at all.

What it made of the list is in its log, `meadow-launcher.log`, in the folder that `MEADOW_PREF_ROOT` names, under `Meadow Games/Launcher`.
Look for lines with `catalog`: `signed` is good; `its signature does not check` means another key, or a change after signing.

## 12. What must never change

As soon as one player has your launcher, these stay as they are for good. The next version looks for them, and with another name in their
place it finds nothing, or a stranger's:

| | If it changes |
|---|---|
| `name`, `own_folder` | It looks in another folder: settings are gone, games are "not installed". (`old_folder` can move `name` once) |
| `root_record`, `settings_file` | It no longer knows where the games are, or what the player chose |
| `program` | An update puts a second program beside the old one; the Dock's, the taskbar's and the Start menu's icons go nowhere |
| `setup_app_id` | Windows installs a second launcher beside the first, and the first is never updated again |
| `mac_app` (step 13) | An update puts a second app beside the old one |
| `mac_bundle_id` (step 13) | macOS takes it for another app and asks for every permission again |
| `env_prefix`, `log_word` | Nothing for players. Every script, note and bug report that names them is wrong |
| `self_repos`, `self_stems` | The old launcher doesn't find the new one. **Add** a new name in front, and never take one out |
| Your key | The launchers that are out take nothing from you (step 10) |
| A game's `key` | It is another game: the old one stays on the disk and is never updated |

`product` is only words, whatever its name says. What may change any time: `title`, `window_title`, `launcher`, `product`, `box_title`, the pages, the pictures, and every word in the list.

## 13. Give it to players

What you have in `build` runs on your own computer only: it holds paths of yours and doesn't start on another. For players it becomes a
package: a Setup and two zips for Windows, two disk images for the Mac (Apple's own processors, and Intel's), an AppImage for Linux.
Each is made on its own system, by one command, from a version you have tagged. A package that isn't right isn't made: the command stops
and says what is missing.

### Its last names

`packaging/packaging.json` has what only a package needs. As in `family.json`, every line has to be there with something in it; only
the last three may stay empty.

| Line | What it is | In the example |
|---|---|---|
| `family` | Where `family.json` is. Leave it | |
| `list`, `built_in_list` | The list you sign, and the one built in: one file in the starter. Leave them | |
| `list_art` | Where the pictures are that the list names | `assets/launcher` |
| `publisher`, `about`, `program_comment` | Your name and a few words, in what Windows shows about the Setup and the program | `Meadow Games` |
| `copyright` | The same line on the Mac, in the app's Get Info | `Made by Meadow Games.` |
| `comment` | What Windows shows when the mouse rests on its icon | `Kite and Harbor` |
| `kept` | What an uninstall leaves alone, for the uninstaller's last words | `Your settings and saves` |
| `mac_app` | The app's name on the Mac, without `.app` | `Meadow Launcher` |
| `mac_bundle_id` | How macOS knows it: your website turned round, and the launcher's name. **Never keep the one with `com.example`** | `example.meadow.launcher` |
| `menu_comment`, `menu_keywords` | A Linux menu shows the first and finds the launcher by the others | |
| `files_named` | The name of its icon and menu files on Linux. Lowercase letters, digits and `-` | `meadow-launcher` |
| `art` | What goes along from `assets/launcher`. A file or folder that no line names stays at home. When your build makes the pages, give their finished folder to `rekit_add_launcher` as `PAGES_DIR`: the package takes them from there, and `assets/launcher` may have no `pages/` | `*.png`, `pages/` |
| `licenses` | More licenses to put in: `{"my-font/OFL.txt": "assets/my-font/OFL.txt"}` | `{}` |
| `public_hosts` | A package with your computer's user name in it is refused. It may be there as part of `github.com/<name>`; name other sites here whose addresses hold it | `[]` |
| `never_in_package` | File names that must never be in it: a game's own program, for one | `[]` |

Beside it are the files players read or see. Change their words to yours:

- `README-windows.txt`, `README-mac.txt`, `README-linux.txt`. In the Mac's, lines after `[unsigned]` are only in a package that Apple hasn't
  seen, lines after `[notarized]` only in one that it has.
- `THIRD-PARTY.txt`: the notices of what you added yourself, a font for example. Those of everything in this kit come by themselves.
- `icons/256.png`: the icon. More sizes, `16.png` to `1024.png`, look better; without them the kit makes them smaller from the largest.

Steps of your own in the Windows Setup are possible, in `packaging/installer-extra.iss`. Few launchers need any;
`tools/package/installer.py` says how.

### Once, on each system

Python's `cryptography` package, for the signatures: `python3 -m pip install cryptography`. Where that is refused, make a place for it:
`python3 -m venv ~/meadow-python`, `. ~/meadow-python/bin/activate`, and the same again. Then the libraries that go into a package. They are
built from their makers' own sources, for older systems than yours too; those of step 1 are only for you.

**Windows.** In Visual Studio's installer add "C++ Clang tools for Windows", and get [Inno Setup](https://jrsoftware.org/isinfo.php). Unpack
SDL3's `SDL3-devel-3...-VC.zip` from [its releases](https://github.com/libsdl-org/SDL/releases) into a folder `deps`, so that you have
`deps\SDL3-3.4.20\cmake`. Then, in the window of step 1:

    extern\re-kit\tools\deps\build_deps_ttf.cmd
    extern\re-kit\tools\deps\build_deps_archive.cmd

**macOS.** The libraries are built with the first package (`--deps` below). You need the Chromium of both kinds of Mac:

    python3 extern/re-kit/tools/window/new_chromium.py get cef/arm64 mac-arm64
    python3 extern/re-kit/tools/window/new_chromium.py get cef/intel mac-intel

Step 2 put one of them into `cef` itself: remove that folder first, and give the build of step 5 `-DCEF_ROOT=$PWD/cef/arm64` (or `intel`).

**Linux.** A program built on a new Linux doesn't start on an older one. So the kit makes an Ubuntu 22.04 in a folder and builds
in there; it needs no root and changes nothing on your system ([linux-base.md](linux-base.md)):

    extern/re-kit/tools/linux/build_base.sh ~/base make ~/base-packages
    extern/re-kit/tools/linux/build_base.sh ~/base run extern/re-kit/tools/deps/build_deps.sh linux

`build-deps` and `deps` don't go into git.

### Make the packages

Commit everything, then name the version and build it. The name is always `v` and three numbers, and each one is higher than the last:

    git tag v1.0.0

| | |
|---|---|
| Windows | `extern\re-kit\tools\package\combined.cmd v1.0.0 cef` |
| macOS | `RE_ALLOW_UNSIGNED=1 extern/re-kit/tools/package/combined.sh mac v1.0.0 --deps --cef cef/arm64 cef/intel` |
| Linux | `RE_LINUX_BASE=~/base extern/re-kit/tools/package/combined.sh linux v1.0.0 build-deps/linux/prefix ~/appimage-tools cef` |

They take the tagged version, never what you changed since. The packages are then in `build-pkg/dist`, in a folder for each system:

| | |
|---|---|
| `Meadow-Launcher-v1.0.0-windows-setup.exe` | The Setup. This is what most players take |
| `...-windows.zip`, `...-windows-portable.zip` | The same to unpack; the portable one keeps its files and the games in its own folder |
| `...-mac-arm64.dmg`, `...-mac-intel.dmg` | For the Mac |
| `...-linux.AppImage` | For Linux |
| `....update` | Small ones, for a launcher that has the same Chromium already. Nobody downloads them by hand |

Try each on a computer that isn't the one it was built on, before you give it away.

**What the systems say of it.** Windows warns of a Setup it doesn't know, and a Mac doesn't open an app that Apple hasn't seen until the player
allows it in the settings; the read-me says how. For the Mac there is a cure, Apple's developer program, which costs a yearly fee: with
`RE_SIGN_IDENTITY` and `RE_NOTARY_PROFILE` in place of `RE_ALLOW_UNSIGNED` the package is signed and shown to Apple. The first lines of
`tools/macos/sign_notarize.sh` say what goes into the two, and [launcher-window.md](launcher-window.md) what `RE_SIGNED_CHROMIUM` spares your players.

### Put them out

Bring the files of all three systems into one folder, and sign their sums. The variable begins with your `env_prefix`:

    MEADOW_SIGNING_KEY=~/meadow-signing-key.pem python3 -I extern/re-kit/tools/list/sums.py release

It writes `SHA256SUMS` and `SHA256SUMS.sig`. Then `git push origin v1.0.0`, and make a release of that tag on the GitHub repo that comes first in
`self_repos`, with every file in the folder. Not a draft and not a prerelease.

### The next version

A launcher learns of a newer one from your list. In the list, `homes` needs the address of a release's files, once, beside `releases`:

    "downloads": "https://github.com/your_name/{repo}/releases/download/{tag}/{name}"

Each package left a small file in `build-pkg`, `next-windows.json` for one, with the oldest system it runs on and its size. With all four
of them in one place:

    python3 -I extern/re-kit/tools/package/next_offer.py offer catalog/launcher-next.json next-windows.json next-linux.json next-mac-arm64.json next-mac-intel.json

This writes `catalog/launcher-next.json`. **Its `"offer"` is `false` until you make it `true`:** nobody is offered anything before that. Set back to
`false`, and with the list signed again, it is taken back. Do this for each version, once its release is out.

### Let the kit write the list

Step 11 signs the list as you wrote it. This command first writes in what is new: each game's newest release, your launcher's, and
the pictures' checksums. It needs GitHub's own tool, [gh](https://cli.github.com), signed in with `gh auth login`:

    MEADOW_SIGNING_KEY=~/meadow-signing-key.pem python3 -I extern/re-kit/tools/list/publish_catalog.py site

It raises `revision` by itself. If a release lacks a file, its sums or a good signature, it says so and signs nothing. The folder `site` then has
`catalog.json`, `catalog.json.sig` and `art`: put all of it on your website, where step 11 put the list. Commit `catalog/games.json` and its
`.sig` too. Run it after every release, a game's or the launcher's. Then see what players see:

    python3 -I extern/re-kit/tools/list/catalog_latest.py --live

New pages can reach players without a new launcher: [plan-launcher-pages.md](plan-launcher-pages.md), 3, and `tools/pages/pages.py`.

### A newer kit

    git -C extern/re-kit pull origin main
    git add extern/re-kit

Then remove `cef` if the build asks for another one, get it again as in step 2, and build. Your pages go on working: what a page can read and ask
for only grows, or the number in `page.json` changes and [plan-launcher-pages.md](plan-launcher-pages.md) says how.

## 14. When something goes wrong

| What you see | What it is |
|---|---|
| `extern/re-kit is empty` | After cloning your repo anew: `git submodule update --init` |
| `REKIT_WINDOW needs -DCEF_ROOT` or `CEF_ROOT holds another CEF` | No Chromium, or an old one: remove `cef`, then the last line of step 2 |
| `Could not find a package configuration file provided by "SDL3"` | Step 1's libraries. On Windows also: `CMAKE_TOOLCHAIN_FILE` was left out. Remove `build` before you try again |
| `No CMAKE_CXX_COMPILER could be found` (Windows) | Not the "x64 Native Tools" window |
| It ends at once with `the built-in family.json: owner_address` | That line is missing, empty or not in the right form |
| It ends at once with `a check run never uses the player's own folders` | `MEADOW_PREF_ROOT` wasn't set, but another of its variables was |
| A box says that the launcher's window can't be opened | A script has an error or a file is missing. The log has a line with the file and the place. The same error is in your browser's console (F12) |
| A game says NOT AVAILABLE NOW | No connection, no release found, or none for this system. The log has a line for it |
| `... is missing`, `is empty` or `was not filled in`, and a name in quotes | That line of `family.json` or `packaging/packaging.json` (step 13) |
| `"setup_app_id" is still the starter's` | Step 4: make your own |
| `sign.py needs the cryptography package` | Step 13, "Once, on each system" |
| `RE_ALLOW_UNSIGNED` is asked for (macOS) | Step 13: the package isn't signed for Apple, and you have to say that you know it |
| `local path or user name in the package`, and a file | A path like `C:/Users/...` or `/home/...` is in a file of yours, in a page for example. Take it out: every player would have it |
