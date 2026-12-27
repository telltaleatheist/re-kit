#!/bin/bash
# Builds a launcher's Linux package (docs/make-a-launcher.md, 13): an AppImage with the launcher, its art, its Chromium, the
# read-me and the notices, and the libraries it loads. No game is in it: the launcher downloads each game. Its own build tree,
# build-linux-pkg. Vulkan, X11, Wayland and the audio servers are the system's (loaded by SDL at run time), as an AppImage
# expects. Every name comes from the family's settings (settings.py).
# Usage, in the launcher's own folder: extern/re-kit/tools/package/make-appimage.sh PREFIX TOOLS CEF
#   PREFIX: where SDL3 and SDL3_ttf are installed (tools/deps/build_deps.sh linux's build-deps/linux/prefix)
#   TOOLS:  the folder whose appimage-tools/ holds the AppImage tools, pinned and fetched by get_appimage_tools.sh
#   CEF:    an unpacked CEF (launcher/src/window/CMakeLists.txt says which)
set -e
KIT=$(cd "$(dirname "$0")/../.." && pwd)
. "$KIT/tools/package/err_trap.sh"
[ $# = 3 ] || { sed -n '6,9p' "$0" >&2; exit 2; }
SETTINGS="$KIT/tools/package/settings.py"
PARTS="$KIT/tools/package/parts.py"
python3 -I "$SETTINGS" check
PREFIX=$(cd "$1" && pwd)
mkdir -p "$2"; TOOLS=$(cd "$2" && pwd)
CEF=$(cd "$3" && pwd)
CHROMIUM="$KIT/tools/window/chromium.py"
step "Chromium's files"
python3 -I "$CHROMIUM" cef linux "$CEF"
TOOLS="$TOOLS/appimage-tools"
step "the AppImage tools"
sh "$KIT/tools/package/get_appimage_tools.sh" "$TOOLS"
export APPIMAGE_EXTRACT_AND_RUN=1  # no FUSE needed (WSL, containers)

step "the launcher's build"
B=build-linux-pkg
rm -rf $B
cmake -S . -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DLAUNCHER_PACKAGE=ON -DCMAKE_PREFIX_PATH="$PREFIX" \
  -DREKIT_WINDOW=ON -DREKIT_WINDOW_TEST=OFF "-DCEF_ROOT=$CEF"
names=$(python3 -I "$SETTINGS" sh $B)
eval "$names"
cmake --build $B --target "$P_TARGET" rekit_window_files

step "the AppDir"
APPDIR=$B/AppDir
DOC="$APPDIR/usr/share/doc/$P_FILES"
mkdir -p "$APPDIR/usr/bin" "$DOC/licenses"
cp "$B/$P_PROGRAM" "$APPDIR/usr/bin/"
python3 -I "$PARTS" art $B "$APPDIR/usr/bin"  # beside the program, where SDL_GetBasePath finds it
python3 -I "$PARTS" licenses "$DOC/licenses"
python3 -I "$PARTS" readme linux "$DOC/README.txt"
python3 -I "$PARTS" notices linux $B "$DOC/THIRD-PARTY.txt"
if [ -f LICENSE ]; then cp LICENSE "$DOC/LICENSE.txt"; fi
mkdir -p "$DOC/licenses/chromium"
cp "$CEF/LICENSE.txt" "$CEF/CREDITS.html" "$DOC/licenses/chromium/"
# Each library's license files: from its source tree when the prefix is
# build_deps.sh's, else what the prefix installed.
if [ -d "$PREFIX/../work/src" ]; then
  for d in "$PREFIX"/../work/src/*/; do
    n=$(basename "$d"); mkdir -p "$DOC/licenses/$n"
    for f in "$d"LICENSE* "$d"COPYING* "$d"LICENSE.txt "$d"docs/LICENSE.TXT "$d"docs/FTL.TXT "$d"docs/GPLv2.TXT; do
      [ -f "$f" ] && cp "$f" "$DOC/licenses/$n/"
    done
  done
else
  for lib in SDL3 SDL3_ttf; do
    mkdir -p "$DOC/licenses/$lib"
    find "$PREFIX/share" -ipath "*$lib*" \( -iname "LICENSE*" -o -iname "COPYING*" \) -exec cp {} "$DOC/licenses/$lib/" \; 2>/dev/null || true
  done
fi
# The AppImage's own start program and the libfuse in it (LGPL): its notice and licenses.
cp -R "$KIT/tools/package/appimage-runtime" "$DOC/licenses/appimage-runtime"
# libarchive, zlib and liblzma are linked in: build_deps.sh keeps their licenses in the prefix.
if [ -d "$PREFIX/share/licenses" ]; then cp -R "$PREFIX/share/licenses/." "$DOC/licenses/"; fi
mkdir -p $B/desktop
python3 -I "$PARTS" desktop $B "$B/desktop/$P_FILES.desktop"
python3 -I "$PARTS" icon "$B/desktop/$P_FILES.png"
step "the libraries (linuxdeploy)"
# The libraries they load (SDL's from PREFIX), the desktop entry and icon.
LD_LIBRARY_PATH="$PREFIX/lib:$LD_LIBRARY_PATH" "$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$APPDIR" -e "$APPDIR/usr/bin/$P_PROGRAM" \
  -d "$B/desktop/$P_FILES.desktop" -i "$B/desktop/$P_FILES.png"
step "Chromium"  # after linuxdeploy, which would change its files
cp -R "$P_WINDOW/." "$APPDIR/usr/bin/"
KNOWN=$B/chromium-files.txt
python3 -I "$CHROMIUM" packed linux "$(echo "$APPDIR"/usr/bin/chromium-*)" "$CEF" "$KNOWN"
WINDOW=$(echo "$APPDIR"/usr/bin/chromium-*/launcher-window)
readelf -d "$WINDOW" | grep -qF 'path: [$ORIGIN]' || { echo "$WINDOW doesn't look for Chromium in its own folder" >&2; exit 1; }
# Chromium's files first and in one run of bytes, for a small update's sake (docs/launcher-window.md).
rm -rf $B/appimagetool && mkdir -p $B/appimagetool
(T=$(realpath "$TOOLS/appimagetool-x86_64.AppImage"); cd $B/appimagetool && "$T" --appimage-extract usr/bin/mksquashfs >/dev/null)
SMALL="$KIT/tools/window/small_update.py"
ORDER="$PWD/$B/chromium-order.txt"
python3 -I "$SMALL" run "$KNOWN" "$APPDIR" "usr/bin/$(basename "$APPDIR"/usr/bin/chromium-*)" $B/appimagetool/squashfs-root/usr/bin/mksquashfs "$ORDER" \
  -comp zstd -Xcompression-level 22 -b 128K -root-owned -noappend -no-fragments -mkfs-time 0
