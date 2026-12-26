# The system our Linux packages are built on

A program asks for the glibc and the C++ library it was built with, or newer. Built on Ubuntu 24.04, the launcher and the
games asked for glibc 2.38 and GLIBCXX 3.4.31, and didn't start on Ubuntu 22.04 (2.35) or Debian 12 (2.36): in a terminal
a few lines from the loader, from a file manager nothing at all. Nothing in our code needs those versions.

`tools/linux/build_base.sh` makes an Ubuntu 22.04 in a folder and runs a build inside it, without root and without Docker
(user namespaces; WSL has them):

    tools/linux/build_base.sh ~/base make ~/base-packages
    tools/linux/build_base.sh ~/base run extern/re-kit/tools/deps/build_deps.sh linux
    tools/linux/build_base.sh ~/base --show ~/appimage-tools --show ~/cef run extern/re-kit/tools/package/make-appimage.sh build-deps/linux/prefix ~/appimage-tools ~/cef
    tools/linux/build_base.sh ~/base check build-linux-pkg/AppDir

- **The same base again later.** Ubuntu's base archive is pinned by its checksum, the packages by their day at
  snapshot.ubuntu.com (`DAY`), whose lists apt checks against Ubuntu's keys. `packages.txt` in the base names every package
  with its version. That server is slow, so the packages are kept in the folder given to `make`; a kept one that isn't the
  one in the signed list is not used. A newer `DAY` is a change of its own, with the parts below compared again.
- **The C++ library** is the system's. The base's g++ 12 asks for GLIBCXX 3.4.30 at most, which Ubuntu 22.04 and Debian 12
  have. It isn't shipped or linked in: a graphics driver loads the C++ library too, and an older one of ours in its place
  would stop it.
- **CMake** is Ubuntu's 3.22. Revenge links two of its libraries as one group, which needs 3.24, so the base has 3.31.6 as
  well, in `/opt/cmake`, from its maker's own archive, pinned by checksum. Nothing uses it unless it is asked for:
  `run env PATH=/opt/cmake/bin:/usr/local/bin:/usr/bin:/bin CMD...`.
- **`check`** reads what every program and library of a package asks for, and stops at one that wants more than the base has. It
  doesn't say that a package starts. For that, start it hidden on Ubuntu 22.04 and Debian 12 themselves, not in the base,
  which has every library: the launcher with `--check-pages` (its window and Chromium), a game with a mission.
- **Chromium's window** is built in the base as well. `libcef.so` itself asks for glibc 2.25. The libraries it needs that a
  package carries are copied from the system the package is made on, so they are 22.04's.

## SDL's parts

SDL leaves a part out, without an error, when its header is missing or too old. So the base has the headers for the parts
our packages had when they were built on 24.04, and no others:

- video: X11, Wayland, KMSDRM; audio: ALSA, JACK, PipeWire, PulseAudio; joysticks and the system's messages: udev, D-Bus.
- **Wayland and libdecor: 24.04's headers** (`HEADERS`, two of Ubuntu's own packages, pinned). With 22.04's, a player on a
  newer desktop would lose the screen's scale as the desktop gives it, a wheel's small steps, and the notice that a window
  is hidden. SDL loads both libraries itself from the player's system, and asks which version it has.
- **XTest** (`libxtst-dev`): MechWarrior 1 Rebuild, Inception and MechCommander build SDL with it, as their packages from
  24.04 did, and SDL refuses to configure X11 without its header. The launcher, MechWarrior 3, Pirate's Moon and
  MechWarrior 1 Remake turn it off (`-DSDL_X11_XTEST=OFF` in their `build_deps.sh`), and so does Revenge. SDL loads the
  library itself, from the player's system, and only uses it to make up input.
- PipeWire 0.3.48 instead of 1.0.5 changes one thing, the time stamps of camera pictures. No game uses a camera.

After a change to the base or to SDL's version, compare SDL's `SDL_build_config.h` (in its build folder,
`include-config-release/build_config`) with the one before.