python3 -I "$KIT/tools/window/libraries.py" "$(echo "$APPDIR"/usr/bin/chromium-*)" "$DOC/licenses/linux-libraries"
step "the AppDir's checks"
# The launcher alone, as the entry (AppRun follows the desktop file's Exec): no game program in it.
[ -x "$APPDIR/usr/bin/$P_PROGRAM" ] || { echo "no $P_PROGRAM in the AppDir" >&2; exit 1; }
python3 -I "$PARTS" nothing-else linux $B "$APPDIR"
grep -qxF "Exec=$P_PROGRAM" "$APPDIR"/*.desktop || { echo "the AppImage does not start the launcher" >&2; exit 1; }
# No local path or user name in anything shipped.
python3 -I "$KIT/tools/package/check_paths.py" "$APPDIR" --known "$KNOWN"
step "the AppImage"
mkdir -p $B/dist
OUT="$B/dist/$P_STEM-linux.AppImage"
ARCH=x86_64 "$TOOLS/appimagetool-x86_64.AppImage" --runtime-file "$TOOLS/runtime-x86_64" --comp zstd --mksquashfs-opt -Xcompression-level --mksquashfs-opt 22 \
  --mksquashfs-opt -no-fragments --mksquashfs-opt -sort --mksquashfs-opt "$ORDER" "$APPDIR" "$OUT"
step "the small package"
python3 -I "$SMALL" make linux "$OUT" "${OUT%.AppImage}.update" $B/small-linux.json
python3 -I "$SMALL" check linux "${OUT%.AppImage}.update" "$OUT" $B/small-linux.json
echo "$OUT"
